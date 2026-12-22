#pragma once

#include <cstdint>
#include <filesystem>
#include <string>
#include <vector>

namespace p2p::adapters::storage {

struct MigrationFile {
  std::string version;   // "0001"
  std::string name;      // "init"
  std::string checksum;  // sha256 от нормализованного текста (LF)
  std::string sql;
  std::filesystem::path path;
};

struct AppliedMigration {
  std::string version;
  std::string name;
  std::string checksum;
  bool checksum_matches{true};
};

// Простой SQL-мигратор: файлы NNNN_name.sql, таблица schema_migrations,
// идемпотентный запуск, падение при изменении уже применённой миграции (ADR-010).
class Migrator {
 public:
  Migrator(std::string connection_string, std::filesystem::path migrations_dir);

  [[nodiscard]] std::vector<MigrationFile> load_files() const;

  // Применяет неприменённые миграции. Возвращает количество затронутых файлов.
  int run(bool dry_run);

  // Печатает состояние: applied/pending/checksum mismatch. Ничего не меняет.
  void print_status();

 private:
  std::string connection_string_;
  std::filesystem::path migrations_dir_;
};

}  // namespace p2p::adapters::storage
