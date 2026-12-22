#pragma once

#include <cstdint>
#include <string>

namespace p2p::test {

// Выполняет один SQL-скрипт на тестовой БД. Используется только для уборки
// после интеграционных тестов мигратора.
void exec_sql(const std::string& connection_string, const std::string& sql);

// Проверяет существование таблицы (без учёта схемы).
[[nodiscard]] bool table_exists(const std::string& connection_string, const std::string& table);

// Первое значение первого столбца как число.
[[nodiscard]] std::int64_t query_count(const std::string& connection_string, const std::string& sql);

// DSN тестовой БД из окружения; пустая строка — интеграционные тесты пропускаются.
[[nodiscard]] std::string test_database_url();

}  // namespace p2p::test
