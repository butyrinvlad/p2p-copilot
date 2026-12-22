#include "p2p/domain/offer.hpp"

namespace p2p::domain {

std::string_view to_string(OfferSide side) noexcept {
  switch (side) {
    case OfferSide::buy:
      return "buy";
    case OfferSide::sell:
      return "sell";
  }
  return "buy";
}

std::optional<OfferSide> offer_side_from_string(std::string_view value) noexcept {
  if (value == "buy") return OfferSide::buy;
  if (value == "sell") return OfferSide::sell;
  return std::nullopt;
}

}  // namespace p2p::domain
