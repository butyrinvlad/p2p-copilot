#include "p2p/adapters/storage/postgres_store.hpp"

#include <cstdint>
#include <memory>
#include <optional>
#include <string>
#include <utility>

#include "p2p/adapters/storage/pqxx_abi_compat.hpp"

#include <pqxx/pqxx>

#include "p2p/adapters/storage/pg_pool.hpp"

namespace p2p::adapters::storage {
namespace {

domain::User to_user(const pqxx::row& row) {
  domain::User user;
  user.id = row["id"].as<std::int64_t>();
  user.external_id = row["tg_user_id"].as<std::int64_t>();

  if (!row["tg_username"].is_null()) user.username = row["tg_username"].as<std::string>();
  user.locale = row["locale"].as<std::string>();
  user.role = domain::user_role_from_string(row["role"].as<std::string>())
                  .value_or(domain::UserRole::user);
  user.status = domain::user_status_from_string(row["status"].as<std::string>())
                    .value_or(domain::UserStatus::pending_consent);
  if (!row["consent_version"].is_null()) {
    user.consent_version = row["consent_version"].as<std::string>();
  }
  return user;
}

}  // namespace

struct PostgresStore::Impl {
  Impl(std::string dsn, std::size_t pool_size) : pool(std::move(dsn), pool_size) {}

  PgPool pool;
};

PostgresStore::PostgresStore(std::string connection_string, std::size_t pool_size)
    : impl_(std::make_unique<Impl>(std::move(connection_string), pool_size)) {}

PostgresStore::~PostgresStore() = default;

std::optional<domain::User> PostgresStore::find_by_external_id(domain::ExternalUserId external_id) {
  return impl_->pool.run<std::optional<domain::User>>([external_id](pqxx::connection& connection) {
    pqxx::work tx{connection};
    const auto rows = tx.exec_params(
        "SELECT id, tg_user_id, tg_username, locale, role, status, consent_version "
        "FROM users WHERE tg_user_id = $1 AND deleted_at IS NULL",
        pqxx::params{external_id});
    tx.commit();

    if (rows.empty()) return std::optional<domain::User>{};
    return std::optional<domain::User>{to_user(rows.front())};
  });
}

bool PostgresStore::has_consent(domain::ExternalUserId external_id, domain::ConsentDocument document,
                                std::string_view document_sha256) {
  return impl_->pool.run<bool>([external_id, document, document_sha256](
                                   pqxx::connection& connection) {
    pqxx::work tx{connection};
    const auto rows = tx.exec_params(
        "SELECT 1 FROM user_consents uc "
        "JOIN users u ON u.id = uc.user_id "
        "WHERE u.tg_user_id = $1 AND uc.document = $2 AND uc.document_sha256 = $3 LIMIT 1",
        pqxx::params{external_id, std::string{domain::to_string(document)},
                     std::string{document_sha256}});
    tx.commit();
    return !rows.empty();
  });
}

void PostgresStore::grant(domain::ExternalUserId external_id,
                          const std::optional<std::string>& username,
                          domain::ConsentDocument document,
                          const domain::ConsentVersion& consent_version) {
  impl_->pool.run<bool>([&](pqxx::connection& connection) {
    pqxx::work tx{connection};

    // Одна транзакция: пользователь создаётся только в момент согласия.
    // Повторный вызов не создаёт дубль (ON CONFLICT DO NOTHING) и не «оживляет» blocked/gone.
    tx.exec_params(
        "WITH upserted AS ("
        "  INSERT INTO users (tg_user_id, tg_username, status, consent_version, consent_at, "
        "                     last_seen_at) "
        "  VALUES ($1, NULLIF($2, ''), 'active', $3, now(), now()) "
        "  ON CONFLICT (tg_user_id) DO UPDATE SET "
        "    tg_username = COALESCE(EXCLUDED.tg_username, users.tg_username), "
        "    status = CASE WHEN users.status IN ('blocked', 'gone') THEN users.status "
        "                  ELSE 'active' END, "
        "    consent_version = EXCLUDED.consent_version, "
        "    consent_at = now(), "
        "    last_seen_at = now() "
        "  RETURNING id"
        ") "
        "INSERT INTO user_consents (user_id, document, version, document_sha256) "
        "SELECT id, $4, $5, $6 FROM upserted "
        "ON CONFLICT (user_id, document, document_sha256) WHERE document_sha256 IS NOT NULL "
        "DO NOTHING",
        pqxx::params{external_id, username.value_or(std::string{}), consent_version.version,
                     std::string{domain::to_string(document)}, consent_version.version,
                     consent_version.sha256});

    tx.commit();
    return true;
  });
}

}  // namespace p2p::adapters::storage
