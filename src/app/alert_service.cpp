#include "p2p/app/alert_service.hpp"

#include <cctype>
#include <optional>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

#include "p2p/app/journal_validation.hpp"

namespace p2p::app {
namespace {

using domain::Alert;
using domain::ConsentDocument;
using domain::DynamicMoney;
using domain::ExternalUserId;

bool valid_time_hm(std::string_view text) {
  if (text.size() != 5 || text[2] != ':') return false;
  for (const std::size_t index : {std::size_t{0}, std::size_t{1}, std::size_t{3}, std::size_t{4}}) {
    if (text[index] < '0' || text[index] > '9') return false;
  }
  const int hour = (text[0] - '0') * 10 + (text[1] - '0');
  const int minute = (text[3] - '0') * 10 + (text[4] - '0');
  return hour >= 0 && hour <= 23 && minute >= 0 && minute <= 59;
}

bool normalize_asset_list(const std::vector<std::string>& input,
                          std::vector<std::string>& output) {
  output.clear();
  output.reserve(input.size());
  for (const auto& item : input) {
    const std::string code = journal_validation::normalize_upper(item);
    if (!journal_validation::valid_asset(code)) return false;
    output.push_back(code);
  }
  return true;
}

bool validate_payment_list(const std::vector<std::string>& input,
                           std::vector<std::string>& output) {
  output.clear();
  output.reserve(input.size());
  for (const auto& item : input) {
    if (!journal_validation::valid_payment_code(item)) return false;
    output.push_back(item);
  }
  return true;
}

}  // namespace

AlertService::AlertService(domain::IAlertRepository& repo, domain::IUserRepository& users,
                           domain::IConsentRepository& consents, IHasher& /*hasher*/,
                           std::string disclaimer_sha256)
    : repo_(repo),
      users_(users),
      consents_(consents),
      disclaimer_sha256_(std::move(disclaimer_sha256)) {}

AlertAddResult AlertService::add(const ExternalUserId& actor, const AlertInput& input) {
  const auto user = users_.find_by_external_id(actor);
  if (!user) return {AlertServiceStatus::consent_required, std::nullopt};
  if (!consents_.has_consent(actor, ConsentDocument::risk_disclaimer, disclaimer_sha256_)) {
    return {AlertServiceStatus::consent_required, std::nullopt};
  }

  Alert alert;
  alert.user_id = user->id;

  if (input.min_net_profit) {
    const std::string currency =
        journal_validation::normalize_upper(input.min_net_profit->currency());
    if (currency.empty() || !journal_validation::valid_asset(currency)) {
      return {AlertServiceStatus::invalid, std::nullopt};
    }
    if (input.min_net_profit->minor() < 0) {
      return {AlertServiceStatus::invalid, std::nullopt};
    }
    alert.min_net_profit = DynamicMoney::from_minor(input.min_net_profit->minor(), currency);
  }

  if (input.max_risk) {
    if (*input.max_risk < 0 || *input.max_risk > 100) {
      return {AlertServiceStatus::invalid, std::nullopt};
    }
    alert.max_risk = *input.max_risk;
  }

  if (!normalize_asset_list(input.assets, alert.assets)) {
    return {AlertServiceStatus::invalid, std::nullopt};
  }
  if (!normalize_asset_list(input.fiats, alert.fiats)) {
    return {AlertServiceStatus::invalid, std::nullopt};
  }
  if (!validate_payment_list(input.payment_methods, alert.payment_methods)) {
    return {AlertServiceStatus::invalid, std::nullopt};
  }

  if (input.quiet_hours) {
    const auto& start = input.quiet_hours->first;
    const auto& end = input.quiet_hours->second;
    if (!valid_time_hm(start) || !valid_time_hm(end) || start == end) {
      return {AlertServiceStatus::invalid, std::nullopt};
    }
    alert.quiet_hours = *input.quiet_hours;
  }

  alert.enabled = input.enabled;

  const auto id = repo_.add(alert);
  return {AlertServiceStatus::ok, id};
}

AlertListResult AlertService::list(const ExternalUserId& actor) {
  const auto user = users_.find_by_external_id(actor);
  if (!user) return {AlertServiceStatus::forbidden, {}};
  return {AlertServiceStatus::ok, repo_.list_by_user(user->id)};
}

AlertActionResult AlertService::off(const ExternalUserId& actor,
                                    std::optional<std::int64_t> alert_id) {
  const auto user = users_.find_by_external_id(actor);
  if (!user) return {AlertServiceStatus::forbidden, 0};
  if (!consents_.has_consent(actor, ConsentDocument::risk_disclaimer, disclaimer_sha256_)) {
    return {AlertServiceStatus::consent_required, 0};
  }

  const std::size_t affected = repo_.disable(user->id, alert_id);
  if (alert_id && affected == 0) return {AlertServiceStatus::not_found, 0};
  return {AlertServiceStatus::ok, affected};
}

AlertActionResult AlertService::remove(const ExternalUserId& actor, std::int64_t alert_id) {
  const auto user = users_.find_by_external_id(actor);
  if (!user) return {AlertServiceStatus::forbidden, 0};
  if (!consents_.has_consent(actor, ConsentDocument::risk_disclaimer, disclaimer_sha256_)) {
    return {AlertServiceStatus::consent_required, 0};
  }

  if (!repo_.remove(user->id, alert_id)) return {AlertServiceStatus::not_found, 0};
  return {AlertServiceStatus::ok, 1};
}

}  // namespace p2p::app
