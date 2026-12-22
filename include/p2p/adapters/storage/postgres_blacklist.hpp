#pragma once

#include <cstddef>
#include <cstdint>
#include <memory>
#include <optional>
#include <string>
#include <vector>

#include "p2p/domain/ports/blacklist_repository.hpp"

namespace p2p::adapters::storage {

// Чёрный список в PostgreSQL (ADR-014 §3, §5).
// Внутри — собственный пул соединений, pqxx наружу не выставляется.
class PostgresBlacklistRepository final : public domain::IBlacklistRepository {
 public:
  PostgresBlacklistRepository(std::string connection_string, std::size_t pool_size);
  ~PostgresBlacklistRepository() override;

  PostgresBlacklistRepository(const PostgresBlacklistRepository&) = delete;
  PostgresBlacklistRepository& operator=(const PostgresBlacklistRepository&) = delete;
  PostgresBlacklistRepository(PostgresBlacklistRepository&&) = delete;
  PostgresBlacklistRepository& operator=(PostgresBlacklistRepository&&) = delete;

  std::optional<std::int64_t> add(const domain::BlacklistEntry& entry) override;

  [[nodiscard]] domain::RemoveOutcome remove(std::int64_t entry_id,
                                             std::int64_t user_id) override;

  [[nodiscard]] std::vector<domain::BlacklistEntry> list_by_user(
      std::int64_t user_id) override;

  [[nodiscard]] std::vector<domain::BlacklistEntry> list_pending() override;

  bool moderate(std::int64_t entry_id, std::int64_t moderator_id,
                domain::BlacklistStatus new_status) override;

  [[nodiscard]] bool is_approved(const std::string& value_hash) override;

 private:
  struct Impl;
  std::unique_ptr<Impl> impl_;
};

}  // namespace p2p::adapters::storage
