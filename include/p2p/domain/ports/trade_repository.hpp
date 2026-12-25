#pragma once

#include <chrono>
#include <cstddef>
#include <cstdint>
#include <vector>

#include "p2p/domain/trade.hpp"

namespace p2p::domain {

class ITradeRepository {
 public:
  virtual ~ITradeRepository() = default;

  // Возвращает id созданной записи.
  virtual std::int64_t add(const Trade& trade) = 0;

  // Свежие сверху: created_at DESC, id DESC.
  [[nodiscard]] virtual std::vector<Trade> list_by_user(std::int64_t user_id,
                                                        std::size_t limit,
                                                        std::size_t offset) = 0;

  [[nodiscard]] virtual std::size_t count_by_user(std::int64_t user_id) = 0;

  [[nodiscard]] virtual std::vector<Trade> list_by_user_since(
      std::int64_t user_id,
      std::chrono::system_clock::time_point since) = 0;
};

}  // namespace p2p::domain
