#include "p2p/adapters/telegram/tg_bot.hpp"

#include <algorithm>
#include <atomic>
#include <chrono>
#include <exception>
#include <optional>
#include <stdexcept>
#include <string>
#include <thread>
#include <utility>
#include <vector>

#include <tgbot/tgbot.h>

#include "p2p/app/messages.hpp"
#include "p2p/app/update_router.hpp"
#include "p2p/infra/logging.hpp"
#include "p2p/infra/thread_pool.hpp"

namespace p2p::adapters::telegram {
namespace {

constexpr int kMaxBackoffMs = 30000;
constexpr int kConflictBackoffMs = 30000;

struct ParsedCommand {
  std::string command;
  std::vector<std::string> args;
};

ParsedCommand parse_command(const std::string& text) {
  ParsedCommand parsed;
  if (text.size() < 2 || text.front() != '/') return parsed;

  const auto first_space = text.find(' ');
  const std::string head =
      text.substr(1, first_space == std::string::npos ? std::string::npos : first_space - 1);

  // "/start@some_bot" -> "/start"
  const auto at = head.find('@');
  parsed.command = "/" + head.substr(0, at);

  auto pos = first_space;
  while (pos != std::string::npos) {
    const auto start = text.find_first_not_of(' ', pos);
    if (start == std::string::npos) break;
    const auto end = text.find(' ', start);
    parsed.args.push_back(
        text.substr(start, end == std::string::npos ? std::string::npos : end - start));
    pos = end;
  }

  return parsed;
}

}  // namespace

struct TelegramBot::Impl {
  Impl(BotOptions bot_options, app::UpdateRouter& update_router, infra::ThreadPool& thread_pool)
      : options(std::move(bot_options)), router(update_router), workers(thread_pool),
        bot(options.token) {}

  BotOptions options;
  app::UpdateRouter& router;
  infra::ThreadPool& workers;
  TgBot::Bot bot;
  std::thread poller;
  std::atomic<bool> running{false};

  void poll_loop();
  void dispatch(const TgBot::Update::Ptr& update);
  void enqueue(app::IncomingUpdate incoming, std::string callback_query_id);
  void process(const app::IncomingUpdate& incoming, const std::string& callback_query_id);
  void answer_callback(const std::string& callback_query_id);
  void send_message(const app::OutgoingMessage& message);

  [[nodiscard]] app::IncomingUpdate map_message(const TgBot::Update& update) const;
  [[nodiscard]] std::optional<app::IncomingUpdate> map_callback(const TgBot::Update& update) const;
};

void TelegramBot::Impl::poll_loop() {
  std::int32_t offset = 0;
  int failures = 0;

  while (running.load()) {
    try {
      auto updates = bot.getApi().getUpdates(offset, options.poll_limit, options.poll_timeout_s);
      failures = 0;

      for (const auto& update : updates) {
        if (!update) continue;
        offset = std::max(offset, update->updateId + 1);
        dispatch(update);
      }
    } catch (const std::exception& error) {
      if (!running.load()) break;

      const std::string what = error.what();
      const bool conflict =
          what.find("409") != std::string::npos || what.find("Conflict") != std::string::npos;

      if (conflict) {
        // Single-poller constraint (ADR-011): второй экземпляр с тем же токеном заберёт getUpdates.
        LOG_ERROR(
            "telegram 409 Conflict: another bot instance is polling with the same token. "
            "Run exactly one replica; horizontal scaling needs leader election or webhook. "
            "details: {}",
            what);
        ++failures;
        const auto deadline =
            std::chrono::steady_clock::now() + std::chrono::milliseconds(kConflictBackoffMs);
        while (running.load() && std::chrono::steady_clock::now() < deadline) {
          std::this_thread::sleep_for(std::chrono::milliseconds(100));
        }
        continue;
      }

      ++failures;
      const int delay_ms = std::min(kMaxBackoffMs, 1000 * failures);
      LOG_WARN("telegram polling failed (attempt {}), retry in {} ms: {}", failures, delay_ms,
               what);

      // Спим короткими шагами: иначе stop() ждал бы до 30 секунд.
      const auto deadline =
          std::chrono::steady_clock::now() + std::chrono::milliseconds(delay_ms);
      while (running.load() && std::chrono::steady_clock::now() < deadline) {
        std::this_thread::sleep_for(std::chrono::milliseconds(100));
      }
    }
  }
}

void TelegramBot::Impl::dispatch(const TgBot::Update::Ptr& update) {
  if (update->callbackQuery) {
    auto incoming = map_callback(*update);
    if (!incoming) return;
    enqueue(std::move(*incoming), update->callbackQuery->id);
    return;
  }

  // Пропускаем и команды, и свободный текст: текст нужен FSM /journal add.
  if (update->message && !update->message->text.empty()) {
    enqueue(map_message(*update), {});
  }
}

app::IncomingUpdate TelegramBot::Impl::map_message(const TgBot::Update& update) const {
  const auto& message = update.message;

  app::IncomingUpdate incoming;
  incoming.update_id = update.updateId;
  incoming.chat_id = message->chat ? message->chat->id : 0;
  incoming.user_id = message->from ? message->from->id : 0;
  if (message->from && !message->from->username.empty()) incoming.username = message->from->username;

  auto parsed = parse_command(message->text);
  incoming.command = std::move(parsed.command);
  incoming.args = std::move(parsed.args);
  incoming.text = message->text;

  return incoming;
}

std::optional<app::IncomingUpdate> TelegramBot::Impl::map_callback(const TgBot::Update& update) const {
  const auto& query = update.callbackQuery;
  if (!query || !query->message || !query->from) return std::nullopt;

  app::IncomingUpdate incoming;
  incoming.update_id = update.updateId;
  incoming.chat_id = query->message->chat ? query->message->chat->id : query->from->id;
  incoming.user_id = query->from->id;
  if (!query->from->username.empty()) incoming.username = query->from->username;
  incoming.is_callback = true;
  incoming.callback_data = query->data;

  return incoming;
}

void TelegramBot::Impl::enqueue(app::IncomingUpdate incoming, std::string callback_query_id) {
  const auto update_id = incoming.update_id;

  const bool accepted = workers.try_submit(
      [this, incoming = std::move(incoming), callback_query_id = std::move(callback_query_id)]() {
        process(incoming, callback_query_id);
      });

  if (!accepted) {
    LOG_WARN("worker queue is full, update {} dropped", update_id);
  }
}

void TelegramBot::Impl::process(const app::IncomingUpdate& incoming,
                                const std::string& callback_query_id) {
  // Снимаем «часики» с кнопки сразу: пользователь не должен ждать БД.
  if (!callback_query_id.empty()) answer_callback(callback_query_id);

  std::vector<app::OutgoingMessage> replies;
  try {
    replies = router.handle(incoming);
  } catch (const std::exception& error) {
    LOG_ERROR("router failed on update {}: {}", incoming.update_id, error.what());
    return;
  }

  for (const auto& reply : replies) send_message(reply);
}

void TelegramBot::Impl::answer_callback(const std::string& callback_query_id) {
  try {
    bot.getApi().answerCallbackQuery(callback_query_id);
  } catch (const std::exception& error) {
    LOG_WARN("answerCallbackQuery failed: {}", error.what());
  }
}

void TelegramBot::Impl::send_message(const app::OutgoingMessage& message) {
  try {
    TgBot::InlineKeyboardMarkup::Ptr markup;
    if (!message.keyboard.empty()) {
      markup = std::make_shared<TgBot::InlineKeyboardMarkup>();
      for (const auto& row : message.keyboard) {
        std::vector<TgBot::InlineKeyboardButton::Ptr> buttons;
        buttons.reserve(row.size());
        for (const auto& button : row) {
          auto tg_button = std::make_shared<TgBot::InlineKeyboardButton>();
          tg_button->text = button.text;
          tg_button->callbackData = button.callback_data;
          buttons.push_back(std::move(tg_button));
        }
        markup->inlineKeyboard.push_back(std::move(buttons));
      }
    }

    if (message.attachment) {
      // tgbot-cpp v1.9: sendDocument(chatId, document, thumbnail, caption, replyParameters,
      // replyMarkup, parseMode, ...). InputFile из памяти — файл с полями data/fileName/mimeType.
      auto file = std::make_shared<TgBot::InputFile>();
      file->data = message.attachment->data;
      file->fileName = message.attachment->filename;
      file->mimeType = message.attachment->mime;

      bot.getApi().sendDocument(message.chat_id, file, std::string{}, message.text, nullptr,
                                markup, "HTML");
      return;
    }

    // tgbot-cpp v1.9: sendMessage(chatId, text, linkPreviewOptions, replyParameters,
    // replyMarkup, parseMode, ...). parseMode=HTML: разметка только в авторских строках,
    // данные пользователя не подставляются. Пустой markup эквивалентен nullptr.
    bot.getApi().sendMessage(message.chat_id, message.text, nullptr, nullptr, markup, "HTML");
  } catch (const std::exception& error) {
    LOG_ERROR("send{} failed for chat {}: {}", message.attachment ? "Document" : "Message",
              message.chat_id, error.what());
  }
}

TelegramBot::TelegramBot(BotOptions options, app::UpdateRouter& router, infra::ThreadPool& workers)
    : impl_(std::make_unique<Impl>(std::move(options), router, workers)) {}

TelegramBot::~TelegramBot() { stop(); }

void TelegramBot::start() {
  if (impl_->running.exchange(true)) {
    throw std::logic_error("telegram bot is already running");
  }

  try {
    const auto me = impl_->bot.getApi().getMe();
    LOG_INFO("telegram bot authorized as @{} (id {})", me->username, me->id);
  } catch (const std::exception& error) {
    impl_->running.store(false);
    throw std::runtime_error(std::string{"telegram getMe failed: "} + error.what());
  }

  impl_->poller = std::thread([impl = impl_.get()] { impl->poll_loop(); });
  LOG_INFO("telegram long polling started (timeout {}s)", impl_->options.poll_timeout_s);
}

void TelegramBot::stop() noexcept {
  impl_->running.store(false);
  if (impl_->poller.joinable()) {
    try {
      impl_->poller.join();
    } catch (...) {
    }
  }
}

void TelegramBot::send(const app::OutgoingMessage& message) { impl_->send_message(message); }

}  // namespace p2p::adapters::telegram
