#include "p2p/app/trade_service.hpp"

#include <algorithm>
#include <chrono>
#include <cctype>
#include <cstdio>
#include <map>
#include <sstream>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

#include "p2p/domain/trade.hpp"

namespace p2p::app {
namespace {

using domain::ConsentDocument;
using domain::DynamicMoney;
using domain::ExternalUserId;
using domain::NumericError;
using domain::Percent;
using domain::Rounding;
using domain::Trade;
using domain::Wide;

constexpr std::string_view kRouteArrow = "\xE2\x86\x92";  // →

bool is_lower_code_char(char symbol) {
  return (symbol >= 'a' && symbol <= 'z') || (symbol >= '0' && symbol <= '9') || symbol == '_';
}

bool is_upper_alnum(char symbol) {
  return (symbol >= 'A' && symbol <= 'Z') || (symbol >= '0' && symbol <= '9');
}

bool valid_platform_code(std::string_view code) {
  if (code.empty() || code.size() > 32) return false;
  for (const char symbol : code) {
    if (!is_lower_code_char(symbol)) return false;
  }
  return true;
}

// Простой код площадки ИЛИ маршрут "buy→sell" (две площадки, до 65 байт).
bool valid_platform(std::string_view code) {
  const auto arrow = code.find(kRouteArrow);
  if (arrow == std::string_view::npos) return valid_platform_code(code);
  if (code.find(kRouteArrow, arrow + kRouteArrow.size()) != std::string_view::npos) return false;
  return valid_platform_code(code.substr(0, arrow)) &&
         valid_platform_code(code.substr(arrow + kRouteArrow.size()));
}

std::string normalize_upper(std::string text) {
  for (char& symbol : text) {
    symbol = static_cast<char>(std::toupper(static_cast<unsigned char>(symbol)));
  }
  return text;
}

bool valid_asset(std::string_view code) {
  if (code.size() < 2 || code.size() > 16) return false;
  for (const char symbol : code) {
    if (!is_upper_alnum(symbol)) return false;
  }
  return true;
}

bool valid_payment_code(std::string_view code) {
  if (code.empty() || code.size() > 16) return false;
  for (const char symbol : code) {
    if (!is_lower_code_char(symbol)) return false;
  }
  return true;
}

std::string csv_escape(std::string_view value) {
  bool needs_quotes = false;
  for (const char symbol : value) {
    if (symbol == ',' || symbol == '"' || symbol == '\n' || symbol == '\r') {
      needs_quotes = true;
      break;
    }
  }
  if (!needs_quotes) return std::string{value};

  std::string output;
  output.reserve(value.size() + 2);
  output.push_back('"');
  for (const char symbol : value) {
    if (symbol == '"') output.push_back('"');
    output.push_back(symbol);
  }
  output.push_back('"');
  return output;
}

std::string_view optional_text(const std::optional<std::string>& value) {
  return value ? std::string_view{*value} : std::string_view{};
}

std::string format_time_utc(std::chrono::system_clock::time_point tp) {
  const auto seconds = std::chrono::floor<std::chrono::seconds>(tp);
  const auto day = std::chrono::floor<std::chrono::days>(seconds);
  const std::chrono::year_month_day ymd{day};
  const std::chrono::hh_mm_ss hms{seconds - day};

  char buffer[32];
  std::snprintf(buffer, sizeof(buffer), "%04d-%02u-%02uT%02d:%02d:%02dZ",
                static_cast<int>(ymd.year()), static_cast<unsigned>(ymd.month()),
                static_cast<unsigned>(ymd.day()), static_cast<int>(hms.hours().count()),
                static_cast<int>(hms.minutes().count()),
                static_cast<int>(hms.seconds().count()));
  return buffer;
}

constexpr std::string_view kCsvHeader =
    "id,created_at,platform_code,asset,fiat,buy_price,sell_price,volume,fees,"
    "net_profit,net_profit_pct,payment_method_code,notes\r\n";

}  // namespace

TradeService::TradeService(domain::ITradeRepository& repo, domain::IUserRepository& users,
                           domain::IConsentRepository& consents, IHasher& /*hasher*/,
                           std::string disclaimer_sha256)
    : repo_(repo),
      users_(users),
      consents_(consents),
      disclaimer_sha256_(std::move(disclaimer_sha256)) {}

TradeAddResult TradeService::add(const ExternalUserId& actor, const TradeInput& input) {
  const auto user = users_.find_by_external_id(actor);
  if (!user) return {TradeServiceStatus::consent_required, std::nullopt};
  if (!consents_.has_consent(actor, ConsentDocument::risk_disclaimer, disclaimer_sha256_)) {
    return {TradeServiceStatus::consent_required, std::nullopt};
  }

  if (!valid_platform(input.platform_code)) {
    return {TradeServiceStatus::invalid, std::nullopt};
  }
  const std::string asset = normalize_upper(input.asset);
  const std::string fiat = normalize_upper(input.fiat);
  if (!valid_asset(asset) || !valid_asset(fiat)) {
    return {TradeServiceStatus::invalid, std::nullopt};
  }
  if (input.buy_price.currency() != fiat || input.sell_price.currency() != fiat ||
      input.fees.currency() != fiat) {
    return {TradeServiceStatus::invalid, std::nullopt};
  }
  if (input.volume.currency() != asset) return {TradeServiceStatus::invalid, std::nullopt};
  if (input.buy_price.minor() <= 0 || input.sell_price.minor() <= 0 ||
      input.volume.minor() <= 0 || input.fees.minor() < 0) {
    return {TradeServiceStatus::invalid, std::nullopt};
  }
  if (input.payment_method_code && !valid_payment_code(*input.payment_method_code)) {
    return {TradeServiceStatus::invalid, std::nullopt};
  }
  if (input.notes && input.notes->size() > 500) {
    return {TradeServiceStatus::invalid, std::nullopt};
  }

  domain::TradeResult result;
  try {
    result = domain::calculate_trade_result(input.buy_price, input.sell_price, input.volume,
                                            input.fees);
  } catch (const NumericError&) {
    return {TradeServiceStatus::invalid, std::nullopt};
  }

  Trade trade;
  trade.user_id = user->id;
  trade.platform_code = input.platform_code;
  trade.asset = asset;
  trade.fiat = fiat;
  trade.buy_price = input.buy_price;
  trade.sell_price = input.sell_price;
  trade.volume = input.volume;
  trade.fees = input.fees;
  trade.net_profit = result.net_profit;
  trade.net_profit_pct = result.net_profit_pct;
  trade.payment_method_code = input.payment_method_code;
  trade.notes = input.notes;
  trade.created_at = std::chrono::system_clock::now();

  const auto id = repo_.add(trade);
  return {TradeServiceStatus::ok, id};
}

TradeListResult TradeService::list(const ExternalUserId& actor, Period period, std::size_t page) {
  const auto user = users_.find_by_external_id(actor);
  if (!user) return {TradeServiceStatus::forbidden, {}, 0, page};

  const auto since_tp = since(period, std::chrono::system_clock::now());
  const auto all = repo_.list_by_user_since(user->id, since_tp);

  TradeListResult out;
  out.status = TradeServiceStatus::ok;
  out.page = page;
  out.total = all.size();

  const auto start =
      page > all.size() / TradeListResult::kPageSize ? all.size() : page * TradeListResult::kPageSize;
  if (start < all.size()) {
    const auto end = std::min(start + TradeListResult::kPageSize, all.size());
    out.items.assign(all.begin() + static_cast<std::ptrdiff_t>(start),
                     all.begin() + static_cast<std::ptrdiff_t>(end));
  }
  return out;
}

TradeStatsResult TradeService::stats(const ExternalUserId& actor, Period period) {
  TradeStatsResult out;
  out.period = period;

  const auto user = users_.find_by_external_id(actor);
  if (!user) {
    out.status = TradeServiceStatus::forbidden;
    return out;
  }

  const auto since_tp = since(period, std::chrono::system_clock::now());
  const auto all = repo_.list_by_user_since(user->id, since_tp);

  std::map<std::string, TradeStatsResult::PerCurrency> by_fiat;
  for (const auto& trade : all) {
    auto& stat = by_fiat[trade.fiat];
    if (stat.count == 0) {
      stat.fiat = trade.fiat;
      stat.total_net_profit = DynamicMoney::from_minor(0, trade.fiat);
    }
    stat.total_net_profit += trade.net_profit;
    stat.count += 1;
  }

  for (auto& [fiat, stat] : by_fiat) {
    std::vector<Trade> in_fiat;
    Wide sum_micro = 0;
    for (const auto& trade : all) {
      if (trade.fiat != fiat) continue;
      in_fiat.push_back(trade);
      sum_micro += static_cast<Wide>(trade.net_profit_pct.micro());
    }

    const Wide avg_micro =
        domain::detail::div_round(sum_micro, static_cast<Wide>(stat.count), Rounding::half_even);
    stat.avg_net_profit_pct = Percent::from_micro(static_cast<std::int64_t>(avg_micro));

    std::sort(in_fiat.begin(), in_fiat.end(), [](const Trade& lhs, const Trade& rhs) {
      if (lhs.net_profit.minor() != rhs.net_profit.minor()) {
        return lhs.net_profit.minor() < rhs.net_profit.minor();
      }
      return lhs.id < rhs.id;
    });
    const std::size_t top_count = std::min<std::size_t>(3, in_fiat.size());
    stat.top_worst.assign(in_fiat.begin(),
                          in_fiat.begin() + static_cast<std::ptrdiff_t>(top_count));

    std::sort(in_fiat.begin(), in_fiat.end(), [](const Trade& lhs, const Trade& rhs) {
      if (lhs.net_profit.minor() != rhs.net_profit.minor()) {
        return lhs.net_profit.minor() > rhs.net_profit.minor();
      }
      return lhs.id > rhs.id;
    });
    stat.top_best.assign(in_fiat.begin(),
                         in_fiat.begin() + static_cast<std::ptrdiff_t>(top_count));

    std::map<std::string, TradeStatsResult::PerCurrency::PlatformStat> platforms;
    for (const auto& trade : in_fiat) {
      auto& platform = platforms[trade.platform_code];
      if (platform.count == 0) {
        platform.platform_code = trade.platform_code;
        platform.sum_net_profit = DynamicMoney::from_minor(0, fiat);
      }
      platform.count += 1;
      platform.sum_net_profit += trade.net_profit;
    }
    for (const auto& entry : platforms) stat.by_platform.push_back(entry.second);
    std::sort(stat.by_platform.begin(), stat.by_platform.end(),
              [](const auto& lhs, const auto& rhs) {
                if (lhs.sum_net_profit.minor() != rhs.sum_net_profit.minor()) {
                  return lhs.sum_net_profit.minor() > rhs.sum_net_profit.minor();
                }
                return lhs.platform_code < rhs.platform_code;
              });

    std::map<std::string, TradeStatsResult::PerCurrency::MethodStat> methods;
    for (const auto& trade : in_fiat) {
      if (!trade.payment_method_code) continue;
      auto& method = methods[*trade.payment_method_code];
      if (method.count == 0) {
        method.payment_method_code = *trade.payment_method_code;
        method.sum_net_profit = DynamicMoney::from_minor(0, fiat);
      }
      method.count += 1;
      method.sum_net_profit += trade.net_profit;
    }
    for (const auto& entry : methods) stat.by_method.push_back(entry.second);
    std::sort(stat.by_method.begin(), stat.by_method.end(), [](const auto& lhs, const auto& rhs) {
      if (lhs.sum_net_profit.minor() != rhs.sum_net_profit.minor()) {
        return lhs.sum_net_profit.minor() > rhs.sum_net_profit.minor();
      }
      return lhs.payment_method_code < rhs.payment_method_code;
    });
  }

  for (auto& entry : by_fiat) out.per_currency.push_back(std::move(entry.second));
  return out;
}

TradeExportResult TradeService::export_csv(const ExternalUserId& actor) {
  TradeExportResult out;
  const auto user = users_.find_by_external_id(actor);
  if (!user) {
    out.status = TradeServiceStatus::forbidden;
    return out;
  }

  const auto total = repo_.count_by_user(user->id);
  const auto rows = repo_.list_by_user(user->id, total, 0);

  std::ostringstream csv;
  csv << "\xEF\xBB\xBF";  // BOM для Excel
  csv << kCsvHeader;
  for (const auto& trade : rows) {
    csv << trade.id << ',' << format_time_utc(trade.created_at) << ','
        << csv_escape(trade.platform_code) << ',' << csv_escape(trade.asset) << ','
        << csv_escape(trade.fiat) << ',' << trade.buy_price.to_string(8) << ','
        << trade.sell_price.to_string(8) << ',' << trade.volume.to_string(8) << ','
        << trade.fees.to_string(8) << ',' << trade.net_profit.to_string(8) << ','
        << trade.net_profit_pct.to_string(6) << ','
        << csv_escape(optional_text(trade.payment_method_code)) << ','
        << csv_escape(optional_text(trade.notes)) << "\r\n";
  }

  out.csv = csv.str();
  out.rows = rows.size();
  if (out.rows > 10000) out.warning = std::string{"журнал большой (>10000 записей)"};
  return out;
}

}  // namespace p2p::app
