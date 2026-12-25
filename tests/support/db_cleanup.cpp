#include "support/db_cleanup.hpp"

#include <cstdlib>
#include <stdexcept>

#include "p2p/adapters/storage/pqxx_abi_compat.hpp"

#include <pqxx/pqxx>

namespace p2p::test {

void exec_sql(const std::string& connection_string, const std::string& sql) {
  try {
    pqxx::connection connection{connection_string};
    pqxx::work tx{connection};
    tx.exec(sql);
    tx.commit();
  } catch (const std::exception& error) {
    throw std::runtime_error("test cleanup failed: " + std::string{error.what()});
  }
}

bool table_exists(const std::string& connection_string, const std::string& table) {
  pqxx::connection connection{connection_string};
  pqxx::work tx{connection};
  const auto rows = tx.exec_params("SELECT to_regclass($1) IS NOT NULL", pqxx::params{table});
  tx.commit();
  return rows.at(0).at(0).as<bool>();
}

std::int64_t query_count(const std::string& connection_string, const std::string& sql) {
  pqxx::connection connection{connection_string};
  pqxx::work tx{connection};
  const auto rows = tx.exec(sql);
  tx.commit();
  return rows.at(0).at(0).as<std::int64_t>();
}

std::string test_database_url() {
  const char* value = std::getenv("P2P_TEST_DATABASE_URL");
  if (value == nullptr) return {};
  return std::string{value};
}

}  // namespace p2p::test
