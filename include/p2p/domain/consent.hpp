#pragma once

#include <optional>
#include <string>
#include <string_view>

#include "p2p/domain/ids.hpp"

namespace p2p::domain {

enum class ConsentDocument { terms, privacy, risk_disclaimer };

// Версия документа — человекочитаемый номер + sha256 текста.
// sha256 позволяет отличить редакции, даже если номер версии не изменили.
struct ConsentVersion {
  std::string version;
  std::string sha256;
};

[[nodiscard]] std::string_view to_string(ConsentDocument document) noexcept;
[[nodiscard]] std::optional<ConsentDocument> consent_document_from_string(
    std::string_view value) noexcept;

}  // namespace p2p::domain
