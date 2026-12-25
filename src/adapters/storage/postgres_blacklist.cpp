#include "p2p/adapters/storage/postgres_blacklist.hpp"

#include <cstdint>
#include <memory>
#include <optional>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

#include "p2p/adapters/storage/pqxx_abi_compat.hpp"

#include <pqxx/pqxx>

#include "p2p/adapters/storage/pg_pool.hpp"

namespace p2p::adapters::storage {
namespace {

std::string_view type_to_string(domain::BlacklistType type) noexcept {
  return type == domain::BlacklistType::counterparty ? "counterparty" : "payment_method";
}

domain::BlacklistStatus status_from_string(std::string_view value) noexcept {
  if (value == "approved") return domain::BlacklistStatus::approved;
  if (value == "rejected") return domain::BlacklistStatus::rejected;
  return domain::BlacklistStatus::pending;
}

std::string_view status_to_string(domain::BlacklistStatus status) noexcept {
  switch (status) {
    case domain::BlacklistStatus::pending:
      return "pending";
    case domain::BlacklistStatus::approved:
      return "approved";
    case domain::BlacklistStatus::rejected:
      return "rejected";
  }
  return "pending";
}

domain::BlacklistEntry to_entry(const pqxx::row& row) {
  domain::BlacklistEntry entry;
  entry.id = row["id"].as<std::int64_t>();
  entry.type = row["type"].as<std::string>() == "counterparty"
                   ? domain::BlacklistType::counterparty
                   : domain::BlacklistType::payment_method;
  entry.value_hash = row["value_hash"].as<std::string>();
  if (!row["reason"].is_null()) entry.reason = row["reason"].as<std::string>();
  entry.status = status_from_string(row["status"].as<std::string>());
  entry.added_by = row["added_by"].as<std::int64_t>();
  if (!row["moderated_by"].is_null()) {
    entry.moderated_by = row["moderated_by"].as<std::int64_t>();
  }
  // created_at/moderated_at в UI MVP не показываются; не парсим, чтобы не завязываться
  // на строковый формат timestamptz из pqxx (domain-поля остаются nullopt).
  return entry;
}

constexpr std::string_view kEntryColumns =
    "id, type, value_hash, reason, status, added_by, moderated_by, created_at, moderated_at ";

}  // namespace

struct PostgresBlacklistRepository::Impl {
  Impl(std::string dsn, std::size_t pool_size) : pool(std::move(dsn), pool_size) {}

  PgPool pool;
};

PostgresBlacklistRepository::PostgresBlacklistRepository(std::string connection_string,
                                                         std::size_t pool_size)
    : impl_(std::make_unique<Impl>(std::move(connection_string), pool_size)) {}

PostgresBlacklistRepository::~PostgresBlacklistRepository() = default;

std::optional<std::int64_t> PostgresBlacklistRepository::add(
    const domain::BlacklistEntry& entry) {
  return impl_->pool.run<std::optional<std::int64_t>>([&entry](pqxx::connection& connection) {
    pqxx::work tx{connection};

    // Повтор (type, value_hash, added_by) — не ошибка, а nullopt (ON CONFLICT DO NOTHING).
    // Пустая причина пишется как NULL: NULLIF не требует nullable-биндинга в pqxx.
    const auto rows = tx.exec_params(
        "INSERT INTO blacklist_entries (type, value_hash, reason, status, added_by) "
        "VALUES ($1, $2, NULLIF($3, ''), 'pending', $4) "
        "ON CONFLICT (type, value_hash, added_by) DO NOTHING "
        "RETURNING id",
        pqxx::params{std::string{type_to_string(entry.type)}, entry.value_hash,
                     entry.reason.value_or(std::string{}), entry.added_by});
    tx.commit();

    if (rows.empty()) return std::optional<std::int64_t>{};
    return std::optional<std::int64_t>{rows.at(0).at(0).as<std::int64_t>()};
  });
}

domain::RemoveOutcome PostgresBlacklistRepository::remove(std::int64_t entry_id,
                                                          std::int64_t user_id) {
  return impl_->pool.run<domain::RemoveOutcome>(
      [entry_id, user_id](pqxx::connection& connection) {
        pqxx::work tx{connection};

        const auto removed = tx.exec_params(
            "DELETE FROM blacklist_entries WHERE id = $1 AND added_by = $2 RETURNING id",
            pqxx::params{entry_id, user_id});
        if (!removed.empty()) {
          tx.commit();
          return domain::RemoveOutcome::removed;
        }

        // Строка есть, но добавлена другим — not_owned; строки нет вовсе — not_found.
        const auto existing =
            tx.exec_params("SELECT 1 FROM blacklist_entries WHERE id = $1", pqxx::params{entry_id});
        tx.commit();
        return existing.empty() ? domain::RemoveOutcome::not_found
                                : domain::RemoveOutcome::not_owned;
      });
}

std::vector<domain::BlacklistEntry> PostgresBlacklistRepository::list_by_user(
    std::int64_t user_id) {
  return impl_->pool.run<std::vector<domain::BlacklistEntry>>(
      [user_id](pqxx::connection& connection) {
        pqxx::work tx{connection};
        const auto rows = tx.exec_params(
            std::string{"SELECT "} + std::string{kEntryColumns} +
                "FROM blacklist_entries WHERE added_by = $1 "
                "ORDER BY created_at DESC, id DESC",
            pqxx::params{user_id});

        std::vector<domain::BlacklistEntry> entries;
        entries.reserve(rows.size());
        for (const auto& row : rows) entries.push_back(to_entry(row));

        tx.commit();
        return entries;
      });
}

std::vector<domain::BlacklistEntry> PostgresBlacklistRepository::list_pending() {
  return impl_->pool.run<std::vector<domain::BlacklistEntry>>(
      [](pqxx::connection& connection) {
        pqxx::work tx{connection};
        const auto rows = tx.exec(
            std::string{"SELECT "} + std::string{kEntryColumns} +
            "FROM blacklist_entries WHERE status = 'pending' ORDER BY created_at, id");

        std::vector<domain::BlacklistEntry> entries;
        entries.reserve(rows.size());
        for (const auto& row : rows) entries.push_back(to_entry(row));

        tx.commit();
        return entries;
      });
}

bool PostgresBlacklistRepository::moderate(std::int64_t entry_id, std::int64_t moderator_id,
                                           domain::BlacklistStatus new_status) {
  return impl_->pool.run<bool>([entry_id, moderator_id, new_status](
                                   pqxx::connection& connection) {
    pqxx::work tx{connection};
    const auto rows = tx.exec_params(
        "UPDATE blacklist_entries "
        "SET status = $2, moderated_by = $3, moderated_at = now() "
        "WHERE id = $1 RETURNING id",
        pqxx::params{entry_id, std::string{status_to_string(new_status)}, moderator_id});
    tx.commit();
    return !rows.empty();
  });
}

bool PostgresBlacklistRepository::is_approved(const std::string& value_hash) {
  return impl_->pool.run<bool>([value_hash](pqxx::connection& connection) {
    pqxx::work tx{connection};
    const auto rows = tx.exec_params(
        "SELECT EXISTS(SELECT 1 FROM blacklist_entries "
        "WHERE value_hash = $1 AND status = 'approved') AS ok",
        pqxx::params{value_hash});
    tx.commit();
    return rows.at(0).at(0).as<bool>();
  });
}

}  // namespace p2p::adapters::storage
