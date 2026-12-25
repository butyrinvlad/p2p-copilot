include(GoogleTest)

add_executable(p2p_unit_tests
  integration/postgres_alerts_test.cpp
  integration/postgres_blacklist_test.cpp
  integration/postgres_offers_test.cpp
  integration/postgres_store_test.cpp
  integration/postgres_trades_test.cpp
  support/db_cleanup.cpp
  unit/admin_blacklist_router_test.cpp
  unit/alert_fsm_test.cpp
  unit/alert_router_test.cpp
  unit/alert_service_test.cpp
  unit/alert_test.cpp
  unit/alert_worker_test.cpp
  unit/blacklist_router_test.cpp
  unit/blacklist_service_test.cpp
  unit/callbacks_test.cpp
  unit/config_test.cpp
  unit/consent_flow_test.cpp
  unit/dynamic_money_test.cpp
  unit/journal_fsm_test.cpp
  unit/journal_period_test.cpp
  unit/journal_router_test.cpp
  unit/logging_leak_test.cpp
  unit/migrator_test.cpp
  unit/mock_provider_test.cpp
  unit/money_test.cpp
  unit/percent_test.cpp
  unit/portable_sha256_test.cpp
  unit/profit_policy_test.cpp
  unit/redaction_test.cpp
  unit/risk_policy_test.cpp
  unit/risk_router_test.cpp
  unit/risk_service_test.cpp
  unit/scan_router_test.cpp
  unit/scan_service_test.cpp
  unit/spread_router_test.cpp
  unit/trade_service_test.cpp
  unit/trade_test.cpp
  unit/volume_test.cpp)

target_include_directories(p2p_unit_tests PRIVATE "${CMAKE_CURRENT_SOURCE_DIR}")

# Интеграционный тест применяет настоящие миграции из репозитория.
target_compile_definitions(p2p_unit_tests PRIVATE
  P2P_MIGRATIONS_DIR="${CMAKE_CURRENT_SOURCE_DIR}/../migrations"
  P2P_GOLDEN_DIR="${CMAKE_CURRENT_SOURCE_DIR}/golden")

target_link_libraries(p2p_unit_tests PRIVATE
  p2p_storage
  p2p_scanners
  p2p_app
  p2p_infra
  GTest::gtest_main
  p2p_warnings
  ${P2P_PQXX_TARGET})

p2p_mark_system_includes(p2p_unit_tests GTest::gtest_main)

# Интеграционные тесты сами пропускаются, если P2P_TEST_DATABASE_URL не задан.
gtest_discover_tests(p2p_unit_tests DISCOVERY_TIMEOUT 30)
