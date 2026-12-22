#pragma once

#include <string_view>

namespace p2p::infra {

struct BuildInfo {
  std::string_view commit;
  std::string_view version;
};

// Значения подставляются CMake на этапе сборки (target_compile_definitions).
[[nodiscard]] BuildInfo build_info() noexcept;

}  // namespace p2p::infra
