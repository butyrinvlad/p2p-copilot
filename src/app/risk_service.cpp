#include "p2p/app/risk_service.hpp"

#include <optional>

namespace p2p::app {
using namespace p2p::domain;

RiskService::RiskService(IOfferRepository& offers, IBlacklistRepository& blacklist,
                         IHasher& hasher)
    : offers_(offers), blacklist_(blacklist), hasher_(hasher) {}

RiskResult RiskService::evaluate(std::int64_t offer_id) {
  auto offer = offers_.find_by_id(offer_id);
  if (!offer) {
    return RiskResult{RiskStatus::not_found, std::nullopt, std::nullopt, false};
  }
  return evaluate_for_offer(*offer);
}

RiskResult RiskService::evaluate_for_offer(const P2POffer& offer) {
  const std::int64_t latest = offers_.latest_snapshot_id(offer.platform_code);
  if (latest <= 0 || latest != offer.snapshot_id) {
    return RiskResult{RiskStatus::stale, std::optional<P2POffer>{offer}, std::nullopt, false};
  }

  const bool hit = blacklist_.is_approved(hasher_.sha256(offer.payment_method));

  const RiskInput input{offer.counterparty_rating,
                        offer.completed_orders,
                        offer.account_age_days,
                        offer.payment_method_kind,
                        hit};
  const RiskScore score = RiskPolicy::calculate(input);

  return RiskResult{RiskStatus::ok, std::optional<P2POffer>{offer},
                    std::optional<RiskScore>{score}, hit};
}

}  // namespace p2p::app
