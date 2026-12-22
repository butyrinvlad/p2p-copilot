#pragma once

#include <cstddef>
#include <cstdint>
#include <memory>
#include <string>
#include <string_view>
#include <vector>

#include "p2p/domain/ports/offer_repository.hpp"

namespace p2p::adapters::storage {

// История ставок в PostgreSQL: каждый save_snapshot создаёт строку offer_snapshots
// и получает её id — по нему определяется «последний снимок».
class PostgresOfferRepository final : public domain::IOfferRepository {
 public:
  PostgresOfferRepository(std::string connection_string, std::size_t pool_size);
  ~PostgresOfferRepository() override;

  PostgresOfferRepository(const PostgresOfferRepository&) = delete;
  PostgresOfferRepository& operator=(const PostgresOfferRepository&) = delete;
  PostgresOfferRepository(PostgresOfferRepository&&) = delete;
  PostgresOfferRepository& operator=(PostgresOfferRepository&&) = delete;

  void save_snapshot(domain::ProviderSnapshot& snapshot) override;

  [[nodiscard]] std::vector<domain::P2POffer> latest(std::string_view platform_code) override;

  [[nodiscard]] std::optional<domain::P2POffer> find_by_id(std::int64_t id) override;

  [[nodiscard]] std::int64_t latest_snapshot_id(std::string_view platform_code) override;

 private:
  struct Impl;
  std::unique_ptr<Impl> impl_;
};

}  // namespace p2p::adapters::storage
