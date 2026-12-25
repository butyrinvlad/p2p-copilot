#include "p2p/infra/config.hpp"

#include <cstdlib>
#include <initializer_list>
#include <limits>
#include <regex>
#include <utility>

#include "p2p/infra/build_info.hpp"
#include "p2p/infra/redaction.hpp"

namespace p2p::infra {
namespace {

using Lookup = Config::EnvLookup;

Lookup system_lookup() {
  return [](std::string_view key) -> std::optional<std::string> {
    const std::string name{key};
    if (const char* value = std::getenv(name.c_str()); value != nullptr) {
      return std::string{value};
    }
    return std::nullopt;
  };
}

std::string trimmed(std::string value) {
  const auto begin = value.find_first_not_of(" \t\r\n");
  if (begin == std::string::npos) return {};
  const auto end = value.find_last_not_of(" \t\r\n");
  return value.substr(begin, end - begin + 1);
}

// Пустое значение трактуем как «не задано», чтобы пустая строка в .env не ломала дефолт.
std::string value_or(const Lookup& lookup, std::string_view key, std::string_view fallback = {}) {
  const auto raw = lookup(key);
  if (!raw.has_value()) return std::string{fallback};

  auto value = trimmed(*raw);
  if (value.empty()) return std::string{fallback};
  return value;
}

bool one_of(std::string_view value, std::initializer_list<std::string_view> allowed) {
  for (const auto candidate : allowed) {
    if (value == candidate) return true;
  }
  return false;
}

std::uint32_t parse_u32(const std::string& raw, std::string_view key, std::uint32_t min_value,
                        std::uint32_t max_value, std::uint32_t fallback,
                        std::vector<std::string>& errors) {
  if (raw.empty()) return fallback;

  try {
    std::size_t consumed = 0;
    const unsigned long parsed = std::stoul(raw, &consumed);
    if (consumed != raw.size()) throw std::invalid_argument{"trailing characters"};
    if (parsed < min_value || parsed > max_value) {
      errors.push_back(std::string{key} + ": expected value in [" + std::to_string(min_value) + ", " +
                        std::to_string(max_value) + "], got '" + raw + "'");
      return fallback;
    }
    return static_cast<std::uint32_t>(parsed);
  } catch (const std::exception&) {
    errors.push_back(std::string{key} + ": expected integer, got '" + raw + "'");
    return fallback;
  }
}

bool parse_bool(const std::string& raw, std::string_view key, bool fallback,
                std::vector<std::string>& errors) {
  if (raw.empty()) return fallback;
  if (one_of(raw, {"true", "1", "yes", "on"})) return true;
  if (one_of(raw, {"false", "0", "no", "off"})) return false;
  errors.push_back(std::string{key} + ": expected true/false, got '" + raw + "'");
  return fallback;
}

std::uint64_t parse_u64(const std::string& raw, std::string_view key, std::uint64_t fallback,
                        std::vector<std::string>& errors) {
  if (raw.empty()) return fallback;

  try {
    std::size_t consumed = 0;
    const unsigned long long parsed = std::stoull(raw, &consumed);
    if (consumed != raw.size()) throw std::invalid_argument{"trailing characters"};
    return static_cast<std::uint64_t>(parsed);
  } catch (const std::exception&) {
    errors.push_back(std::string{key} + ": expected unsigned integer, got '" + raw + "'");
    return fallback;
  }
}

}  // namespace

Config Config::from_env(RunMode mode) { return from_env(mode, system_lookup()); }

Config Config::from_env(RunMode mode, const EnvLookup& lookup) {
  Config config;
  config.mode = mode;

  std::vector<std::string> errors;

  config.app_env = value_or(lookup, "APP_ENV", "dev");
  if (!one_of(config.app_env, {"dev", "staging", "prod"})) {
    errors.push_back("APP_ENV: expected one of dev|staging|prod, got '" + config.app_env + "'");
  }

  config.log_level = value_or(lookup, "LOG_LEVEL", "info");
  if (!one_of(config.log_level, {"trace", "debug", "info", "warn", "warning", "error", "critical"})) {
    errors.push_back("LOG_LEVEL: unknown level '" + config.log_level + "'");
  }

  config.http_host = value_or(lookup, "P2P_HTTP_HOST", "127.0.0.1");
  config.http_port = static_cast<std::uint16_t>(parse_u32(value_or(lookup, "P2P_HTTP_PORT", "8080"),
                                                          "P2P_HTTP_PORT", 1, 65535, 8080, errors));
  config.http_enabled =
      parse_bool(value_or(lookup, "P2P_HTTP_ENABLED", "true"), "P2P_HTTP_ENABLED", true, errors);

  config.telegram_token = Secret{value_or(lookup, "TELEGRAM_BOT_TOKEN")};
  config.database_url = Secret{value_or(lookup, "DATABASE_URL")};
  config.redis_url = Secret{value_or(lookup, "REDIS_URL")};

  config.migrations_dir = value_or(lookup, "MIGRATIONS_DIR", "migrations");
  config.run_migrations =
      parse_bool(value_or(lookup, "RUN_MIGRATIONS", "false"), "RUN_MIGRATIONS", false, errors);

  config.db_pool_size = parse_u32(value_or(lookup, "DB_POOL_SIZE", "4"), "DB_POOL_SIZE", 1, 64, 4,
                                  errors);
  config.db_connect_timeout_s = parse_u32(value_or(lookup, "DB_CONNECT_TIMEOUT_S", "5"),
                                          "DB_CONNECT_TIMEOUT_S", 1, 60, 5, errors);
  config.worker_threads =
      parse_u32(value_or(lookup, "WORKER_THREADS", "4"), "WORKER_THREADS", 1, 32, 4, errors);
  config.graceful_shutdown_ms = parse_u32(value_or(lookup, "GRACEFUL_SHUTDOWN_MS", "10000"),
                                          "GRACEFUL_SHUTDOWN_MS", 0, 60000, 10000, errors);

  config.mock_provider_enabled =
      parse_bool(value_or(lookup, "PROVIDER_MOCK_ENABLED", "false"), "PROVIDER_MOCK_ENABLED", false,
                 errors);
  config.mock_provider_seed = parse_u64(value_or(lookup, "MOCK_PROVIDER_SEED", "42"),
                                        "MOCK_PROVIDER_SEED", 42, errors);
  const std::string alerts_interval =
      value_or(lookup, "P2P_ALERTS_INTERVAL_SECONDS", "300");
  if (!alerts_interval.empty() && alerts_interval.front() == '-') {
    errors.push_back("P2P_ALERTS_INTERVAL_SECONDS: expected value in [0, " +
                     std::to_string(std::numeric_limits<std::uint32_t>::max()) + "], got '" +
                     alerts_interval + "'");
  } else {
    config.alerts_interval_seconds = parse_u32(
        alerts_interval, "P2P_ALERTS_INTERVAL_SECONDS", 0,
        std::numeric_limits<std::uint32_t>::max(), 300, errors);
  }

  const auto info = build_info();
  config.build_commit = std::string{info.commit};
  config.build_version = std::string{info.version};

  if (config.database_url.empty()) {
    errors.push_back("DATABASE_URL: required (postgresql://user:password@host:5432/dbname)");
  } else if (!std::regex_match(config.database_url.get(),
                               std::regex{R"(^postgres(ql)?://\S+$)"})) {
    errors.push_back("DATABASE_URL: must start with postgresql:// or postgres://");
  }

  if (!config.redis_url.empty() &&
      !std::regex_match(config.redis_url.get(), std::regex{R"(^rediss?://\S+$)"})) {
    errors.push_back("REDIS_URL: must start with redis:// or rediss://");
  }

  if (mode == RunMode::App) {
    if (config.telegram_token.empty()) {
      errors.push_back("TELEGRAM_BOT_TOKEN: required in app mode");
    } else if (!std::regex_match(config.telegram_token.get(),
                                 std::regex{R"(^[0-9]{5,}:[A-Za-z0-9_-]{30,}$)"})) {
      errors.push_back("TELEGRAM_BOT_TOKEN: malformed (expected <bot_id>:<35+ chars>)");
    }

    if (config.redis_url.empty()) {
      errors.push_back("REDIS_URL: required in app mode (redis://host:6379/0)");
    }
  }

  if (config.migrations_dir.empty()) {
    errors.push_back("MIGRATIONS_DIR: must not be empty");
  }

  if (!errors.empty()) {
    std::string message = "invalid configuration:";
    for (const auto& error : errors) {
      message += "\n  - " + error;
    }
    throw ConfigError{message};
  }

  return config;
}

std::vector<std::string> Config::secrets() const {
  std::vector<std::string> values;
  values.reserve(6);

  for (const auto* secret : {&telegram_token, &database_url, &redis_url}) {
    if (!secret->empty()) values.push_back(secret->get());
  }

  // Отдельно редактируем пароль: он попадает в логи при печати ошибок libpq.
  for (const auto* url : {&database_url, &redis_url}) {
    if (url->empty()) continue;
    auto password = extract_url_password(url->get());
    if (!password.empty()) values.push_back(std::move(password));
  }

  return values;
}

}  // namespace p2p::infra
