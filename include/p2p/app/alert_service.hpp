#pragma once

#include <cstddef>
#include <cstdint>
#include <optional>
#include <string>
#include <utility>
#include <vector>

#include "p2p/app/ports.hpp"
#include "p2p/domain/alert.hpp"
#include "p2p/domain/ids.hpp"
#include "p2p/domain/ports.hpp"
#include "p2p/domain/ports/alert_repository.hpp"

namespace p2p::app {

enum class AlertServiceStatus { ok, consent_required, forbidden, invalid, not_found };

struct AlertInput {
  std::optional<domain::DynamicMoney> min_net_profit;
  std::optional<int> max_risk;  // 0..100
  std::vector<std::string> assets;
  std::vector<std::string> fiats;
  std::vector<std::string> payment_methods;
  std::optional<std::pair<std::string, std::string>> quiet_hours;  // "22:00", "08:00" (UTC)
  bool enabled = true;
};

struct AlertAddResult {
  AlertServiceStatus status = AlertServiceStatus::invalid;
  std::optional<std::int64_t> id;
};

struct AlertListResult {
  AlertServiceStatus status = AlertServiceStatus::ok;
  std::vector<domain::Alert> items;
};

struct AlertActionResult {
  AlertServiceStatus status = AlertServiceStatus::ok;
  std::size_t affected = 0;
};

// Правила алертов (ADR-016): add/off/remove — write с consent-гейтом,
// list — read без гейта.
class AlertService {
 public:
  AlertService(domain::IAlertRepository& repo,
               domain::IUserRepository& users,
               domain::IConsentRepository& consents,
               IHasher& hasher,
               std::string disclaimer_sha256);

  AlertService(const AlertService&) = delete;
  AlertService& operator=(const AlertService&) = delete;

  [[nodiscard]] AlertServiceStatus check_consent(const domain::ExternalUserId& actor);
  [[nodiscard]] AlertAddResult add(const domain::ExternalUserId& actor, const AlertInput& input);
  [[nodiscard]] AlertListResult list(const domain::ExternalUserId& actor);

  // alert_id == nullopt — выключить все правила пользователя (ok, affected=0, если правил нет).
  [[nodiscard]] AlertActionResult off(const domain::ExternalUserId& actor,
                                      std::optional<std::int64_t> alert_id);
  [[nodiscard]] AlertActionResult remove(const domain::ExternalUserId& actor,
                                         std::int64_t alert_id);

 private:
  domain::IAlertRepository& repo_;
  domain::IUserRepository& users_;
  domain::IConsentRepository& consents_;
  std::string disclaimer_sha256_;
};

}  // namespace p2p::app
