#include "p2p/domain/consent.hpp"

namespace p2p::domain {

std::string_view to_string(ConsentDocument document) noexcept {
  switch (document) {
    case ConsentDocument::terms:
      return "terms";
    case ConsentDocument::privacy:
      return "privacy";
    case ConsentDocument::risk_disclaimer:
      return "risk_disclaimer";
  }
  return "risk_disclaimer";
}

std::optional<ConsentDocument> consent_document_from_string(std::string_view value) noexcept {
  if (value == "terms") return ConsentDocument::terms;
  if (value == "privacy") return ConsentDocument::privacy;
  if (value == "risk_disclaimer") return ConsentDocument::risk_disclaimer;
  return std::nullopt;
}

}  // namespace p2p::domain
