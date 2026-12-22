#include "p2p/app/update_router.hpp"

#include <algorithm>
#include <charconv>
#include <exception>
#include <initializer_list>
#include <optional>
#include <sstream>
#include <stdexcept>
#include <string>
#include <string_view>
#include <utility>

#include "p2p/app/blacklist_service.hpp"
#include "p2p/app/callbacks.hpp"
#include "p2p/app/risk_service.hpp"
#include "p2p/app/scan_service.hpp"
#include "p2p/app/texts.hpp"

namespace p2p::app {
namespace {

constexpr std::string_view kAcceptPrefix = "consent:accept:";
constexpr std::string_view kDeclineData = "consent:decline";

// 16 hex-символов sha256: 64 бита, коллизия пренебрежимо мала,
// а callback_data Telegram ограничен 64 байтами.
constexpr std::size_t kConsentTokenLength = 16;

OutgoingMessage make_message(std::int64_t chat_id, std::string_view text) {
  OutgoingMessage message;
  message.chat_id = chat_id;
  message.text = std::string{text};
  return message;
}

// Подстановка аргументов в шаблон из texts.cpp: каждый "{}" заменяется следующим
// аргументом по порядку (ADR-008).
std::string format_text(std::string_view pattern, std::initializer_list<std::string> args) {
  std::string result;
  result.reserve(pattern.size() + 32);

  auto arg = args.begin();
  std::size_t pos = 0;
  while (pos < pattern.size()) {
    const auto placeholder = pattern.find("{}", pos);
    if (placeholder == std::string_view::npos || arg == args.end()) {
      result.append(pattern.substr(pos));
      break;
    }
    result.append(pattern.substr(pos, placeholder - pos));
    result.append(*arg);
    ++arg;
    pos = placeholder + 2;
  }
  return result;
}

std::string format_text(TextKey key, std::initializer_list<std::string> args) {
  return format_text(tr(key), args);
}

// Telegram отправляет сообщения с parseMode=HTML: пользовательский текст
// (например, причина в чёрном списке) экранируется, чтобы не сломать разметку.
std::string escape_html(std::string_view input) {
  std::string output;
  output.reserve(input.size());
  for (const char c : input) {
    switch (c) {
      case '&':
        output.append("&amp;");
        break;
      case '<':
        output.append("&lt;");
        break;
      case '>':
        output.append("&gt;");
        break;
      case '"':
        output.append("&quot;");
        break;
      default:
        output.push_back(c);
        break;
    }
  }
  return output;
}

std::string_view bl_status_str(domain::BlacklistStatus status) {
  switch (status) {
    case domain::BlacklistStatus::pending:
      return "pending";
    case domain::BlacklistStatus::approved:
      return "approved";
    case domain::BlacklistStatus::rejected:
      return "rejected";
  }
  return "?";
}

// Строгое целое: мусор, пробелы и переполнение дают nullopt.
std::optional<std::int64_t> parse_i64(std::string_view text) {
  if (text.empty()) return std::nullopt;
  std::int64_t value{0};
  const char* begin = text.data();
  const char* end = begin + text.size();
  const auto [ptr, error] = std::from_chars(begin, end, value);
  if (error != std::errc{} || ptr != end) return std::nullopt;
  return value;
}

std::string reason_or_dash(const std::optional<std::string>& reason) {
  return reason ? escape_html(*reason) : std::string{"—"};
}

// Числовые строки собираются здесь; фиксированные фразы — в texts (ADR-008).
OutgoingMessage make_spread_message(std::int64_t chat_id, const SpreadResult& result,
                                    RiskService* risk_service) {
  const auto& profit = result.profit;

  // Риск по каждой ноге отдельно (ADR-014): показываем строку, только если
  // обе оценки актуальны (ok). Иначе — молчим, а не показываем устаревшее число.
  std::string risk_line;
  std::string risk_more;
  if (risk_service != nullptr) {
    const auto buy_risk = risk_service->evaluate_for_offer(result.buy);
    const auto sell_risk = risk_service->evaluate_for_offer(result.sell);
    if (buy_risk.status == domain::RiskStatus::ok &&
        sell_risk.status == domain::RiskStatus::ok && buy_risk.score && sell_risk.score) {
      risk_line = format_text(TextKey::spread_risk_line,
                              {std::to_string(buy_risk.score->value),
                               std::to_string(sell_risk.score->value)});
      risk_more = format_text(TextKey::spread_risk_more,
                              {std::to_string(result.buy.id), std::to_string(result.sell.id)});
    }
  }

  std::ostringstream text;
  text << "Связка из текущего снимка\n\n"
       << "Покупка: " << result.buy.price.to_string(2) << " RUB · продажа: "
       << result.sell.price.to_string(2) << " RUB\n"
       << "Объём: " << result.volume.to_string(2) << " USDT\n"
       << "Вложено: " << profit.buy_cost.to_string(2) << " RUB · выручка: "
       << profit.sell_proceeds.to_string(2) << " RUB\n\n"
       << "Издержки (биржа " << result.params.exchange_fee_buy.to_string(2) << "%, платёжка "
       << result.params.payment_fee_buy.to_string(2) << "%, проскальзывание "
       << result.params.slippage_buy.to_string(2) << "% на ногу):\n"
       << "• комиссии площадок: " << profit.exchange_fees.to_string(2) << " RUB\n"
       << "• платёжные комиссии: " << profit.payment_fees.to_string(2) << " RUB\n"
       << "• проскальзывание: " << profit.slippage_cost.to_string(2)
       << " RUB (уже учтено в ценах)\n"
       << "• risk_cost: " << profit.risk_cost.to_string(2)
       << " RUB (риск показывается рядом и не вычитается)\n"
       << "Итого издержек: " << profit.total_fees.to_string(2) << " RUB\n\n"
       << "Чистая прибыль: " << profit.net_profit.to_string(2) << " RUB ("
       << profit.net_profit_pct.to_string(2) << "% от вложенного)\n"
       << "Безубыточная цена продажи: " << profit.break_even_sell_price.to_string(2) << " RUB\n\n"
       << "Контрагенты: покупка — рейтинг " << result.buy.counterparty_rating << "/100, "
       << result.buy.completed_orders << " сделок; продажа — рейтинг "
       << result.sell.counterparty_rating << "/100, " << result.sell.completed_orders
       << " сделок.\n\n";

  if (!risk_line.empty()) {
    text << risk_line << '\n' << risk_more << "\n\n";
  }

  text << tr(TextKey::scan_disclaimer);

  return make_message(chat_id, text.str());
}

constexpr std::size_t kMaxFilterButtons = 6;
constexpr std::size_t kFilterButtonsPerRow = 3;

// Активный фильтр визуально помечается галочкой: в inline-кнопках Telegram
// нельзя выделить жирным, поэтому метка — часть текста кнопки.
std::string filter_button_text(std::string_view label, bool active) {
  return active ? "✓ " + std::string{label} : std::string{label};
}

// Кнопки под /scan: детали связок (spread:*) и фильтры способов оплаты (scan:*).
// Битые id и коды в callback_data не попадают: кнопка пропускается с записью в лог.
void append_scan_keyboard(OutgoingMessage& message, const ScanResult& result,
                          const ScanFilters& filters, ILogSink& log) {
  for (std::size_t i = 0; i < result.candidates.size(); ++i) {
    const auto& candidate = result.candidates[i];
    if (candidate.buy.id <= 0 || candidate.sell.id <= 0) {
      log.warn("scan candidate without offer ids skipped");
      continue;
    }

    try {
      const auto data = make_spread_callback(candidate.buy.id, candidate.sell.id);
      std::string label = std::string{tr(TextKey::btn_details)} + " №" + std::to_string(i + 1);

      std::vector<InlineButton> row;
      row.push_back(InlineButton{std::move(label), data});
      message.keyboard.push_back(std::move(row));
    } catch (const std::exception& error) {
      log.warn("spread button skipped: " + std::string(error.what()));
    }
  }

  // «Все» + до 6 способов оплаты из снимка; активный фильтр показывается первым,
  // чтобы не потеряться при обрезке до топ-6.
  std::vector<std::string> codes = result.payment_methods;
  if (!filters.payment_method.empty()) {
    const auto active = std::find(codes.begin(), codes.end(), filters.payment_method);
    if (active != codes.end()) {
      std::rotate(codes.begin(), active, active + 1);
    } else {
      codes.insert(codes.begin(), filters.payment_method);
    }
  }
  if (codes.size() > kMaxFilterButtons) codes.resize(kMaxFilterButtons);

  std::vector<InlineButton> buttons;
  buttons.reserve(codes.size() + 1);
  buttons.push_back(InlineButton{
      filter_button_text(tr(TextKey::btn_all_payments), filters.payment_method.empty()),
      std::string{kScanAll}});

  for (const auto& code : codes) {
    auto data = make_payment_filter_callback(code);
    if (!data) {
      // Код не проходит контракт callback_data (формат или длина) — кнопка не создаётся.
      log.warn("payment filter button skipped: invalid callback code");
      continue;
    }
    buttons.push_back(InlineButton{
        filter_button_text(payment_method_label(code), code == filters.payment_method),
        std::move(*data)});
  }

  for (std::size_t i = 0; i < buttons.size(); i += kFilterButtonsPerRow) {
    const auto end = std::min(i + kFilterButtonsPerRow, buttons.size());
    std::vector<InlineButton> row;
    row.reserve(end - i);
    for (std::size_t j = i; j < end; ++j) row.push_back(std::move(buttons[j]));
    message.keyboard.push_back(std::move(row));
  }
}

}  // namespace

UpdateRouter::UpdateRouter(domain::IUserRepository& users, domain::IConsentRepository& consents,
                           IUpdateDedup& dedup, IHasher& hasher, ILogSink& log, ScanService* scans,
                           RiskService* risk_service, BlacklistService* blacklist_service)
    : UpdateRouter(users, consents, dedup, hasher, log, current_disclaimer(), scans,
                   risk_service, blacklist_service) {}

UpdateRouter::UpdateRouter(domain::IUserRepository& users, domain::IConsentRepository& consents,
                           IUpdateDedup& dedup, IHasher& hasher, ILogSink& log,
                           DisclaimerDocument disclaimer, ScanService* scans,
                           RiskService* risk_service, BlacklistService* blacklist_service)
    : users_(users),
      consents_(consents),
      dedup_(dedup),
      log_(log),
      disclaimer_(disclaimer),
      consent_version_{std::string{disclaimer_.version}, hasher.sha256(disclaimer_.text)},
      scans_(scans),
      risk_service_(risk_service),
      blacklist_service_(blacklist_service) {
  if (consent_version_.sha256.size() < kConsentTokenLength) {
    throw std::logic_error("consent hash is too short for a callback token");
  }
}

std::vector<OutgoingMessage> UpdateRouter::handle(const IncomingUpdate& update) {
  if (!dedup_.first_seen(update.update_id)) {
    log_.info("duplicate update ignored: " + std::to_string(update.update_id));
    return {};
  }

  try {
    return update.is_callback ? handle_callback(update) : handle_command(update);
  } catch (const std::exception& error) {
    // Важно: при ошибке БД дисклеймер не показываем повторно, иначе «сбой» выглядит
    // как «пользователь не давал согласия». Честнее сказать про недоступность сервиса.
    log_.warn("update " + std::to_string(update.update_id) + " failed: " + error.what());
    return {make_message(update.chat_id, tr(TextKey::service_unavailable))};
  }
}

std::vector<OutgoingMessage> UpdateRouter::handle_command(const IncomingUpdate& update) {
  if (update.command == "/start") return handle_start(update);
  if (update.command == "/scan") return handle_scan(update);
  if (update.command == "/risk") return handle_risk(update);
  if (update.command == "/blacklist") return handle_blacklist(update);
  if (update.command == "/admin") return handle_admin(update);
  if (update.command == "/help") {
    return {make_message(update.chat_id, tr(TextKey::help))};
  }
  return {make_message(update.chat_id, tr(TextKey::unknown_command))};
}

std::vector<OutgoingMessage> UpdateRouter::handle_start(const IncomingUpdate& update) {
  const auto user = users_.find_by_external_id(update.user_id);

  if (user && user->status == domain::UserStatus::blocked) {
    return {make_message(update.chat_id, tr(TextKey::access_denied))};
  }

  // Согласие проверяем по тексту, а не по номеру версии.
  if (consents_.has_consent(update.user_id, domain::ConsentDocument::risk_disclaimer,
                            consent_version_.sha256)) {
    return {make_message(update.chat_id, tr(TextKey::menu_stub))};
  }

  return {disclaimer_prompt(update.chat_id)};
}

std::vector<OutgoingMessage> UpdateRouter::handle_scan(const IncomingUpdate& update) {
  ScanFilters filters;
  if (!update.args.empty()) filters.payment_method = update.args.front();
  return scan_reply(update.chat_id, filters);
}

std::vector<OutgoingMessage> UpdateRouter::handle_scan_callback(const IncomingUpdate& update) {
  if (scans_ == nullptr) {
    return {make_message(update.chat_id, tr(TextKey::scan_unavailable))};
  }

  const auto parsed = parse_scan_callback(update.callback_data);
  if (!parsed) {
    // Содержимое не логируем: это данные клиента, в них может быть что угодно.
    log_.warn("malformed scan callback of length " +
              std::to_string(update.callback_data.size()));
    return {make_message(update.chat_id, tr(TextKey::scan_invalid))};
  }

  ScanFilters filters;
  if (parsed->kind == ScanCallback::Kind::payment) filters.payment_method = parsed->code;
  return scan_reply(update.chat_id, filters);
}

std::vector<OutgoingMessage> UpdateRouter::scan_reply(std::int64_t chat_id,
                                                     const ScanFilters& filters) {
  if (scans_ == nullptr) {
    return {make_message(chat_id, tr(TextKey::scan_unavailable))};
  }

  const auto result = scans_->scan(domain::OfferQuery{}, filters);

  if (result.status == ScanStatus::provider_disabled) {
    return {make_message(chat_id, tr(TextKey::scan_disabled))};
  }
  if (result.status != ScanStatus::ok || result.candidates.empty()) {
    TextKey key = TextKey::scan_empty;
    if (!filters.payment_method.empty()) {
      // Различаем «код отсутствует в снимке» (кнопка устарела) и «код есть, но пар нет».
      const bool known =
          std::find(result.payment_methods.begin(), result.payment_methods.end(),
                    filters.payment_method) != result.payment_methods.end();
      key = known ? TextKey::scan_filter_no_data : TextKey::scan_filter_unknown;
    }
    return {make_message(chat_id, tr(key))};
  }

  std::ostringstream text;
  text << tr(TextKey::scan_header);

  int index = 0;
  for (const auto& candidate : result.candidates) {
    ++index;
    text << "\n\n"
         << index << ". покупка " << candidate.buy.price.to_string(2) << " → продажа "
         << candidate.sell.price.to_string(2) << "\nобъём " << candidate.volume.to_string(2)
         << " USDT · прибыль " << candidate.profit.net_profit.to_string(2) << " RUB ("
         << candidate.profit.net_profit_pct.to_string(2) << "%)";
  }

  text << "\n\n" << tr(TextKey::scan_disclaimer);

  OutgoingMessage reply = make_message(chat_id, text.str());
  append_scan_keyboard(reply, result, filters, log_);
  return {std::move(reply)};
}

std::vector<OutgoingMessage> UpdateRouter::handle_spread(const IncomingUpdate& update) {
  if (scans_ == nullptr) {
    return {make_message(update.chat_id, tr(TextKey::spread_unavailable))};
  }

  const auto parsed = parse_spread_callback(update.callback_data);
  if (!parsed) {
    // Содержимое не логируем: это данные клиента, в них может быть что угодно.
    log_.warn("malformed spread callback of length " +
              std::to_string(update.callback_data.size()));
    return {make_message(update.chat_id, tr(TextKey::spread_invalid))};
  }

  const auto result = scans_->spread(parsed->buy_id, parsed->sell_id);

  switch (result.status) {
    case SpreadStatus::provider_disabled:
      return {make_message(update.chat_id, tr(TextKey::spread_disabled))};

    case SpreadStatus::invalid:
      return {make_message(update.chat_id, tr(TextKey::spread_invalid))};

    case SpreadStatus::not_found:
      return {make_message(update.chat_id, tr(TextKey::spread_not_found))};

    case SpreadStatus::stale:
      return {make_message(update.chat_id, tr(TextKey::spread_stale))};

    case SpreadStatus::no_volume:
      return {make_message(update.chat_id, tr(TextKey::spread_no_volume))};

    case SpreadStatus::ok:
      break;
  }

  return {make_spread_message(update.chat_id, result, risk_service_)};
}

std::vector<OutgoingMessage> UpdateRouter::handle_risk(const IncomingUpdate& update) {
  const std::int64_t chat_id = update.chat_id;

  // /risk <offer_id>: без аргумента или с мусором — тот же ответ, что и для несуществующего id.
  if (update.args.empty()) {
    return {make_message(chat_id, tr(TextKey::risk_not_found))};
  }

  const auto offer_id = parse_i64(update.args.front());
  if (!offer_id) {
    return {make_message(chat_id, tr(TextKey::risk_not_found))};
  }

  if (risk_service_ == nullptr) {
    return {make_message(chat_id, tr(TextKey::risk_unavailable))};
  }

  const auto result = risk_service_->evaluate(*offer_id);

  switch (result.status) {
    case domain::RiskStatus::not_found:
      return {make_message(chat_id, tr(TextKey::risk_not_found))};
    case domain::RiskStatus::stale:
      return {make_message(chat_id, tr(TextKey::risk_stale))};
    case domain::RiskStatus::ok:
      break;
  }

  // status == ok: RiskService всегда кладёт сюда offer и score.
  if (!result.offer || !result.score) {
    return {make_message(chat_id, tr(TextKey::risk_unavailable))};
  }

  const auto& offer = *result.offer;
  const auto& score = *result.score;
  const auto& factors = score.factors;

  std::ostringstream text;
  text << format_text(TextKey::risk_header, {std::to_string(*offer_id)}) << '\n'
       << format_text(TextKey::risk_score_line, {std::to_string(score.value)}) << "\n\n"
       << tr(TextKey::risk_factors_header) << '\n'
       << format_text(TextKey::risk_factor_rating,
                      {std::to_string(offer.counterparty_rating), std::to_string(factors.rating)})
       << '\n'
       << format_text(TextKey::risk_factor_orders,
                      {std::to_string(offer.completed_orders), std::to_string(factors.orders)})
       << '\n'
       << format_text(TextKey::risk_factor_age,
                      {std::to_string(offer.account_age_days), std::to_string(factors.age)})
       << '\n'
       << format_text(TextKey::risk_factor_kind,
                      {std::string{domain::to_string(offer.payment_method_kind)},
                       std::to_string(factors.payment)});

  if (result.blacklist_hit) {
    // Флаг уже учтён в factors.payment (max(kind, 20)); строка поясняет, откуда +20.
    text << '\n' << tr(TextKey::risk_blacklist_hit);
  }

  text << "\n\n" << tr(TextKey::risk_checklist) << "\n\n" << tr(TextKey::risk_disclaimer);

  return {make_message(chat_id, text.str())};
}

std::vector<OutgoingMessage> UpdateRouter::handle_blacklist(const IncomingUpdate& update) {
  const std::int64_t chat_id = update.chat_id;

  if (update.args.empty()) {
    return {make_message(chat_id, tr(TextKey::bl_usage))};
  }

  if (blacklist_service_ == nullptr) {
    return {make_message(chat_id, tr(TextKey::service_unavailable))};
  }

  const auto& sub = update.args.front();

  if (sub == "add") {
    if (update.args.size() < 2) {
      return {make_message(chat_id, tr(TextKey::bl_usage))};
    }

    // Причина — всё, что после кода, склеенное пробелами (аргументы уже разбиты).
    std::optional<std::string> reason;
    if (update.args.size() > 2) {
      std::string joined;
      for (std::size_t i = 2; i < update.args.size(); ++i) {
        if (i > 2) joined.push_back(' ');
        joined += update.args[i];
      }
      if (!joined.empty()) reason = std::move(joined);
    }

    const auto result = blacklist_service_->add(update.user_id, update.args[1], std::move(reason));
    switch (result.status) {
      case BlacklistResultStatus::ok:
        return {make_message(chat_id,
                             format_text(TextKey::bl_added,
                                         {std::to_string(result.entry_id.value_or(0))}))};
      case BlacklistResultStatus::consent_required:
        return {make_message(chat_id, tr(TextKey::bl_add_consent_required))};
      case BlacklistResultStatus::invalid:
        return {make_message(chat_id, tr(TextKey::bl_add_invalid_code))};
      case BlacklistResultStatus::already_exists:
        return {make_message(chat_id, tr(TextKey::bl_add_duplicate))};
      case BlacklistResultStatus::not_found:
      case BlacklistResultStatus::forbidden:
        break;
    }
    return {make_message(chat_id, tr(TextKey::service_unavailable))};
  }

  if (sub == "list") {
    const auto result = blacklist_service_->list(update.user_id);

    if (result.status == BlacklistResultStatus::forbidden) {
      // Пользователя ещё нет в БД: он не давал согласия и ничего не добавлял.
      return {make_message(chat_id, tr(TextKey::bl_list_empty))};
    }
    if (result.status != BlacklistResultStatus::ok) {
      return {make_message(chat_id, tr(TextKey::service_unavailable))};
    }
    if (result.entries.empty()) {
      return {make_message(chat_id, tr(TextKey::bl_list_empty))};
    }

    std::ostringstream text;
    text << tr(TextKey::bl_list_header);
    for (const auto& entry : result.entries) {
      // В БД хранится хэш, а не код: показываем хэш, чтобы пользователь узнал запись.
      text << '\n'
           << format_text(TextKey::bl_list_item,
                          {std::to_string(entry.id), std::string{bl_status_str(entry.status)},
                           entry.value_hash, reason_or_dash(entry.reason)});
    }
    return {make_message(chat_id, text.str())};
  }

  if (sub == "remove") {
    if (update.args.size() < 2) {
      return {make_message(chat_id, tr(TextKey::bl_usage))};
    }

    const auto entry_id = parse_i64(update.args[1]);
    if (!entry_id) {
      return {make_message(chat_id, tr(TextKey::bl_usage))};
    }

    const auto result = blacklist_service_->remove(update.user_id, *entry_id);
    switch (result.status) {
      case BlacklistResultStatus::ok:
        return {make_message(chat_id, format_text(TextKey::bl_removed,
                                                  {std::to_string(*entry_id)}))};
      case BlacklistResultStatus::forbidden:
        return {make_message(chat_id, tr(TextKey::bl_remove_forbidden))};
      case BlacklistResultStatus::not_found:
        return {make_message(chat_id, tr(TextKey::bl_remove_not_found))};
      case BlacklistResultStatus::consent_required:
        return {make_message(chat_id, tr(TextKey::bl_remove_consent_required))};
      case BlacklistResultStatus::invalid:
      case BlacklistResultStatus::already_exists:
        break;
    }
    return {make_message(chat_id, tr(TextKey::service_unavailable))};
  }

  return {make_message(chat_id, tr(TextKey::bl_usage))};
}

std::vector<OutgoingMessage> UpdateRouter::handle_admin(const IncomingUpdate& update) {
  const std::int64_t chat_id = update.chat_id;

  if (blacklist_service_ == nullptr) {
    return {make_message(chat_id, tr(TextKey::service_unavailable))};
  }

  // Синтаксис проверяем до обращения к сервису; права на содержательные
  // команды (pending/approve/reject) проверяет BlacklistService.
  if (update.args.empty() || update.args.front() != "blacklist") {
    return {make_message(chat_id, tr(TextKey::admin_bl_usage))};
  }

  if (update.args.size() < 2) {
    return {make_message(chat_id, tr(TextKey::admin_bl_usage))};
  }

  const auto& action = update.args[1];

  if (action == "pending") {
    const auto result = blacklist_service_->list_pending(update.user_id);
    if (result.status == BlacklistResultStatus::forbidden) {
      return {make_message(chat_id, tr(TextKey::admin_bl_forbidden))};
    }
    if (result.status != BlacklistResultStatus::ok) {
      return {make_message(chat_id, tr(TextKey::service_unavailable))};
    }
    if (result.entries.empty()) {
      return {make_message(chat_id, tr(TextKey::admin_bl_pending_empty))};
    }

    std::ostringstream text;
    text << tr(TextKey::admin_bl_pending_header);
    for (const auto& entry : result.entries) {
      text << '\n'
           << format_text(TextKey::admin_bl_pending_item,
                          {std::to_string(entry.id), entry.value_hash,
                           std::to_string(entry.added_by), reason_or_dash(entry.reason)});
    }
    return {make_message(chat_id, text.str())};
  }

  if (action == "approve" || action == "reject") {
    if (update.args.size() < 3) {
      return {make_message(chat_id, tr(TextKey::admin_bl_usage))};
    }

    const auto entry_id = parse_i64(update.args[2]);
    if (!entry_id) {
      return {make_message(chat_id, tr(TextKey::admin_bl_usage))};
    }

    const bool approve = action == "approve";
    const auto result = approve ? blacklist_service_->approve(update.user_id, *entry_id)
                               : blacklist_service_->reject(update.user_id, *entry_id);

    switch (result.status) {
      case BlacklistResultStatus::ok:
        return {make_message(
            chat_id,
            format_text(approve ? TextKey::admin_bl_approved : TextKey::admin_bl_rejected,
                        {std::to_string(*entry_id)}))};
      case BlacklistResultStatus::forbidden:
        return {make_message(chat_id, tr(TextKey::admin_bl_forbidden))};
      case BlacklistResultStatus::not_found:
        return {make_message(chat_id, tr(TextKey::admin_bl_not_found))};
      case BlacklistResultStatus::consent_required:
      case BlacklistResultStatus::invalid:
      case BlacklistResultStatus::already_exists:
        break;
    }
    return {make_message(chat_id, tr(TextKey::service_unavailable))};
  }

  return {make_message(chat_id, tr(TextKey::admin_bl_usage))};
}

std::vector<OutgoingMessage> UpdateRouter::handle_callback(const IncomingUpdate& update) {
  if (update.callback_data == kDeclineData) {
    // Согласие не даём, в БД ничего не пишем. Бот не инициирует сообщения до согласия.
    return {make_message(update.chat_id, tr(TextKey::consent_declined))};
  }

  // /spread — read-only drill-down, consent не нужен (ADR-011, ADR-013).
  if (update.callback_data.rfind(kSpreadPrefix, 0) == 0) {
    return handle_spread(update);
  }

  // Фильтры /scan (scan:all, scan:pm:<code>) — тоже read-only.
  if (update.callback_data.rfind(kScanPrefix, 0) == 0) {
    return handle_scan_callback(update);
  }

  if (update.callback_data.rfind(kAcceptPrefix, 0) != 0) {
    return {};
  }

  const std::string_view pressed_token =
      std::string_view{update.callback_data}.substr(kAcceptPrefix.size());

  if (pressed_token != consent_token()) {
    // Кнопка из старого сообщения или текст изменили, не подняв версию.
    // Показываем актуальную редакцию, согласие не пишем.
    log_.warn("stale consent button: pressed=" + std::string{pressed_token} + " actual=" +
              consent_token());
    return {disclaimer_prompt(update.chat_id)};
  }

  const auto user = users_.find_by_external_id(update.user_id);
  if (user && user->status == domain::UserStatus::blocked) {
    return {make_message(update.chat_id, tr(TextKey::access_denied))};
  }

  try {
    // Идемпотентно на уровне БД: ключ (user_id, document, document_sha256).
    consents_.grant(update.user_id, update.username, domain::ConsentDocument::risk_disclaimer,
                    consent_version_);
  } catch (const std::exception& error) {
    log_.warn("consent grant failed: " + std::string{error.what()});
    return {make_message(update.chat_id, tr(TextKey::consent_save_failed))};
  }

  return {make_message(update.chat_id, tr(TextKey::consent_accepted)),
          make_message(update.chat_id, tr(TextKey::menu_stub))};
}

OutgoingMessage UpdateRouter::disclaimer_prompt(std::int64_t chat_id) const {
  OutgoingMessage message = make_message(chat_id, disclaimer_.text);

  std::vector<InlineButton> row;
  row.push_back(InlineButton{std::string{tr(TextKey::btn_accept)},
                             "consent:accept:" + consent_token()});
  row.push_back(InlineButton{std::string{tr(TextKey::btn_decline)}, std::string{kDeclineData}});
  message.keyboard.push_back(std::move(row));

  return message;
}

std::string UpdateRouter::consent_token() const {
  return consent_version_.sha256.substr(0, kConsentTokenLength);
}

}  // namespace p2p::app
