#pragma once

#include <cstdint>
#include <memory>
#include <string>

namespace p2p::app {
class UpdateRouter;
struct OutgoingMessage;
}  // namespace p2p::app

namespace p2p::infra {
class ThreadPool;
}

namespace p2p::adapters::telegram {

struct BotOptions {
  std::string token;
  std::int32_t poll_timeout_s{10};
  std::int32_t poll_limit{100};
};

// Telegram-адаптер: единственное место, где живут типы tgbot-cpp.
// Домен и app про Telegram не знают.
class TelegramBot {
 public:
  TelegramBot(BotOptions options, app::UpdateRouter& router, infra::ThreadPool& workers);
  ~TelegramBot();

  TelegramBot(const TelegramBot&) = delete;
  TelegramBot& operator=(const TelegramBot&) = delete;
  TelegramBot(TelegramBot&&) = delete;
  TelegramBot& operator=(TelegramBot&&) = delete;

  // Проверяет токен через getMe и запускает поток long-polling.
  void start();

  // Останавливает polling. Возврат не дольше poll_timeout_s.
  void stop() noexcept;

  void send(const app::OutgoingMessage& message);

 private:
  struct Impl;
  std::unique_ptr<Impl> impl_;
};

}  // namespace p2p::adapters::telegram
