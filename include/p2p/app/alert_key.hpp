#pragma once

#include <cstddef>
#include <cstdint>
#include <functional>
#include <string>

namespace p2p::app {

// Ключ дедупликации алертов (ADR-016): стабильные идентификаторы связки,
// а не offer_id/snapshot_id (они меняются каждый скан).
struct AlertKey {
  std::int64_t alert_id = 0;
  std::string buy_platform;
  std::string buy_external_id;
  std::string sell_platform;
  std::string sell_external_id;

  bool operator==(const AlertKey& other) const = default;
};

struct AlertKeyHash {
  std::size_t operator()(const AlertKey& key) const noexcept;
};

}  // namespace p2p::app
