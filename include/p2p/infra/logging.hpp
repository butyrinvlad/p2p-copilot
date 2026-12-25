#pragma once

#include <memory>
#include <source_location>
#include <string>
#include <string_view>
#include <utility>

#include <spdlog/fmt/fmt.h>
#include <spdlog/spdlog.h>

#include "p2p/infra/redaction.hpp"

namespace p2p::infra {

void init_logging(std::string_view level, std::string_view app_env,
                  std::shared_ptr<RedactionRegistry> redactions);

// Та же инициализация, но с внешним sink. Нужна тестам: перехватываем вывод,
// чтобы проверить, что секреты не попадают в лог.
void init_logging(std::string_view level, std::string_view app_env,
                  std::shared_ptr<RedactionRegistry> redactions, spdlog::sink_ptr sink);

[[nodiscard]] bool should_log(spdlog::level::level_enum level);

// Записывает сообщение через редактирование секретов. Вызывать только через макросы ниже:
// так в лог попадает корректная точка вызова (файл:строка).
void emit(spdlog::level::level_enum level, const std::source_location& location,
          std::string_view message);

void shutdown_logging();

// location идёт до пачки Args: пакет параметров, за которым в сигнатуре есть
// ещё параметр, — невыводимый контекст, и Args... из аргументов не выведется.
template <class... Args>
void log(spdlog::level::level_enum level, const std::source_location& location,
         fmt::format_string<Args...> format, Args&&... args) {
  if (!should_log(level)) return;
  emit(level, location, fmt::format(format, std::forward<Args>(args)...));
}

}  // namespace p2p::infra

#define LOG_TRACE(...) \
  ::p2p::infra::log(::spdlog::level::trace, ::std::source_location::current(), __VA_ARGS__)
#define LOG_DEBUG(...) \
  ::p2p::infra::log(::spdlog::level::debug, ::std::source_location::current(), __VA_ARGS__)
#define LOG_INFO(...) \
  ::p2p::infra::log(::spdlog::level::info, ::std::source_location::current(), __VA_ARGS__)
#define LOG_WARN(...) \
  ::p2p::infra::log(::spdlog::level::warn, ::std::source_location::current(), __VA_ARGS__)
#define LOG_ERROR(...) \
  ::p2p::infra::log(::spdlog::level::err, ::std::source_location::current(), __VA_ARGS__)
#define LOG_CRITICAL(...) \
  ::p2p::infra::log(::spdlog::level::critical, ::std::source_location::current(), __VA_ARGS__)
