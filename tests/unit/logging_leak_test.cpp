#include <gtest/gtest.h>

#include <memory>
#include <sstream>
#include <string>

#include <spdlog/sinks/ostream_sink.h>

#include "p2p/infra/logging.hpp"
#include "p2p/infra/redaction.hpp"

namespace {

using p2p::infra::init_logging;
using p2p::infra::RedactionRegistry;
using p2p::infra::shutdown_logging;

class LoggingLeakTest : public ::testing::Test {
 protected:
  void TearDown() override { shutdown_logging(); }
};

}  // namespace

// Сканер логов: прогоняем реальные секреты через публичный путь логирования
// и убеждаемся, что в перехваченном выводе их нет.
TEST_F(LoggingLeakTest, TokenAndPasswordNeverReachSink) {
  const std::string token = "123456789:" + std::string(35, 'B');
  const std::string password = "s3cret-password";
  const std::string dsn = "postgresql://p2p:" + password + "@db:5432/p2p";

  std::ostringstream captured;
  auto sink = std::make_shared<spdlog::sinks::ostream_sink_mt>(captured);

  auto registry = std::make_shared<RedactionRegistry>();
  registry->add(token);
  registry->add(dsn);
  registry->add(password);

  init_logging("debug", "test", registry, sink);

  LOG_INFO("connecting with dsn={}", dsn);
  LOG_WARN("auth failed, token={}", token);
  LOG_ERROR("retry with password={}", password);

  shutdown_logging();

  const std::string text = captured.str();
  ASSERT_FALSE(text.empty());
  EXPECT_EQ(text.find(token), std::string::npos) << text;
  EXPECT_EQ(text.find(password), std::string::npos) << text;
  EXPECT_NE(text.find(std::string{RedactionRegistry::kMask}), std::string::npos) << text;
}

TEST_F(LoggingLeakTest, RespectsConfiguredLevel) {
  std::ostringstream captured;
  auto sink = std::make_shared<spdlog::sinks::ostream_sink_mt>(captured);

  init_logging("warn", "test", std::make_shared<RedactionRegistry>(), sink);

  LOG_DEBUG("should not appear");
  LOG_WARN("should appear");

  shutdown_logging();

  const std::string text = captured.str();
  EXPECT_EQ(text.find("should not appear"), std::string::npos) << text;
  EXPECT_NE(text.find("should appear"), std::string::npos) << text;
}
