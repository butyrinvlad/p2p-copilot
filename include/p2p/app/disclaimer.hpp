#pragma once

#include <string_view>

namespace p2p::app {

struct DisclaimerDocument {
  std::string_view version;
  std::string_view text;
};

// Единственный экземпляр действующего дисклеймера.
// Версия дублируется в тексте — это проверяется тестом в части 2.
[[nodiscard]] const DisclaimerDocument& current_disclaimer() noexcept;

}  // namespace p2p::app
