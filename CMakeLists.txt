cmake_minimum_required(VERSION 3.25)
project(p2p_copilot VERSION 0.1.0 LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)
set(CMAKE_EXPORT_COMPILE_COMMANDS ON)
set(CMAKE_POSITION_INDEPENDENT_CODE ON)

if(NOT CMAKE_BUILD_TYPE AND NOT CMAKE_CONFIGURATION_TYPES)
  set(CMAKE_BUILD_TYPE Debug CACHE STRING "Build type" FORCE)
endif()

option(P2P_BUILD_TESTS "Build unit and integration tests" ON)
option(P2P_WARNINGS_AS_ERRORS "Treat compiler warnings as errors" OFF)

set(P2P_GIT_COMMIT "unknown" CACHE STRING "Commit hash baked into the binary")
if(NOT "$ENV{P2P_BUILD_COMMIT}" STREQUAL "")
  set(P2P_GIT_COMMIT "$ENV{P2P_BUILD_COMMIT}")
endif()

list(APPEND CMAKE_MODULE_PATH "${CMAKE_CURRENT_SOURCE_DIR}/cmake")
include(Dependencies)

add_library(p2p_warnings INTERFACE)
target_compile_options(p2p_warnings INTERFACE -Wall -Wextra -Wpedantic -Wshadow)
if(P2P_WARNINGS_AS_ERRORS)
  target_compile_options(p2p_warnings INTERFACE -Werror)
endif()

# Заголовки сторонних библиотек помечаем как системные: иначе -Werror в пресете ci
# начинает валить сборку из-за предупреждений tgbot-cpp/spdlog/httplib.
function(p2p_mark_system_includes target dependency)
  if(NOT TARGET ${dependency})
    return()
  endif()
  get_target_property(_p2p_dep_includes ${dependency} INTERFACE_INCLUDE_DIRECTORIES)
  if(_p2p_dep_includes)
    target_include_directories(${target} SYSTEM PRIVATE ${_p2p_dep_includes})
  endif()
endfunction()

# ---------- domain ----------
# ADR-001: domain не зависит ни от БД, ни от Telegram, ни от HTTP.
add_library(p2p_domain STATIC
  src/domain/consent.cpp
  src/domain/currency.cpp
  src/domain/dynamic_money.cpp
  src/domain/money.cpp
  src/domain/offer.cpp
  src/domain/payment_method.cpp
  src/domain/percent.cpp
  src/domain/profit.cpp
  src/domain/risk.cpp
  src/domain/trade.cpp
  src/domain/user.cpp
  src/domain/volume.cpp)
target_include_directories(p2p_domain PUBLIC "${CMAKE_CURRENT_SOURCE_DIR}/include")
target_link_libraries(p2p_domain PRIVATE p2p_warnings)

# Граница проверяется на конфигурации, а не только глазами на ревью.
get_target_property(P2P_DOMAIN_LINK_LIBRARIES p2p_domain LINK_LIBRARIES)
if(P2P_DOMAIN_LINK_LIBRARIES AND NOT P2P_DOMAIN_LINK_LIBRARIES STREQUAL "P2P_DOMAIN_LINK_LIBRARIES-NOTFOUND")
  foreach(_p2p_link IN LISTS P2P_DOMAIN_LINK_LIBRARIES)
    if(NOT _p2p_link STREQUAL "p2p_warnings")
      message(FATAL_ERROR
        "ADR-001 violated: p2p_domain must not link external targets (found '${_p2p_link}')")
    endif()
  endforeach()
endif()

# ---------- app ----------
add_library(p2p_app STATIC
  src/app/alert_fsm.cpp
  src/app/alert_key.cpp
  src/app/alert_service.cpp
  src/app/alert_worker.cpp
  src/app/blacklist_service.cpp
  src/app/callbacks.cpp
  src/app/disclaimer.cpp
  src/app/journal_fsm.cpp
  src/app/journal_period.cpp
  src/app/risk_service.cpp
  src/app/scan_service.cpp
  src/app/texts.cpp
  src/app/trade_service.cpp
  src/app/update_router.cpp)
target_link_libraries(p2p_app PUBLIC p2p_domain PRIVATE p2p_warnings)

# ---------- infra ----------
add_library(p2p_infra STATIC
  src/infra/app_services.cpp
  src/infra/build_info.cpp
  src/infra/config.cpp
  src/infra/logging.cpp
  src/infra/redaction.cpp
  src/infra/sha256.cpp
  src/infra/thread_pool.cpp)
target_link_libraries(p2p_infra PUBLIC p2p_app
  PRIVATE p2p_warnings spdlog::spdlog OpenSSL::Crypto Threads::Threads)
p2p_mark_system_includes(p2p_infra spdlog::spdlog)
target_compile_definitions(p2p_infra PRIVATE
  P2P_VERSION="${PROJECT_VERSION}"
  P2P_BUILD_COMMIT="${P2P_GIT_COMMIT}")

# ---------- adapters ----------
add_library(p2p_storage STATIC
  src/adapters/storage/db_probe.cpp
  src/adapters/storage/migrator.cpp
  src/adapters/storage/pg_pool.cpp
  src/adapters/storage/postgres_alerts.cpp
  src/adapters/storage/postgres_blacklist.cpp
  src/adapters/storage/postgres_offers.cpp
  src/adapters/storage/postgres_store.cpp
  src/adapters/storage/postgres_trades.cpp)
target_link_libraries(p2p_storage PUBLIC p2p_infra
  PRIVATE p2p_warnings ${P2P_PQXX_TARGET})

add_library(p2p_scanners STATIC
  src/adapters/scanners/mock_provider.cpp)
target_link_libraries(p2p_scanners PUBLIC p2p_domain PRIVATE p2p_warnings)

add_library(p2p_http STATIC
  src/adapters/http/health_server.cpp)
target_link_libraries(p2p_http PUBLIC p2p_infra
  PRIVATE p2p_warnings httplib::httplib Threads::Threads)
p2p_mark_system_includes(p2p_http httplib::httplib)

add_library(p2p_telegram STATIC
  src/adapters/telegram/tg_bot.cpp)
target_link_libraries(p2p_telegram PUBLIC p2p_app
  PRIVATE p2p_warnings p2p_infra TgBot::TgBot Threads::Threads)
p2p_mark_system_includes(p2p_telegram TgBot::TgBot)

# ---------- executables ----------
add_executable(p2p-bot src/bot/main.cpp)
target_link_libraries(p2p-bot PRIVATE
  p2p_telegram p2p_http p2p_storage p2p_scanners p2p_warnings)

add_executable(p2p-migrate src/migrate/main.cpp)
target_link_libraries(p2p-migrate PRIVATE p2p_storage p2p_warnings)

install(TARGETS p2p-bot p2p-migrate RUNTIME DESTINATION bin)
install(DIRECTORY migrations DESTINATION share/p2p)

enable_testing()
if(P2P_BUILD_TESTS AND EXISTS "${CMAKE_CURRENT_SOURCE_DIR}/tests/CMakeLists.txt")
  add_subdirectory(tests)
endif()
