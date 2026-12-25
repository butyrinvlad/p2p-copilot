#pragma once

#include <cstddef>
#include <cstdint>
#include <memory>
#include <string>
#include <vector>

#include "p2p/domain/ports/trade_repository.hpp"

namespace p2p::adapters::storage {

// Журнал сделок в PostgreSQL. Внутри — собственный пул соединений,
// pqxx наружу не выставляется.
class PostgresTradeRepository final : public domain::ITradeRepository {
 public:
  PostgresTradeRepository(std::string connection_string, std::size_t pool_size);
  ~PostgresTradeRepository() override;

  PostgresTradeRepository(const PostgresTradeRepository&) = delete;
  PostgresTradeRepository& operator=(const PostgresTradeRepository&) = delete;
  PostgresTradeRepository(PostgresTradeRepository&&) = delete;
  PostgresTradeRepository& operator=(PostgresTradeRepository&&) = delete;

  std::int64_t add(const domain::Trade& trade) override;

  [[nodiscard]] std::vector<domain::Trade> list_by_user(std::int64_t user_id,
                                                        std::size_t limit,
                                                        std::size_t offset) override;

  [[nodiscard]] std::size_t count_by_user(std::int64_t user_id) override;

  [[nodiscard]] std::vector<domain::Trade> list_by_user_since(
      std::int64_t user_id,
      std::chrono::system_clock::time_point since) override;

 private:
  struct Impl;
  std::unique_ptr<Impl> impl_;
};

}  // namespace p2p::adapters::storage
