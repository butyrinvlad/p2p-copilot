#pragma once

#include <string>
#include <string_view>

namespace p2p::infra {

[[nodiscard]] std::string sha256_hex(std::string_view data);

}  // namespace p2p::infra
