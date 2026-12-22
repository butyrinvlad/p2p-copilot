#pragma once

#include <cstddef>
#include <memory>
#include <optional>
#include <string>
#include <string_view>

#include "p2p/domain/ports.hpp"

namespace p2p::adapters::storage {

// Реализация доменных репозиториев на PostgreSQL.
// Внутри — фиксированный пул соединений; pqxx наружу не выставляется.
class PostgresStore final : public domain::IUserRepository, public domain::IConsentRepository {
 public:
  PostgresStore(std::string connection_string, std::size_t pool_size);
  ~PostgresStore() override;

  PostgresStore(const PostgresStore&) = delete;
  PostgresStore& operator=(const PostgresStore&) = delete;
  PostgresStore(PostgresStore&&) = delete;
  PostgresStore& operator=(PostgresStore&&) = delete;

  [[nodiscard]] std::optional<domain::User> find_by_external_id(
      domain::ExternalUserId external_id) override;

  [[nodiscard]] bool has_consent(domain::ExternalUserId external_id, domain::ConsentDocument document,
                                 std::string_view document_sha256) override;

  void grant(domain::ExternalUserId external_id, const std::optional<std::string>& username,
             domain::ConsentDocument document, const domain::ConsentVersion& consent_version) override;

 private:
  struct Impl;
  std::unique_ptr<Impl> impl_;
};

}  // namespace p2p::adapters::storage
