#include "p2p/app/disclaimer.hpp"

#include "p2p/app/texts.hpp"

namespace p2p::app {
namespace {

constexpr std::string_view kDisclaimerVersion = "2026-12-14.1";

}  // namespace

const DisclaimerDocument& current_disclaimer() noexcept {
  // Текст берём из словаря: хэш тогда считается ровно по тому тексту,
  // который пользователь видит в /start.
  static const DisclaimerDocument document{kDisclaimerVersion, tr(TextKey::start_disclaimer)};
  return document;
}

}  // namespace p2p::app
