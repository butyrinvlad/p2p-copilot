#include <gtest/gtest.h>

#include <algorithm>
#include <map>
#include <optional>
#include <string>
#include <string_view>

#include "p2p/infra/config.hpp"

namespace {

using p2p::infra::Config;
using p2p::infra::ConfigError;
using p2p::infra::RunMode;

using EnvMap = std::map<std::string, std::string>;

std::string valid_token() { return "123456789:" + std::string(35, 'A'); }

Config::EnvLookup lookup_for(const EnvMap& env) {
  return [env](std::string_view key) -> std::optional<std::string> {
    const auto it = env.find(std::string{key});
    if (it == env.end()) return std::nullopt;
    return it->second;
  };
}

EnvMap valid_app_env() {
  return {
      {"DATABASE_URL", "postgresql://p2p:s3cret@localhost:5432/p2p"},
      {"TELEGRAM_BOT_TOKEN", valid_token()},
      {"REDIS_URL", "redis://localhost:6379/0"},
  };
}

bool contains(std::string_view haystack, std::string_view needle) {
  return haystack.find(needle) != std::string_view::npos;
}

std::string error_of(const EnvMap& env, RunMode mode = RunMode::App) {
  try {
    (void)Config::from_env(mode, lookup_for(env));
  } catch (const ConfigError& error) {
    return error.what();
  }
  return {};
}

}  // namespace

TEST(Config, AppliesDefaultsForOptionalValues) {
  const auto config = Config::from_env(RunMode::App, lookup_for(valid_app_env()));

  EXPECT_EQ(config.app_env, "dev");
  EXPECT_EQ(config.log_level, "info");
  EXPECT_EQ(config.http_host, "127.0.0.1");
  EXPECT_EQ(config.http_port, 8080);
  EXPECT_TRUE(config.http_enabled);
  EXPECT_EQ(config.db_pool_size, 4u);
  EXPECT_EQ(config.db_connect_timeout_s, 5u);
  EXPECT_EQ(config.worker_threads, 4u);
  EXPECT_EQ(config.graceful_shutdown_ms, 10000u);
  EXPECT_EQ(config.migrations_dir, "migrations");
  EXPECT_FALSE(config.run_migrations);
  EXPECT_FALSE(config.mock_provider_enabled);
  EXPECT_EQ(config.mock_provider_seed, 42u);
  EXPECT_EQ(config.alerts_interval_seconds, 300u);
}

TEST(Config, ParsesAlertsInterval) {
  auto env = valid_app_env();
  env["P2P_ALERTS_INTERVAL_SECONDS"] = "0";
  auto config = Config::from_env(RunMode::App, lookup_for(env));
  EXPECT_EQ(config.alerts_interval_seconds, 0u);

  env["P2P_ALERTS_INTERVAL_SECONDS"] = "900";
  config = Config::from_env(RunMode::App, lookup_for(env));
  EXPECT_EQ(config.alerts_interval_seconds, 900u);

  env["P2P_ALERTS_INTERVAL_SECONDS"] = "-1";
  const auto message = error_of(env);
  EXPECT_TRUE(contains(message, "P2P_ALERTS_INTERVAL_SECONDS")) << message;
}

TEST(Config, ParsesMockProviderSettings) {
  auto env = valid_app_env();
  env["PROVIDER_MOCK_ENABLED"] = "true";
  env["MOCK_PROVIDER_SEED"] = "7";

  const auto config = Config::from_env(RunMode::App, lookup_for(env));
  EXPECT_TRUE(config.mock_provider_enabled);
  EXPECT_EQ(config.mock_provider_seed, 7u);

  env["MOCK_PROVIDER_SEED"] = "not-a-number";
  const auto message = error_of(env);
  EXPECT_TRUE(contains(message, "MOCK_PROVIDER_SEED")) << message;
}

TEST(Config, CollectsAllErrorsAtOnce) {
  const EnvMap env{
      {"P2P_HTTP_PORT", "70000"},
      {"LOG_LEVEL", "verbose"},
      {"APP_ENV", "production-ish"},
      {"DB_POOL_SIZE", "0"},
      {"DATABASE_URL", "mysql://localhost/db"},
  };

  const auto message = error_of(env);

  EXPECT_TRUE(contains(message, "P2P_HTTP_PORT")) << message;
  EXPECT_TRUE(contains(message, "LOG_LEVEL")) << message;
  EXPECT_TRUE(contains(message, "APP_ENV")) << message;
  EXPECT_TRUE(contains(message, "DB_POOL_SIZE")) << message;
  EXPECT_TRUE(contains(message, "DATABASE_URL")) << message;
  EXPECT_TRUE(contains(message, "TELEGRAM_BOT_TOKEN")) << message;
  EXPECT_TRUE(contains(message, "REDIS_URL")) << message;
}

TEST(Config, RejectsMalformedToken) {
  auto env = valid_app_env();
  env["TELEGRAM_BOT_TOKEN"] = "not-a-token";

  const auto message = error_of(env);
  EXPECT_TRUE(contains(message, "TELEGRAM_BOT_TOKEN")) << message;
}

TEST(Config, TrimsWhitespaceAndTreatsEmptyValueAsUnset) {
  auto env = valid_app_env();
  env["LOG_LEVEL"] = "  debug  ";
  env["TELEGRAM_BOT_TOKEN"] = "   ";

  const auto message = error_of(env);
  EXPECT_TRUE(contains(message, "TELEGRAM_BOT_TOKEN")) << message;

  env["TELEGRAM_BOT_TOKEN"] = valid_token();
  const auto config = Config::from_env(RunMode::App, lookup_for(env));
  EXPECT_EQ(config.log_level, "debug");
}

TEST(Config, MigrateModeDoesNotRequireTokenOrRedis) {
  const EnvMap env{{"DATABASE_URL", "postgresql://p2p:s3cret@localhost:5432/p2p"}};

  const auto config = Config::from_env(RunMode::Migrate, lookup_for(env));
  EXPECT_TRUE(config.mode == RunMode::Migrate);
  EXPECT_TRUE(config.telegram_token.empty());
  EXPECT_TRUE(config.redis_url.empty());
}

TEST(Config, RejectsRedisUrlWithWrongScheme) {
  auto env = valid_app_env();
  env["REDIS_URL"] = "http://localhost:6379";

  const auto message = error_of(env);
  EXPECT_TRUE(contains(message, "REDIS_URL")) << message;
}

TEST(Config, SecretsContainFullDsnAndPassword) {
  const auto config = Config::from_env(RunMode::App, lookup_for(valid_app_env()));
  const auto secrets = config.secrets();

  ASSERT_FALSE(secrets.empty());
  EXPECT_TRUE(std::find(secrets.begin(), secrets.end(), valid_token()) != secrets.end());

  const auto full_dsn = std::string{"postgresql://p2p:s3cret@localhost:5432/p2p"};
  EXPECT_TRUE(std::find(secrets.begin(), secrets.end(), full_dsn) != secrets.end());

  // Пароль отдельно: именно он утекает в текстах ошибок libpq.
  EXPECT_TRUE(std::find(secrets.begin(), secrets.end(), std::string{"s3cret"}) != secrets.end());
}
