#include "p2p/app/update_router.hpp"

#include <algorithm>
#include <charconv>
#include <chrono>
#include <cstdio>
#include <exception>
#include <initializer_list>
#include <optional>
#include <sstream>
#include <stdexcept>
#include <string>
#include <string_view>
#include <utility>

#include "p2p/app/alert_fsm.hpp"
#include "p2p/app/alert_service.hpp"
#include "p2p/app/alert_validation.hpp"
#include "p2p/app/blacklist_service.hpp"
#include "p2p/app/callbacks.hpp"
#include "p2p/app/journal_fsm.hpp"
#include "p2p/app/journal_validation.hpp"
#include "p2p/app/risk_service.hpp"
#include "p2p/app/scan_service.hpp"
#include "p2p/app/texts.hpp"
#include "p2p/app/trade_service.hpp"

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
                                    RiskService* risk_service, TradeService* trade_service,
                                    JournalFsm* journal_fsm, domain::IOfferRepository* offers) {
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

  OutgoingMessage message = make_message(chat_id, text.str());

  // «В журнал» — только когда журнал и FSM подключены и есть каталог ставок.
  if (trade_service != nullptr && journal_fsm != nullptr && offers != nullptr &&
      result.buy.id > 0 && result.sell.id > 0) {
    try {
      message.keyboard.push_back({InlineButton{std::string{tr(TextKey::journal_btn_add)},
                                               make_journal_add_callback(result.buy.id,
                                                                         result.sell.id)}});
    } catch (const std::exception&) {
      // id не проходят контракт callback_data — кнопка не создаётся.
    }
  }

  return message;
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

// ---------- журнал сделок (этап 4b) ----------

std::string format_time_utc_short(std::chrono::system_clock::time_point tp) {
  const auto seconds = std::chrono::floor<std::chrono::seconds>(tp);
  const auto day = std::chrono::floor<std::chrono::days>(seconds);
  const std::chrono::year_month_day ymd{day};
  const std::chrono::hh_mm_ss hms{seconds - day};

  char buffer[32];
  std::snprintf(buffer, sizeof(buffer), "%04d-%02u-%02u %02d:%02d UTC",
                static_cast<int>(ymd.year()), static_cast<unsigned>(ymd.month()),
                static_cast<unsigned>(ymd.day()), static_cast<int>(hms.hours().count()),
                static_cast<int>(hms.minutes().count()));
  return buffer;
}

std::string format_date_utc(std::chrono::system_clock::time_point tp) {
  const auto day = std::chrono::floor<std::chrono::days>(tp);
  const std::chrono::year_month_day ymd{day};

  char buffer[16];
  std::snprintf(buffer, sizeof(buffer), "%04d-%02u-%02u", static_cast<int>(ymd.year()),
                static_cast<unsigned>(ymd.month()), static_cast<unsigned>(ymd.day()));
  return buffer;
}

std::optional<domain::DynamicMoney> parse_money(std::string_view text, std::string_view currency) {
  try {
    return domain::DynamicMoney::parse(text, currency);
  } catch (const domain::NumericError&) {
    return std::nullopt;
  }
}

std::string period_label(Period period) {
  switch (period) {
    case Period::today:
      return std::string{tr(TextKey::journal_btn_period_today)};
    case Period::week:
      return std::string{tr(TextKey::journal_btn_period_week)};
    case Period::month:
      return std::string{tr(TextKey::journal_btn_period_month)};
    case Period::all:
      return std::string{tr(TextKey::journal_btn_period_all)};
  }
  return {};
}

std::string text_or_dash(const std::optional<std::string>& value) {
  return value ? escape_html(*value) : std::string{"—"};
}

std::vector<std::vector<InlineButton>> make_period_keyboard(Period active, bool stats_mode) {
  const Period periods[] = {Period::today, Period::week, Period::month, Period::all};
  const TextKey labels[] = {TextKey::journal_btn_period_today, TextKey::journal_btn_period_week,
                            TextKey::journal_btn_period_month, TextKey::journal_btn_period_all};

  std::vector<InlineButton> row;
  row.reserve(4);
  for (std::size_t index = 0; index < 4; ++index) {
    const Period period = periods[index];
    const std::string callback = stats_mode ? make_journal_stats_callback(period)
                                            : make_journal_list_callback(period, 0);
    row.push_back(InlineButton{filter_button_text(tr(labels[index]), period == active), callback});
  }
  return {std::move(row)};
}

std::vector<std::vector<InlineButton>> make_payment_method_keyboard(const JournalDraft& draft) {
  std::vector<InlineButton> row;
  if (draft.payment_method_code) {
    row.push_back(InlineButton{std::string{tr(TextKey::journal_btn_keep)},
                               make_journal_step_callback(JournalStepAction::keep)});
  }
  row.push_back(InlineButton{std::string{tr(TextKey::journal_btn_skip)},
                             make_journal_step_callback(JournalStepAction::skip)});
  return {std::move(row)};
}

std::vector<std::vector<InlineButton>> make_notes_keyboard() {
  return {{InlineButton{std::string{tr(TextKey::journal_btn_skip)},
                        make_journal_step_callback(JournalStepAction::skip)}}};
}

std::vector<std::vector<InlineButton>> make_confirm_keyboard() {
  std::vector<InlineButton> row;
  row.push_back(InlineButton{std::string{tr(TextKey::journal_confirm_yes)},
                             make_journal_confirm_callback(JournalConfirmAction::yes)});
  row.push_back(InlineButton{std::string{tr(TextKey::journal_confirm_no)},
                             make_journal_confirm_callback(JournalConfirmAction::no)});
  return {std::move(row)};
}

std::string confirm_summary(const JournalDraft& draft) {
  return format_text(TextKey::journal_add_confirm_line,
                     {draft.platform_code,
                      draft.asset,
                      draft.fiat,
                      draft.buy_price.to_string(2),
                      draft.fiat,
                      draft.sell_price.to_string(2),
                      draft.fiat,
                      draft.volume.to_string(2),
                      draft.asset,
                      draft.fees.to_string(2),
                      draft.fiat,
                      text_or_dash(draft.payment_method_code),
                      text_or_dash(draft.notes)});
}

OutgoingMessage make_confirm_message(std::int64_t chat_id, const JournalDraft& draft) {
  OutgoingMessage message =
      make_message(chat_id, confirm_summary(draft) + "\n\n" + std::string{tr(TextKey::journal_add_ask_confirm)});
  message.keyboard = make_confirm_keyboard();
  return message;
}

std::vector<std::vector<InlineButton>> make_journal_list_keyboard(Period period, std::size_t page,
                                                                  std::size_t total) {
  std::vector<std::vector<InlineButton>> keyboard = make_period_keyboard(period, false);

  const std::size_t pages =
      std::max<std::size_t>(1, (total + TradeListResult::kPageSize - 1) / TradeListResult::kPageSize);
  std::vector<InlineButton> navigation;
  if (page > 0) {
    navigation.push_back(InlineButton{std::string{tr(TextKey::journal_btn_prev)},
                                      make_journal_list_callback(period, page - 1)});
  }
  if (pages > 0 && page < pages - 1) {
    navigation.push_back(InlineButton{std::string{tr(TextKey::journal_btn_next)},
                                      make_journal_list_callback(period, page + 1)});
  }
  if (!navigation.empty()) keyboard.push_back(std::move(navigation));

  std::vector<InlineButton> actions;
  actions.push_back(InlineButton{std::string{tr(TextKey::journal_btn_export)},
                                 make_journal_export_callback()});
  actions.push_back(InlineButton{std::string{tr(TextKey::journal_btn_stats)},
                                 make_journal_stats_callback(period)});
  keyboard.push_back(std::move(actions));
  return keyboard;
}

// ---------- алерты (этап 5b) ----------

std::string join_csv(const std::vector<std::string>& values) {
  std::string result;
  for (std::size_t index = 0; index < values.size(); ++index) {
    if (index > 0) result += ", ";
    result += values[index];
  }
  return result;
}

std::vector<std::vector<InlineButton>> make_alert_skip_keyboard() {
  return {{InlineButton{std::string{tr(TextKey::alert_button_skip)},
                        make_alert_step_callback(AlertStepAction::skip)}}};
}

std::vector<std::vector<InlineButton>> make_alert_confirm_keyboard() {
  return {
      {InlineButton{std::string{tr(TextKey::alert_button_save)},
                    make_alert_confirm_callback(AlertConfirmAction::yes)}},
      {InlineButton{std::string{tr(TextKey::alert_button_cancel)},
                    make_alert_confirm_callback(AlertConfirmAction::no)}},
  };
}

std::string render_alert_confirm(const AlertDraft& draft) {
  const std::string min_profit =
      draft.min_net_profit ? draft.min_net_profit->to_string(2) : std::string{"—"};
  const std::string max_risk =
      draft.max_risk ? std::to_string(*draft.max_risk) : std::string{"—"};
  const std::string assets = draft.assets.empty() ? std::string{"—"} : join_csv(draft.assets);
  const std::string fiats = draft.fiats.empty() ? std::string{"—"} : join_csv(draft.fiats);
  const std::string methods =
      draft.payment_methods.empty() ? std::string{"—"} : join_csv(draft.payment_methods);
  const std::string quiet_hours =
      draft.quiet_hours ? draft.quiet_hours->first + "-" + draft.quiet_hours->second
                        : std::string{"—"};
  return format_text(TextKey::alert_set_confirm_line,
                     {min_profit, max_risk, assets, fiats, methods, quiet_hours}) +
         "\n\n" + std::string{tr(TextKey::alert_set_ask_confirm)};
}

OutgoingMessage make_alert_ask_message(std::int64_t chat_id, TextKey key) {
  OutgoingMessage message = make_message(chat_id, tr(key));
  message.keyboard = make_alert_skip_keyboard();
  return message;
}

OutgoingMessage make_alert_confirm_message(std::int64_t chat_id, const AlertDraft& draft) {
  OutgoingMessage message = make_message(chat_id, render_alert_confirm(draft));
  message.keyboard = make_alert_confirm_keyboard();
  return message;
}

}  // namespace

UpdateRouter::UpdateRouter(domain::IUserRepository& users, domain::IConsentRepository& consents,
                           IUpdateDedup& dedup, IHasher& hasher, ILogSink& log, ScanService* scans,
                           RiskService* risk_service, BlacklistService* blacklist_service,
                           TradeService* trade_service, JournalFsm* journal_fsm,
                           domain::IOfferRepository* offers, AlertService* alert_service,
                           AlertFsm* alert_fsm)
    : UpdateRouter(users, consents, dedup, hasher, log, current_disclaimer(), scans,
                   risk_service, blacklist_service, trade_service, journal_fsm, offers,
                   alert_service, alert_fsm) {}

UpdateRouter::UpdateRouter(domain::IUserRepository& users, domain::IConsentRepository& consents,
                           IUpdateDedup& dedup, IHasher& hasher, ILogSink& log,
                           DisclaimerDocument disclaimer, ScanService* scans,
                           RiskService* risk_service, BlacklistService* blacklist_service,
                           TradeService* trade_service, JournalFsm* journal_fsm,
                           domain::IOfferRepository* offers, AlertService* alert_service,
                           AlertFsm* alert_fsm)
    : users_(users),
      consents_(consents),
      dedup_(dedup),
      log_(log),
      disclaimer_(disclaimer),
      consent_version_{std::string{disclaimer_.version}, hasher.sha256(disclaimer_.text)},
      scans_(scans),
      risk_service_(risk_service),
      blacklist_service_(blacklist_service),
      trade_service_(trade_service),
      journal_fsm_(journal_fsm),
      offers_(offers),
      alert_service_(alert_service),
      alert_fsm_(alert_fsm) {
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
    if (update.is_callback) return handle_callback(update);
    if (!update.command.empty()) return handle_command(update);

    // Обычный текст: потребитель — активный черновик /journal add или /alerts set.
    // Приоритет у журнала; при старте одного FSM другой сбрасывается.
    // Без черновика молчим (как и раньше, когда адаптер не пропускал свободный текст).
    if (!update.text.empty()) {
      if (journal_fsm_ != nullptr) {
        const auto draft = journal_fsm_->get(update.user_id);
        if (draft) return {handle_journal_fsm_input(update, *draft)};
      }
      if (alert_fsm_ != nullptr) {
        const auto draft = alert_fsm_->get(update.user_id);
        if (draft) return {handle_alert_fsm_input(update, *draft)};
      }
    }
    return {};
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
  if (update.command == "/journal") return handle_journal(update);
  if (update.command == "/alerts" || update.command == "alerts") return handle_alerts(update);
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

  return {make_spread_message(update.chat_id, result, risk_service_, trade_service_,
                              journal_fsm_, offers_)};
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

std::vector<OutgoingMessage> UpdateRouter::handle_journal(const IncomingUpdate& update) {
  const std::int64_t chat_id = update.chat_id;
  const auto& args = update.args;

  if (args.empty()) return {make_message(chat_id, tr(TextKey::journal_usage))};

  const auto& sub = args.front();

  if (sub == "add") {
    if (trade_service_ == nullptr || journal_fsm_ == nullptr) {
      return {make_message(chat_id, tr(TextKey::journal_unavailable))};
    }
    if (trade_service_->check_consent(update.user_id) != TradeServiceStatus::ok) {
      return {make_message(chat_id, tr(TextKey::journal_add_consent_required))};
    }
    if (alert_fsm_ != nullptr) alert_fsm_->clear(update.user_id);
    (void)journal_fsm_->start(update.user_id);
    return {make_message(chat_id, tr(TextKey::journal_add_ask_platform))};
  }

  if (sub == "list") {
    if (trade_service_ == nullptr) {
      return {make_message(chat_id, tr(TextKey::journal_unavailable))};
    }
    Period period = Period::month;
    if (args.size() >= 2) {
      const auto parsed = parse_period(args[1]);
      if (!parsed) return {make_message(chat_id, tr(TextKey::journal_usage))};
      period = *parsed;
    }
    return {render_journal_list(update, period, 0)};
  }

  if (sub == "stats") {
    if (trade_service_ == nullptr) {
      return {make_message(chat_id, tr(TextKey::journal_unavailable))};
    }
    Period period = Period::month;
    if (args.size() >= 2) {
      const auto parsed = parse_period(args[1]);
      if (!parsed) return {make_message(chat_id, tr(TextKey::journal_usage))};
      period = *parsed;
    }
    return {render_journal_stats(update, period)};
  }

  if (sub == "export") {
    if (trade_service_ == nullptr) {
      return {make_message(chat_id, tr(TextKey::journal_unavailable))};
    }
    return {render_journal_export(update)};
  }

  return {make_message(chat_id, tr(TextKey::journal_usage))};
}

OutgoingMessage UpdateRouter::handle_journal_fsm_input(const IncomingUpdate& update,
                                                       const JournalDraft& draft) {
  const std::int64_t chat_id = update.chat_id;
  const std::string& text = update.text;
  JournalDraft next = draft;

  auto fail = [&](TextKey key) { return make_message(chat_id, tr(key)); };

  auto store_and_ask = [&](JournalStep step, TextKey key) -> OutgoingMessage {
    next.step = step;
    if (!journal_fsm_->put(update.user_id, next)) {
      return make_message(chat_id, tr(TextKey::journal_add_expired));
    }
    return make_message(chat_id, tr(key));
  };

  auto store_and_ask_text = [&](JournalStep step, std::string prompt) -> OutgoingMessage {
    next.step = step;
    if (!journal_fsm_->put(update.user_id, next)) {
      return make_message(chat_id, tr(TextKey::journal_add_expired));
    }
    return make_message(chat_id, std::move(prompt));
  };

  switch (draft.step) {
    case JournalStep::platform: {
      if (!journal_validation::valid_platform(text)) {
        return fail(TextKey::journal_add_invalid_platform);
      }
      next.platform_code = text;
      return store_and_ask(JournalStep::asset, TextKey::journal_add_ask_asset);
    }

    case JournalStep::asset: {
      const std::string code = journal_validation::normalize_upper(text);
      if (!journal_validation::valid_asset(code)) {
        return fail(TextKey::journal_add_invalid_asset);
      }
      next.asset = code;
      return store_and_ask(JournalStep::fiat, TextKey::journal_add_ask_fiat);
    }

    case JournalStep::fiat: {
      const std::string code = journal_validation::normalize_upper(text);
      if (!journal_validation::valid_asset(code)) {
        return fail(TextKey::journal_add_invalid_fiat);
      }
      next.fiat = code;
      return store_and_ask_text(
          JournalStep::buy_price,
          format_text(TextKey::journal_add_ask_buy_price, {next.fiat}));
    }

    case JournalStep::buy_price: {
      const auto money = parse_money(text, draft.fiat);
      if (!money || money->minor() <= 0) return fail(TextKey::journal_add_invalid_price);
      next.buy_price = *money;
      return store_and_ask_text(
          JournalStep::sell_price,
          format_text(TextKey::journal_add_ask_sell_price, {next.fiat}));
    }

    case JournalStep::sell_price: {
      const auto money = parse_money(text, draft.fiat);
      if (!money || money->minor() <= 0) return fail(TextKey::journal_add_invalid_price);
      next.sell_price = *money;
      return store_and_ask_text(
          JournalStep::volume,
          format_text(TextKey::journal_add_ask_volume, {next.asset}));
    }

    case JournalStep::volume: {
      const auto money = parse_money(text, draft.asset);
      if (!money || money->minor() <= 0) return fail(TextKey::journal_add_invalid_volume);
      next.volume = *money;
      return store_and_ask_text(
          JournalStep::fees, format_text(TextKey::journal_add_ask_fees, {next.fiat}));
    }

    case JournalStep::fees: {
      const auto money = parse_money(text, draft.fiat);
      if (!money || money->minor() < 0) return fail(TextKey::journal_add_invalid_fees);
      next.fees = *money;
      next.step = JournalStep::payment_method;
      if (!journal_fsm_->put(update.user_id, next)) {
        return make_message(chat_id, tr(TextKey::journal_add_expired));
      }
      std::string prompt{tr(TextKey::journal_add_ask_payment_method)};
      if (next.payment_method_code) {
        prompt += "\n" +
                  format_text(TextKey::journal_add_payment_prefilled, {*next.payment_method_code});
      }
      OutgoingMessage message = make_message(chat_id, prompt);
      message.keyboard = make_payment_method_keyboard(next);
      return message;
    }

    case JournalStep::payment_method: {
      if (!journal_validation::valid_payment_code(text)) {
        return fail(TextKey::journal_add_invalid_payment_method);
      }
      next.payment_method_code = text;
      next.step = JournalStep::notes;
      if (!journal_fsm_->put(update.user_id, next)) {
        return make_message(chat_id, tr(TextKey::journal_add_expired));
      }
      OutgoingMessage message = make_message(chat_id, tr(TextKey::journal_add_ask_notes));
      message.keyboard = make_notes_keyboard();
      return message;
    }

    case JournalStep::notes: {
      if (text.size() > 500) return fail(TextKey::journal_add_invalid_notes);
      next.notes = text;
      next.step = JournalStep::confirm;
      if (!journal_fsm_->put(update.user_id, next)) {
        return make_message(chat_id, tr(TextKey::journal_add_expired));
      }
      return make_confirm_message(chat_id, next);
    }

    case JournalStep::confirm:
      return make_confirm_message(chat_id, draft);

    case JournalStep::idle:
      return make_message(chat_id, tr(TextKey::journal_usage));
  }

  return make_message(chat_id, tr(TextKey::journal_usage));
}

std::vector<OutgoingMessage> UpdateRouter::handle_journal_callback(
    const IncomingUpdate& update) {
  const std::int64_t chat_id = update.chat_id;
  const domain::ExternalUserId actor = update.user_id;
  const std::string& data = update.callback_data;

  if (const auto callback = parse_journal_add_callback(data)) {
    if (trade_service_ == nullptr || journal_fsm_ == nullptr || offers_ == nullptr) {
      return {make_message(chat_id, tr(TextKey::journal_unavailable))};
    }
    if (trade_service_->check_consent(actor) != TradeServiceStatus::ok) {
      return {make_message(chat_id, tr(TextKey::journal_add_consent_required))};
    }

    const auto buy = offers_->find_by_id(callback->buy_id);
    const auto sell = offers_->find_by_id(callback->sell_id);
    if (!buy || !sell) {
      return {make_message(chat_id, tr(TextKey::journal_add_spread_stale))};
    }
    if (buy->side != domain::OfferSide::buy || sell->side != domain::OfferSide::sell) {
      return {make_message(chat_id, tr(TextKey::journal_add_spread_not_a_pair))};
    }

    // P2POffer в MVP всегда USDT/RUB (asset/fiat в нём не хранятся).
    constexpr std::string_view kAsset = "USDT";
    constexpr std::string_view kFiat = "RUB";

    JournalDraft prefilled;
    prefilled.platform_code =
        buy->platform_code == sell->platform_code
            ? buy->platform_code
            : buy->platform_code + std::string{journal_validation::kRouteArrow} +
                  sell->platform_code;
    prefilled.asset = std::string{kAsset};
    prefilled.fiat = std::string{kFiat};
    prefilled.buy_price = domain::DynamicMoney::from_minor(buy->price.minor(), std::string{kFiat});
    prefilled.sell_price =
        domain::DynamicMoney::from_minor(sell->price.minor(), std::string{kFiat});
    prefilled.volume = domain::DynamicMoney::from_minor(0, std::string{kAsset});
    prefilled.fees = domain::DynamicMoney::from_minor(0, std::string{kFiat});
    if (!buy->payment_method.empty()) prefilled.payment_method_code = buy->payment_method;

    if (alert_fsm_ != nullptr) alert_fsm_->clear(actor);
    (void)journal_fsm_->start_from_spread(actor, callback->buy_id, callback->sell_id, prefilled);
    return {make_message(chat_id, tr(TextKey::journal_add_ask_volume))};
  }

  if (const auto callback = parse_journal_list_callback(data)) {
    return {render_journal_list(update, callback->period, callback->page)};
  }

  if (const auto period = parse_journal_stats_callback(data)) {
    return {render_journal_stats(update, *period)};
  }

  if (parse_journal_export_callback(data)) {
    return {render_journal_export(update)};
  }

  if (const auto action = parse_journal_confirm_callback(data)) {
    if (journal_fsm_ == nullptr || trade_service_ == nullptr) {
      return {make_message(chat_id, tr(TextKey::journal_unavailable))};
    }
    const auto draft = journal_fsm_->get(actor);
    if (!draft || draft->step != JournalStep::confirm) {
      return {make_message(chat_id, tr(TextKey::journal_add_expired))};
    }

    if (*action == JournalConfirmAction::yes) {
      TradeInput input;
      input.platform_code = draft->platform_code;
      input.asset = draft->asset;
      input.fiat = draft->fiat;
      input.buy_price = draft->buy_price;
      input.sell_price = draft->sell_price;
      input.volume = draft->volume;
      input.fees = draft->fees;
      input.payment_method_code = draft->payment_method_code;
      input.notes = draft->notes;

      const auto result = trade_service_->add(actor, input);
      journal_fsm_->clear(actor);

      switch (result.status) {
        case TradeServiceStatus::ok:
          return {make_message(chat_id, format_text(TextKey::journal_add_saved,
                                                    {std::to_string(result.id.value_or(0))}))};
        case TradeServiceStatus::consent_required:
          return {make_message(chat_id, tr(TextKey::journal_add_consent_required))};
        case TradeServiceStatus::invalid:
        case TradeServiceStatus::forbidden:
        case TradeServiceStatus::not_found:
          break;
      }
      return {make_message(chat_id, tr(TextKey::journal_add_failed))};
    }

    journal_fsm_->clear(actor);
    return {make_message(chat_id, tr(TextKey::journal_cancel_done))};
  }

  if (const auto action = parse_journal_step_callback(data)) {
    if (journal_fsm_ == nullptr) {
      return {make_message(chat_id, tr(TextKey::journal_unavailable))};
    }
    const auto draft = journal_fsm_->get(actor);
    if (!draft) return {make_message(chat_id, tr(TextKey::journal_add_expired))};

    JournalDraft next = *draft;
    if (next.step == JournalStep::payment_method) {
      if (*action == JournalStepAction::skip) next.payment_method_code = std::nullopt;
      next.step = JournalStep::notes;
      if (!journal_fsm_->put(actor, next)) {
        return {make_message(chat_id, tr(TextKey::journal_add_expired))};
      }
      OutgoingMessage message = make_message(chat_id, tr(TextKey::journal_add_ask_notes));
      message.keyboard = make_notes_keyboard();
      return {std::move(message)};
    }
    if (next.step == JournalStep::notes) {
      next.notes = std::nullopt;
      next.step = JournalStep::confirm;
      if (!journal_fsm_->put(actor, next)) {
        return {make_message(chat_id, tr(TextKey::journal_add_expired))};
      }
      return {make_confirm_message(chat_id, next)};
    }
    return {make_message(chat_id, tr(TextKey::journal_usage))};
  }

  return {make_message(chat_id, tr(TextKey::journal_usage))};
}

OutgoingMessage UpdateRouter::render_journal_list(const IncomingUpdate& update, Period period,
                                                  std::size_t page) {
  const std::int64_t chat_id = update.chat_id;
  if (trade_service_ == nullptr) {
    return make_message(chat_id, tr(TextKey::journal_unavailable));
  }

  const auto result = trade_service_->list(update.user_id, period, page);
  if (result.status == TradeServiceStatus::forbidden) {
    OutgoingMessage message = make_message(chat_id, tr(TextKey::journal_list_empty));
    message.keyboard = make_period_keyboard(period, false);
    return message;
  }
  if (result.status != TradeServiceStatus::ok) {
    return make_message(chat_id, tr(TextKey::journal_unavailable));
  }
  if (result.total == 0) {
    OutgoingMessage message = make_message(chat_id, tr(TextKey::journal_list_empty));
    message.keyboard = make_period_keyboard(period, false);
    return message;
  }

  std::ostringstream text;
  text << format_text(TextKey::journal_list_header, {period_label(period)});
  for (const auto& trade : result.items) {
    text << '\n'
         << format_text(TextKey::journal_list_item,
                        {std::to_string(trade.id), format_time_utc_short(trade.created_at),
                         trade.platform_code, trade.asset, trade.fiat,
                         trade.net_profit.to_string(2), trade.net_profit_pct.to_string(1)});
  }

  const std::size_t pages =
      std::max<std::size_t>(1, (result.total + TradeListResult::kPageSize - 1) /
                                   TradeListResult::kPageSize);
  text << "\n\n"
       << format_text(TextKey::journal_list_page_info,
                      {std::to_string(page + 1), std::to_string(pages),
                       std::to_string(result.total)});

  OutgoingMessage message = make_message(chat_id, text.str());
  message.keyboard = make_journal_list_keyboard(period, page, result.total);
  return message;
}

OutgoingMessage UpdateRouter::render_journal_stats(const IncomingUpdate& update, Period period) {
  const std::int64_t chat_id = update.chat_id;
  if (trade_service_ == nullptr) {
    return make_message(chat_id, tr(TextKey::journal_unavailable));
  }

  const auto result = trade_service_->stats(update.user_id, period);
  if (result.status == TradeServiceStatus::forbidden) {
    OutgoingMessage message = make_message(chat_id, tr(TextKey::journal_stats_empty));
    message.keyboard = make_period_keyboard(period, true);
    return message;
  }
  if (result.status != TradeServiceStatus::ok) {
    return make_message(chat_id, tr(TextKey::journal_unavailable));
  }
  if (result.per_currency.empty()) {
    OutgoingMessage message = make_message(chat_id, tr(TextKey::journal_stats_empty));
    message.keyboard = make_period_keyboard(period, true);
    return message;
  }

  std::ostringstream text;
  text << format_text(TextKey::journal_stats_header, {period_label(period)});

  for (const auto& stat : result.per_currency) {
    text << "\n\n"
         << format_text(TextKey::journal_stats_line,
                        {stat.total_net_profit.to_string(2), stat.fiat,
                         std::to_string(stat.count), stat.avg_net_profit_pct.to_string(2)});

    if (!stat.top_worst.empty()) {
      text << '\n' << tr(TextKey::journal_stats_top_worst);
      for (const auto& trade : stat.top_worst) {
        text << "\n  "
             << format_text(TextKey::journal_stats_top_item,
                            {std::to_string(trade.id), trade.net_profit.to_string(2),
                             trade.fiat});
      }
    }
    if (!stat.top_best.empty()) {
      text << '\n' << tr(TextKey::journal_stats_top_best);
      for (const auto& trade : stat.top_best) {
        text << "\n  "
             << format_text(TextKey::journal_stats_top_item,
                            {std::to_string(trade.id), trade.net_profit.to_string(2),
                             trade.fiat});
      }
    }
    if (!stat.by_platform.empty()) {
      text << '\n' << tr(TextKey::journal_stats_by_platform);
      for (const auto& item : stat.by_platform) {
        text << "\n  "
             << format_text(TextKey::journal_stats_platform_item,
                            {item.platform_code, std::to_string(item.count),
                             item.sum_net_profit.to_string(2), stat.fiat});
      }
    }
    if (!stat.by_method.empty()) {
      text << '\n' << tr(TextKey::journal_stats_by_method);
      for (const auto& item : stat.by_method) {
        text << "\n  "
             << format_text(TextKey::journal_stats_method_item,
                            {item.payment_method_code, std::to_string(item.count),
                             item.sum_net_profit.to_string(2), stat.fiat});
      }
    }
  }

  OutgoingMessage message = make_message(chat_id, text.str());
  message.keyboard = make_period_keyboard(period, true);
  return message;
}

OutgoingMessage UpdateRouter::render_journal_export(const IncomingUpdate& update) {
  const std::int64_t chat_id = update.chat_id;
  if (trade_service_ == nullptr) {
    return make_message(chat_id, tr(TextKey::journal_unavailable));
  }

  const auto result = trade_service_->export_csv(update.user_id);
  if (result.status == TradeServiceStatus::forbidden) {
    return make_message(chat_id, tr(TextKey::journal_export_empty));
  }
  if (result.status != TradeServiceStatus::ok) {
    return make_message(chat_id, tr(TextKey::journal_unavailable));
  }
  if (result.rows == 0) {
    return make_message(chat_id, tr(TextKey::journal_export_empty));
  }

  Attachment attachment;
  attachment.filename = "journal-" + format_date_utc(std::chrono::system_clock::now()) + ".csv";
  attachment.mime = "text/csv";
  attachment.data = result.csv;

  OutgoingMessage message =
      make_message(chat_id, format_text(TextKey::journal_export_caption,
                                        {std::to_string(result.rows)}));
  if (result.warning) message.text += "\n" + std::string{tr(TextKey::journal_export_warning)};
  message.attachment = std::move(attachment);
  return message;
}

std::vector<OutgoingMessage> UpdateRouter::handle_alerts(const IncomingUpdate& update) {
  const std::int64_t chat_id = update.chat_id;
  const auto& args = update.args;

  if (args.empty()) return {make_message(chat_id, tr(TextKey::alert_usage))};

  const auto& sub = args.front();

  if (sub == "set") {
    if (alert_service_ == nullptr || alert_fsm_ == nullptr) {
      return {make_message(chat_id, tr(TextKey::journal_unavailable))};
    }
    if (alert_service_->check_consent(update.user_id) != AlertServiceStatus::ok) {
      return {make_message(chat_id, tr(TextKey::alert_set_consent_required))};
    }
    if (journal_fsm_ != nullptr) journal_fsm_->clear(update.user_id);
    (void)alert_fsm_->start(update.user_id);
    return {make_alert_ask_message(chat_id, TextKey::alert_set_ask_min_net_profit)};
  }

  if (sub == "list") {
    if (alert_service_ == nullptr) {
      return {make_message(chat_id, tr(TextKey::journal_unavailable))};
    }
    const auto result = alert_service_->list(update.user_id);
    if (result.status != AlertServiceStatus::ok) {
      return {make_message(chat_id, tr(TextKey::journal_unavailable))};
    }
    if (result.items.empty()) {
      return {make_message(chat_id, tr(TextKey::alert_list_empty))};
    }

    std::string out{tr(TextKey::alert_list_header)};
    out += '\n';
    for (const auto& alert : result.items) {
      const std::string min_profit =
          alert.min_net_profit
              ? alert.min_net_profit->to_string(2) + " " + alert.min_net_profit->currency()
              : std::string{"—"};
      const std::string max_risk =
          alert.max_risk ? std::to_string(*alert.max_risk) : std::string{"—"};
      const std::string quiet_hours =
          alert.quiet_hours ? alert.quiet_hours->first + "-" + alert.quiet_hours->second
                            : std::string{"—"};
      out += format_text(TextKey::alert_list_item,
                         {std::to_string(alert.id),
                          std::string{alert.enabled ? "вкл" : "выкл"}, min_profit, max_risk,
                          alert.assets.empty() ? std::string{"—"} : join_csv(alert.assets),
                          alert.fiats.empty() ? std::string{"—"} : join_csv(alert.fiats),
                          alert.payment_methods.empty() ? std::string{"—"}
                                                        : join_csv(alert.payment_methods),
                          quiet_hours});
      out += '\n';
    }
    return {make_message(chat_id, out)};
  }

  if (sub == "off") {
    if (alert_service_ == nullptr) {
      return {make_message(chat_id, tr(TextKey::journal_unavailable))};
    }
    std::optional<std::int64_t> id;
    if (args.size() >= 2) {
      const auto parsed = parse_i64(args[1]);
      if (!parsed) return {make_message(chat_id, tr(TextKey::alert_usage))};
      id = *parsed;
    }
    const auto result = alert_service_->off(update.user_id, id);
    if (result.status == AlertServiceStatus::not_found) {
      return {make_message(chat_id, tr(TextKey::alert_off_not_found))};
    }
    if (result.status != AlertServiceStatus::ok) {
      return {make_message(chat_id, tr(TextKey::journal_unavailable))};
    }
    if (id) {
      return {make_message(chat_id,
                           format_text(TextKey::alert_off_one_done, {std::to_string(*id)}))};
    }
    return {make_message(chat_id, format_text(TextKey::alert_off_all_done,
                                              {std::to_string(result.affected)}))};
  }

  if (sub == "remove") {
    if (alert_service_ == nullptr) {
      return {make_message(chat_id, tr(TextKey::journal_unavailable))};
    }
    if (args.size() < 2) return {make_message(chat_id, tr(TextKey::alert_usage))};
    const auto parsed = parse_i64(args[1]);
    if (!parsed) return {make_message(chat_id, tr(TextKey::alert_usage))};

    const auto result = alert_service_->remove(update.user_id, *parsed);
    if (result.status == AlertServiceStatus::not_found) {
      return {make_message(chat_id, tr(TextKey::alert_remove_not_found))};
    }
    if (result.status != AlertServiceStatus::ok) {
      return {make_message(chat_id, tr(TextKey::journal_unavailable))};
    }
    return {make_message(chat_id,
                         format_text(TextKey::alert_remove_done, {std::to_string(*parsed)}))};
  }

  return {make_message(chat_id, tr(TextKey::alert_usage))};
}

OutgoingMessage UpdateRouter::handle_alert_fsm_input(const IncomingUpdate& update,
                                                     const AlertDraft& draft) {
  const std::int64_t chat_id = update.chat_id;
  const std::string& text = update.text;
  AlertDraft next = draft;

  auto fail = [&](TextKey key) {
    OutgoingMessage message = make_message(chat_id, tr(key));
    message.keyboard = make_alert_skip_keyboard();
    return message;
  };

  auto store_and_ask = [&](AlertStep step, TextKey key) -> OutgoingMessage {
    next.step = step;
    if (!alert_fsm_->put(update.user_id, next)) {
      return make_message(chat_id, tr(TextKey::alert_set_expired));
    }
    return make_alert_ask_message(chat_id, key);
  };

  switch (draft.step) {
    case AlertStep::min_net_profit: {
      const auto money = parse_money(text, "RUB");
      if (!money || money->minor() < 0) return fail(TextKey::alert_set_invalid_min_net_profit);
      next.min_net_profit = *money;
      return store_and_ask(AlertStep::max_risk, TextKey::alert_set_ask_max_risk);
    }

    case AlertStep::max_risk: {
      const auto risk = parse_i64(text);
      if (!risk || *risk < 0 || *risk > 100) return fail(TextKey::alert_set_invalid_max_risk);
      next.max_risk = static_cast<int>(*risk);
      return store_and_ask(AlertStep::assets, TextKey::alert_set_ask_assets);
    }

    case AlertStep::assets: {
      auto parts = alert_split_csv(text);
      if (parts.empty()) return fail(TextKey::alert_set_invalid_assets);
      for (auto& code : parts) {
        code = alert_normalize_upper(code);
        if (!alert_valid_asset(code)) return fail(TextKey::alert_set_invalid_assets);
      }
      next.assets = std::move(parts);
      return store_and_ask(AlertStep::fiats, TextKey::alert_set_ask_fiats);
    }

    case AlertStep::fiats: {
      auto parts = alert_split_csv(text);
      if (parts.empty()) return fail(TextKey::alert_set_invalid_fiats);
      for (auto& code : parts) {
        code = alert_normalize_upper(code);
        if (!alert_valid_asset(code)) return fail(TextKey::alert_set_invalid_fiats);
      }
      next.fiats = std::move(parts);
      return store_and_ask(AlertStep::payment_methods,
                           TextKey::alert_set_ask_payment_methods);
    }

    case AlertStep::payment_methods: {
      auto parts = alert_split_csv(text);
      if (parts.empty()) return fail(TextKey::alert_set_invalid_payment_methods);
      for (const auto& code : parts) {
        if (!alert_valid_payment_code(code)) {
          return fail(TextKey::alert_set_invalid_payment_methods);
        }
      }
      next.payment_methods = std::move(parts);
      return store_and_ask(AlertStep::quiet_hours, TextKey::alert_set_ask_quiet_hours);
    }

    case AlertStep::quiet_hours: {
      const auto parsed = alert_parse_quiet_hours(text);
      if (!parsed) return fail(TextKey::alert_set_invalid_quiet_hours);
      // start == end — «нет тихих часов» (AlertService такой диапазон не хранит).
      if (parsed->first == parsed->second) {
        next.quiet_hours = std::nullopt;
      } else {
        next.quiet_hours = *parsed;
      }
      next.step = AlertStep::confirm;
      if (!alert_fsm_->put(update.user_id, next)) {
        return make_message(chat_id, tr(TextKey::alert_set_expired));
      }
      return make_alert_confirm_message(chat_id, next);
    }

    case AlertStep::confirm:
      return make_alert_confirm_message(chat_id, draft);

    case AlertStep::idle:
      return make_message(chat_id, tr(TextKey::alert_usage));
  }

  return make_message(chat_id, tr(TextKey::alert_usage));
}

std::vector<OutgoingMessage> UpdateRouter::handle_alert_callback(const IncomingUpdate& update) {
  const std::int64_t chat_id = update.chat_id;
  const domain::ExternalUserId actor = update.user_id;
  const std::string& data = update.callback_data;

  if (const auto action = parse_alert_confirm_callback(data)) {
    if (alert_fsm_ == nullptr || alert_service_ == nullptr) {
      return {make_message(chat_id, tr(TextKey::journal_unavailable))};
    }
    const auto draft = alert_fsm_->get(actor);
    if (!draft || draft->step != AlertStep::confirm) {
      return {make_message(chat_id, tr(TextKey::alert_set_expired))};
    }

    if (*action == AlertConfirmAction::yes) {
      AlertInput input;
      input.min_net_profit = draft->min_net_profit;
      input.max_risk = draft->max_risk;
      input.assets = draft->assets;
      input.fiats = draft->fiats;
      input.payment_methods = draft->payment_methods;
      input.quiet_hours = draft->quiet_hours;
      input.enabled = true;

      const auto result = alert_service_->add(actor, input);
      alert_fsm_->clear(actor);
      switch (result.status) {
        case AlertServiceStatus::ok:
          return {make_message(chat_id, format_text(TextKey::alert_set_saved,
                                                    {std::to_string(result.id.value_or(0))}))};
        case AlertServiceStatus::consent_required:
          return {make_message(chat_id, tr(TextKey::alert_set_consent_required))};
        case AlertServiceStatus::invalid:
        case AlertServiceStatus::forbidden:
        case AlertServiceStatus::not_found:
          return {make_message(chat_id, tr(TextKey::alert_set_failed))};
      }
    }

    alert_fsm_->clear(actor);
    return {make_message(chat_id, tr(TextKey::alert_cancel_done))};
  }

  if (parse_alert_step_callback(data)) {
    if (alert_fsm_ == nullptr) {
      return {make_message(chat_id, tr(TextKey::journal_unavailable))};
    }
    const auto draft = alert_fsm_->get(actor);
    if (!draft) return {make_message(chat_id, tr(TextKey::alert_set_expired))};

    AlertDraft next = *draft;
    auto expired = [&]() -> std::vector<OutgoingMessage> {
      return {make_message(chat_id, tr(TextKey::alert_set_expired))};
    };
    auto advance = [&](AlertStep step, TextKey ask) -> std::vector<OutgoingMessage> {
      next.step = step;
      if (!alert_fsm_->put(actor, next)) return expired();
      return {make_alert_ask_message(chat_id, ask)};
    };

    switch (next.step) {
      case AlertStep::min_net_profit:
        next.min_net_profit = std::nullopt;
        return advance(AlertStep::max_risk, TextKey::alert_set_ask_max_risk);
      case AlertStep::max_risk:
        next.max_risk = std::nullopt;
        return advance(AlertStep::assets, TextKey::alert_set_ask_assets);
      case AlertStep::assets:
        next.assets.clear();
        return advance(AlertStep::fiats, TextKey::alert_set_ask_fiats);
      case AlertStep::fiats:
        next.fiats.clear();
        return advance(AlertStep::payment_methods,
                       TextKey::alert_set_ask_payment_methods);
      case AlertStep::payment_methods:
        next.payment_methods.clear();
        return advance(AlertStep::quiet_hours, TextKey::alert_set_ask_quiet_hours);
      case AlertStep::quiet_hours:
        next.quiet_hours = std::nullopt;
        next.step = AlertStep::confirm;
        if (!alert_fsm_->put(actor, next)) return expired();
        return {make_alert_confirm_message(chat_id, next)};
      case AlertStep::confirm:
        return {make_alert_confirm_message(chat_id, next)};
      case AlertStep::idle:
        return {make_message(chat_id, tr(TextKey::alert_usage))};
    }
  }

  return {make_message(chat_id, tr(TextKey::alert_usage))};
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

  // Журнал сделок: journal:list/stats/export/add/confirm/skip/keep.
  if (update.callback_data.rfind("journal:", 0) == 0) {
    return handle_journal_callback(update);
  }

  // Алерты: alert:confirm:yes|no|cancel, alert:skip.
  if (update.callback_data.rfind("alert:", 0) == 0) {
    return handle_alert_callback(update);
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
