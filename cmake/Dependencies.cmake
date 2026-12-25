include_guard(GLOBAL)

include(FetchContent)

find_package(Threads REQUIRED)
find_package(OpenSSL REQUIRED)

if(P2P_BUILD_TESTS)
  find_package(GTest CONFIG QUIET)
  if(NOT GTest_FOUND)
    message(STATUS "GTest not found in system paths, fetching v1.14.0")
    set(INSTALL_GTEST OFF CACHE BOOL "" FORCE)
    set(gtest_force_shared_crt ON CACHE BOOL "" FORCE)
    FetchContent_Declare(googletest
      URL https://github.com/google/googletest/archive/refs/tags/v1.14.0.tar.gz
      DOWNLOAD_EXTRACT_TIMESTAMP TRUE)
    FetchContent_MakeAvailable(googletest)
  endif()
endif()

# spdlog: в Docker ставится из apt (libspdlog-dev), FetchContent — только fallback
# для локальной сборки без системного пакета.
find_package(spdlog CONFIG QUIET)
if(NOT spdlog_FOUND)
  message(STATUS "spdlog not found in system paths, fetching v1.14.1")
  set(SPDLOG_BUILD_EXAMPLE OFF CACHE BOOL "" FORCE)
  set(SPDLOG_BUILD_TESTS OFF CACHE BOOL "" FORCE)
  set(SPDLOG_BUILD_BENCH OFF CACHE BOOL "" FORCE)
  set(SPDLOG_INSTALL OFF CACHE BOOL "" FORCE)
  FetchContent_Declare(spdlog
    GIT_REPOSITORY https://github.com/gabime/spdlog.git
    GIT_TAG v1.14.1
    GIT_SHALLOW TRUE)
  FetchContent_MakeAvailable(spdlog)
endif()

# cpp-httplib (ADR-002): header-only, в Docker — libcpp-httplib-dev.
find_package(httplib CONFIG QUIET)
if(NOT httplib_FOUND)
  message(STATUS "cpp-httplib not found in system paths, fetching v0.18.3")
  set(HTTPLIB_COMPILE OFF CACHE BOOL "" FORCE)
  set(HTTPLIB_INSTALL OFF CACHE BOOL "" FORCE)
  set(HTTPLIB_USE_ZLIB_IF_AVAILABLE OFF CACHE BOOL "" FORCE)
  set(HTTPLIB_USE_OPENSSL_IF_AVAILABLE OFF CACHE BOOL "" FORCE)
  FetchContent_Declare(httplib
    GIT_REPOSITORY https://github.com/yhirose/cpp-httplib.git
    GIT_TAG v0.18.3
    GIT_SHALLOW TRUE)
  FetchContent_MakeAvailable(httplib)
endif()

# tgbot-cpp: системного пакета в Ubuntu нет, собираем из исходников по закреплённому тегу.
# Версия зафиксирована, чтобы смена сигнатур Bot API не прилетала в сборку неожиданно.
find_package(TgBot CONFIG QUIET)
if(NOT TgBot_FOUND)
  message(STATUS "tgbot-cpp not found in system paths, fetching v1.9")
  find_package(Boost REQUIRED COMPONENTS system)
  find_package(CURL REQUIRED)

  set(TGBOT_BUILD_TESTS OFF CACHE BOOL "" FORCE)
  set(TGBOT_BUILD_EXAMPLES OFF CACHE BOOL "" FORCE)
  set(TGBOT_BUILD_SHARED OFF CACHE BOOL "" FORCE)
  set(TGBOT_INSTALL OFF CACHE BOOL "" FORCE)
  set(TGBOT_ENABLE_TESTS OFF CACHE BOOL "" FORCE)

  FetchContent_Declare(tgbotcpp
    GIT_REPOSITORY https://github.com/reo7sp/tgbot-cpp.git
    GIT_TAG v1.9
    GIT_SHALLOW TRUE)
  FetchContent_MakeAvailable(tgbotcpp)

  # v1.9 объявляет add_library(TgBot ...) без NAMESPACE.
  # TgBot::TgBot есть только у установленного пакета (install(EXPORT ... NAMESPACE TgBot::)),
  # поэтому для сборки из исходников даём алиас сами.
  if(TARGET TgBot AND NOT TARGET TgBot::TgBot)
    add_library(TgBot::TgBot ALIAS TgBot)
  endif()
endif()

if(NOT TARGET TgBot::TgBot)
  message(FATAL_ERROR
    "tgbot-cpp target 'TgBot::TgBot' not found. Install tgbot-cpp or enable network access for FetchContent.")
endif()

# libpqxx: разные версии экспортируют разное имя таргета, поэтому кладём его в P2P_PQXX_TARGET.
find_package(libpqxx CONFIG QUIET)
if(NOT libpqxx_FOUND)
  find_package(PkgConfig QUIET)
  if(PkgConfig_FOUND)
    pkg_check_modules(PQXX IMPORTED_TARGET libpqxx)
  endif()
endif()

if(TARGET libpqxx::pqxx)
  set(P2P_PQXX_TARGET libpqxx::pqxx)
elseif(TARGET pqxx)
  set(P2P_PQXX_TARGET pqxx)
elseif(TARGET PkgConfig::PQXX)
  set(P2P_PQXX_TARGET PkgConfig::PQXX)
else()
  message(FATAL_ERROR
    "libpqxx not found. Install libpqxx-dev (Debian/Ubuntu) or set CMAKE_PREFIX_PATH.")
endif()
