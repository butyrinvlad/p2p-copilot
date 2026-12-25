#include "p2p/adapters/storage/migrator.hpp"

#include <algorithm>
#include <chrono>
#include <fstream>
#include <map>
#include <regex>
#include <sstream>
#include <stdexcept>
#include <utility>

#include "p2p/adapters/storage/pqxx_abi_compat.hpp"

#include <pqxx/pqxx>

#include "p2p/infra/logging.hpp"
#include "p2p/infra/sha256.hpp"

namespace p2p::adapters::storage {
namespace fs = std::filesystem;
namespace {

constexpr std::string_view kBootstrapSql = R"sql(
CREATE TABLE IF NOT EXISTS schema_migrations (
    version     text PRIMARY KEY,
    name        text NOT NULL,
    checksum    text NOT NULL,
    applied_at  timestamptz NOT NULL DEFAULT now(),
    duration_ms integer NOT NULL DEFAULT 0
);
)sql";

// CRLF -> LF: чек-сумма не должна зависеть от того, как файл выдан на Windows.
std::string normalize_newlines(std::string text) {
  std::string out;
  out.reserve(text.size());
  for (std::size_t i = 0; i < text.size(); ++i) {
    if (text[i] == '\r' && i + 1 < text.size() && text[i + 1] == '\n') continue;
    out.push_back(text[i]);
  }
  return out;
}

std::string read_sql(const fs::path& path) {
  std::ifstream in{path, std::ios::binary};
  if (!in) throw std::runtime_error("cannot read migration file: " + path.string());

  std::ostringstream buffer;
  buffer << in.rdbuf();
  return normalize_newlines(buffer.str());
}

std::map<std::string, std::string> fetch_applied(pqxx::connection& connection) {
  std::map<std::string, std::string> applied;

  pqxx::work tx{connection};
  for (const auto& row : tx.exec("SELECT version, checksum FROM schema_migrations")) {
    applied.emplace(row[0].as<std::string>(), row[1].as<std::string>());
  }
  tx.commit();
  return applied;
}

void ensure_schema_table(pqxx::connection& connection) {
  pqxx::work tx{connection};
  tx.exec(kBootstrapSql);
  tx.commit();
}

}  // namespace

Migrator::Migrator(std::string connection_string, fs::path migrations_dir)
    : connection_string_(std::move(connection_string)), migrations_dir_(std::move(migrations_dir)) {}

std::vector<MigrationFile> Migrator::load_files() const {
  if (!fs::is_directory(migrations_dir_)) {
    throw std::runtime_error("migrations dir does not exist: " + migrations_dir_.string());
  }

  const std::regex pattern{R"(^(\d{4})_([A-Za-z0-9_]+)\.sql$)"};
  std::vector<MigrationFile> files;

  for (const auto& entry : fs::directory_iterator(migrations_dir_)) {
    if (!entry.is_regular_file()) continue;

    const auto filename = entry.path().filename().string();
    std::smatch match;
    if (!std::regex_match(filename, match, pattern)) {
      LOG_WARN("migrations: skipping unexpected file '{}'", filename);
      continue;
    }

    MigrationFile file;
    file.version = match[1].str();
    file.name = match[2].str();
    file.path = entry.path();
    file.sql = read_sql(file.path);
    file.checksum = infra::sha256_hex(file.sql);
    files.push_back(std::move(file));
  }

  std::sort(files.begin(), files.end(),
            [](const MigrationFile& lhs, const MigrationFile& rhs) { return lhs.version < rhs.version; });

  for (std::size_t i = 1; i < files.size(); ++i) {
    if (files[i].version == files[i - 1].version) {
      throw std::runtime_error("migrations: duplicate version " + files[i].version + " (" +
                               files[i - 1].path.filename().string() + ", " +
                               files[i].path.filename().string() + ")");
    }
  }

  return files;
}

int Migrator::run(bool dry_run) {
  const auto files = load_files();

  pqxx::connection connection{connection_string_};
  ensure_schema_table(connection);
  const auto applied = fetch_applied(connection);

  int touched = 0;
  for (const auto& file : files) {
    const auto existing = applied.find(file.version);

    if (existing != applied.end()) {
      if (existing->second != file.checksum) {
        throw std::runtime_error(
            "migrations: checksum mismatch for " + file.version + "_" + file.name +
            " — миграция уже применена с другим содержимым. Не редактируйте применённые миграции, "
            "добавьте новую. applied=" + existing->second + " current=" + file.checksum);
      }
      LOG_DEBUG("migrations: {} {} already applied", file.version, file.name);
      continue;
    }

    if (dry_run) {
      LOG_INFO("migrations: [dry-run] would apply {} {} ({})", file.version, file.name,
               file.path.filename().string());
      ++touched;
      continue;
    }

    const auto started = std::chrono::steady_clock::now();

    pqxx::work tx{connection};
    tx.exec(file.sql);
    const auto elapsed = std::chrono::duration_cast<std::chrono::milliseconds>(
        std::chrono::steady_clock::now() - started);
    // pqxx::params работает и на 7.9, и на 7.10 (exec_params там уже deprecated).
    tx.exec_params(
        "INSERT INTO schema_migrations (version, name, checksum, duration_ms) VALUES ($1, $2, $3, $4)",
        pqxx::params{file.version, file.name, file.checksum, static_cast<int>(elapsed.count())});
    tx.commit();

    LOG_INFO("migrations: applied {} {} in {} ms", file.version, file.name, elapsed.count());
    ++touched;
  }

  if (touched == 0) LOG_INFO("migrations: nothing to apply ({} already up to date)", applied.size());
  return touched;
}

void Migrator::print_status() {
  const auto files = load_files();

  pqxx::connection connection{connection_string_};
  ensure_schema_table(connection);
  const auto applied = fetch_applied(connection);

  LOG_INFO("migrations: {} file(s), {} applied, dir={}", files.size(), applied.size(),
           migrations_dir_.string());

  for (const auto& file : files) {
    const auto existing = applied.find(file.version);
    if (existing == applied.end()) {
      LOG_INFO("  [pending] {} {}", file.version, file.name);
    } else if (existing->second != file.checksum) {
      LOG_ERROR("  [checksum-mismatch] {} {}", file.version, file.name);
    } else {
      LOG_INFO("  [applied] {} {}", file.version, file.name);
    }
  }
}

}  // namespace p2p::adapters::storage
