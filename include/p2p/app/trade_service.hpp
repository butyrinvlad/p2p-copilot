#pragma once

#include <cstddef>
#include <cstdint>
#include <optional>
#include <string>
#include <vector>

#include "p2p/app/journal_period.hpp"
#include "p2p/app/ports.hpp"
#include "p2p/domain/dynamic_money.hpp"
#include "p2p/domain/ids.hpp"
#include "p2p/domain/percent.hpp"
#include "p2p/domain/ports.hpp"
#include "p2p/domain/ports/trade_repository.hpp"
#include "p2p/domain/trade.hpp"

namespace p2p::app {

enum class TradeServiceStatus { ok, consent_required, forbidden, invalid, not_found };

struct TradeInput {
  std::string platform_code;
  std::string asset;
  std::string fiat;
  domain::DynamicMoney buy_price;
  domain::DynamicMoney sell_price;
  domain::DynamicMoney volume;
  domain::DynamicMoney fees;
  std::optional<std::string> payment_method_code;
  std::optional<std::string> notes;
};

struct TradeAddResult {
  TradeServiceStatus status = TradeServiceStatus::invalid;
  std::optional<std::int64_t> id;
};

struct TradeListResult {
  TradeServiceStatus status = TradeServiceStatus::ok;
  std::vector<domain::Trade> items;
  std::size_t total = 0;
  std::size_t page = 0;
  static constexpr std::size_t kPageSize = 10;
};

struct TradeStatsResult {
  TradeServiceStatus status = TradeServiceStatus::ok;
  Period period = Period::month;

  struct PerCurrency {
    std::string fiat;
    domain::DynamicMoney total_net_profit;
    std::size_t count = 0;
    domain::Percent avg_net_profit_pct{};
    std::vector<domain::Trade> top_worst;
    std::vector<domain::Trade> top_best;

    struct PlatformStat {
      std::string platform_code;
      std::size_t count = 0;
      domain::DynamicMoney sum_net_profit;
    };
    std::vector<PlatformStat> by_platform;

    struct MethodStat {
      std::string payment_method_code;
      std::size_t count = 0;
      domain::DynamicMoney sum_net_profit;
    };
    std::vector<MethodStat> by_method;
  };
  std::vector<PerCurrency> per_currency;
};

struct TradeExportResult {
  TradeServiceStatus status = TradeServiceStatus::ok;
  std::string csv;
  std::size_t rows = 0;
  std::optional<std::string> warning;
};

// Журнал сделок (этап 4(b)): add — write с consent-гейтом (ADR-011),
// list/stats/export — read без гейта; расчёт результата — calculate_trade_result.
class TradeService {
 public:
  TradeService(domain::ITradeRepository& repo,
               domain::IUserRepository& users,
               domain::IConsentRepository& consents,
               IHasher& hasher,
               std::string disclaimer_sha256);

  TradeService(const TradeService&) = delete;
  TradeService& operator=(const TradeService&) = delete;

  // Проверка согласия до старта FSM / добавления: ok, если пользователь есть и согласие
  // с текущим дисклеймером зафиксировано; иначе consent_required.
  [[nodiscard]] TradeServiceStatus check_consent(const domain::ExternalUserId& actor);

  [[nodiscard]] TradeAddResult add(const domain::ExternalUserId& actor, const TradeInput& input);
  [[nodiscard]] TradeListResult list(const domain::ExternalUserId& actor, Period period,
                                     std::size_t page);
  [[nodiscard]] TradeStatsResult stats(const domain::ExternalUserId& actor, Period period);
  [[nodiscard]] TradeExportResult export_csv(const domain::ExternalUserId& actor);

 private:
  domain::ITradeRepository& repo_;
  domain::IUserRepository& users_;
  domain::IConsentRepository& consents_;
  std::string disclaimer_sha256_;
};

}  // namespace p2p::app
