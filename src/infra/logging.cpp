#include "p2p/infra/logging.hpp"

#include <cstdio>
#include <mutex>
#include <utility>

#include <spdlog/sinks/stdout_color_sinks.h>

namespace p2p::infra {
namespace {

std::mutex g_mutex;
std::shared_ptr<RedactionRegistry> g_redactions;

spdlog::level::level_enum level_from_string(std::string_view level) {
  if (level == "trace") return spdlog::level::trace;
  if (level == "debug") return spdlog::level::debug;
  if (level == "info") return spdlog::level::info;
  if (level == "warn" || level == "warning") return spdlog::level::warn;
  if (level == "error") return spdlog::level::err;
  if (level == "critical") return spdlog::level::critical;
  return spdlog::level::info;
}

}  // namespace

void init_logging(std::string_view level, std::string_view app_env,
                  std::shared_ptr<RedactionRegistry> redactions) {
  init_logging(level, app_env, std::move(redactions),
               std::make_shared<spdlog::sinks::stdout_color_sink_mt>());
}

void init_logging(std::string_view level, std::string_view app_env,
                  std::shared_ptr<RedactionRegistry> redactions, spdlog::sink_ptr sink) {
  {
    std::lock_guard lock{g_mutex};
    g_redactions = std::move(redactions);
  }

  if (!sink) sink = std::make_shared<spdlog::sinks::stdout_color_sink_mt>();

  auto logger = std::make_shared<spdlog::logger>("p2p", std::move(sink));
  logger->set_level(level_from_string(level));
  // %s:%# — file:line из source_location; env в префиксе, чтобы окружения не путались.
  logger->set_pattern("[%Y-%m-%dT%H:%M:%S.%e] [%^%l%$] [" + std::string{app_env} + "] [%s:%#] %v");

  spdlog::set_default_logger(std::move(logger));
  spdlog::flush_on(spdlog::level::warn);
  spdlog::set_error_handler([](const std::string& message) {
    std::fprintf(stderr, "spdlog error: %s\n", message.c_str());
  });
}

bool should_log(spdlog::level::level_enum level) {
  auto logger = spdlog::default_logger();
  return logger && logger->should_log(level);
}

void emit(spdlog::level::level_enum level, const std::source_location& location,
          std::string_view message) {
  auto logger = spdlog::default_logger();
  if (!logger) return;

  std::string text{message};
  {
    std::lock_guard lock{g_mutex};
    if (g_redactions) text = g_redactions->redact(text);
  }

  const spdlog::source_loc source{location.file_name(), static_cast<int>(location.line()),
                                  location.function_name()};
  // Порядок аргументов spdlog: (source_loc, level, format, args).
  logger->log(source, level, "{}", text);
}

void shutdown_logging() {
  spdlog::shutdown();
  std::lock_guard lock{g_mutex};
  g_redactions.reset();
}

}  // namespace p2p::infra
