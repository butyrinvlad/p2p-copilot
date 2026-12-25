#pragma once

#include <cstddef>
#include <cstdint>
#include <memory>
#include <optional>
#include <string>
#include <vector>

#include "p2p/domain/ports/alert_repository.hpp"

namespace p2p::adapters::storage {

// Правила алертов в PostgreSQL. Внутри — собственный пул соединений,
// pqxx наружу не выставляется.
class PostgresAlertRepository final : public domain::IAlertRepository {
 public:
  PostgresAlertRepository(std::string connection_string, std::size_t pool_size);
  ~PostgresAlertRepository() override;

  PostgresAlertRepository(const PostgresAlertRepository&) = delete;
  PostgresAlertRepository& operator=(const PostgresAlertRepository&) = delete;
  PostgresAlertRepository(PostgresAlertRepository&&) = delete;
  PostgresAlertRepository& operator=(PostgresAlertRepository&&) = delete;

  std::int64_t add(const domain::Alert& alert) override;

  [[nodiscard]] std::vector<domain::Alert> list_by_user(std::int64_t user_id) override;

  [[nodiscard]] std::vector<domain::EnabledAlert> list_enabled() override;

  std::size_t disable(std::int64_t user_id, std::optional<std::int64_t> alert_id) override;

  bool remove(std::int64_t user_id, std::int64_t alert_id) override;

 private:
  struct Impl;
  std::unique_ptr<Impl> impl_;
};

}  // namespace p2p::adapters::storage
