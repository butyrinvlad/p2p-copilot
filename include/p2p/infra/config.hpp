#pragma once

#include <cstdint>
#include <functional>
#include <optional>
#include <stdexcept>
#include <string>
#include <string_view>
#include <vector>
namespace p2p::infra {

enum class RunMode { App, Migrate };

struct ConfigError final : std::runtime_error {
  using std::runtime_error::runtime_error;
};

// Обёртка над секретом: нет неявного преобразования в строку, поэтому случайно
// залогировать значение нельзя — только явно через get().
class Secret {
 public:
  Secret() = default;
  explicit Secret(std::string value) : value_(std::move(value)) {}

  [[nodiscard]] const std::string& get() const noexcept { return value_; }
  [[nodiscard]] bool empty() const noexcept { return value_.empty(); }

 private:
  std::string value_;
};

struct Config {
  RunMode mode{RunMode::App};

  std::string app_env{"dev"};
  std::string log_level{"info"};

  std::string http_host{"127.0.0.1"};
  std::uint16_t http_port{8080};
  bool http_enabled{true};

  Secret telegram_token;
  Secret database_url;
  Secret redis_url;

  std::string migrations_dir{"migrations"};
  bool run_migrations{false};

  std::uint32_t db_pool_size{4};
  std::uint32_t db_connect_timeout_s{5};
  std::uint32_t worker_threads{4};
  std::uint32_t graceful_shutdown_ms{10000};

  // ADR-006: провайдеры включаются только фичефлагом. Mock выключен по умолчанию,
  // в dev включается через .env.
  bool mock_provider_enabled{false};
  std::uint64_t mock_provider_seed{42};

  // Интервал фонового воркера алертов, секунды. 0 — воркер выключен.
  std::uint32_t alerts_interval_seconds{300};

  std::string build_commit;
  std::string build_version;

  using EnvLookup = std::function<std::optional<std::string>(std::string_view)>;

  // Все ошибки валидации собираются и бросаются одним ConfigError.
  static Config from_env(RunMode mode);
  static Config from_env(RunMode mode, const EnvLookup& lookup);

  // Значения для RedactionRegistry: сам DSN/URL/токен и пароль из DSN.
  [[nodiscard]] std::vector<std::string> secrets() const;
};

}  // namespace p2p::infra
