#pragma once

#include <cstdint>

#include "p2p/app/ports.hpp"
#include "p2p/domain/ports/blacklist_repository.hpp"
#include "p2p/domain/ports/offer_repository.hpp"
#include "p2p/domain/risk.hpp"

namespace p2p::app {

// Read-only оценка риска по сохранённой ставке (ADR-014 §4).
// Риск не вычитается из net_profit (ADR-012).
class RiskService {
 public:
  RiskService(domain::IOfferRepository& offers, domain::IBlacklistRepository& blacklist,
              IHasher& hasher);

  RiskService(const RiskService&) = delete;
  RiskService& operator=(const RiskService&) = delete;

  [[nodiscard]] domain::RiskResult evaluate(std::int64_t offer_id);
  [[nodiscard]] domain::RiskResult evaluate_for_offer(const domain::P2POffer& offer);

 private:
  domain::IOfferRepository& offers_;
  domain::IBlacklistRepository& blacklist_;
  IHasher& hasher_;
};

}  // namespace p2p::app
