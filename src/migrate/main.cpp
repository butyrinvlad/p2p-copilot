#include <cstdio>
#include <exception>
#include <string>
#include <string_view>
#include <utility>

#include "p2p/adapters/storage/migrator.hpp"
#include "p2p/infra/config.hpp"
#include "p2p/infra/logging.hpp"
#include "p2p/infra/redaction.hpp"

namespace {

void print_usage(const char* program) {
  std::printf(
      "usage: %s [--status] [--dry-run] [--dir <path>]\n"
      "\n"
      "  --status    показать состояние миграций и выйти\n"
      "  --dry-run   показать, что будет применено, без изменений в БД\n"
      "  --dir       каталог с миграциями (по умолчанию $MIGRATIONS_DIR или ./migrations)\n",
      program);
}

}  // namespace

int main(int argc, char** argv) {
  using namespace p2p;

  bool status_only = false;
  bool dry_run = false;
  std::string migrations_dir;

  for (int i = 1; i < argc; ++i) {
    const std::string_view argument{argv[i]};

    if (argument == "--status") {
      status_only = true;
    } else if (argument == "--dry-run") {
      dry_run = true;
    } else if (argument == "--dir") {
      if (i + 1 >= argc) {
        std::fprintf(stderr, "--dir requires a path\n");
        return 64;
      }
      migrations_dir = argv[++i];
    } else if (argument == "--help" || argument == "-h") {
      print_usage(argv[0]);
      return 0;
    } else {
      std::fprintf(stderr, "unknown argument: %s\n", argv[i]);
      print_usage(argv[0]);
      return 64;
    }
  }

  try {
    const auto config = infra::Config::from_env(infra::RunMode::Migrate);

    auto redactions = std::make_shared<infra::RedactionRegistry>();
    for (const auto& secret : config.secrets()) redactions->add(secret);
    infra::init_logging(config.log_level, config.app_env, std::move(redactions));

    adapters::storage::Migrator migrator{
        config.database_url.get(),
        migrations_dir.empty() ? std::filesystem::path{config.migrations_dir}
                               : std::filesystem::path{migrations_dir}};

    if (status_only) {
      migrator.print_status();
      infra::shutdown_logging();
      return 0;
    }

    const int touched = migrator.run(dry_run);
    LOG_INFO("migrations: {} ({})", dry_run ? "planned" : "applied", touched);

    infra::shutdown_logging();
    return 0;
  } catch (const infra::ConfigError& error) {
    std::fprintf(stderr, "configuration error: %s\n", error.what());
    return 2;
  } catch (const std::exception& error) {
    std::fprintf(stderr, "migration failed: %s\n", error.what());
    return 1;
  }
}
