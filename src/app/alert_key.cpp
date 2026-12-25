#include "p2p/app/alert_key.hpp"

namespace p2p::app {
namespace {

void hash_combine(std::size_t& seed, std::size_t value) noexcept {
  seed ^= value + static_cast<std::size_t>(0x9e3779b97f4a7c15ULL) + (seed << 6) + (seed >> 2);
}

}  // namespace

std::size_t AlertKeyHash::operator()(const AlertKey& key) const noexcept {
  std::size_t seed = 0;
  hash_combine(seed, std::hash<std::int64_t>{}(key.alert_id));
  hash_combine(seed, std::hash<std::string>{}(key.buy_platform));
  hash_combine(seed, std::hash<std::string>{}(key.buy_external_id));
  hash_combine(seed, std::hash<std::string>{}(key.sell_platform));
  hash_combine(seed, std::hash<std::string>{}(key.sell_external_id));
  return seed;
}

}  // namespace p2p::app
