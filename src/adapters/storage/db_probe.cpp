#include "p2p/adapters/storage/db_probe.hpp"

#include <utility>

#include "p2p/adapters/storage/pqxx_abi_compat.hpp"

#include <pqxx/pqxx>

#include "p2p/infra/logging.hpp"

namespace p2p::adapters::storage {
namespace {

std::string with_connect_timeout(std::string dsn, unsigned timeout_s) {
  if (dsn.find("connect_timeout") != std::string::npos) return dsn;

  dsn += (dsn.find('?') == std::string::npos) ? "?connect_timeout=" : "&connect_timeout=";
  dsn += std::to_string(timeout_s);
  return dsn;
}

}  // namespace

HealthProbe make_postgres_probe(std::string connection_string, unsigned connect_timeout_s) {
  auto dsn = with_connect_timeout(std::move(connection_string), connect_timeout_s);

  return [dsn = std::move(dsn)]() -> bool {
    try {
      pqxx::connection connection{dsn};
      pqxx::nontransaction tx{connection};
      tx.exec("SELECT 1");
      return true;
    } catch (const std::exception& error) {
      // DSN в лог не попадает: строка маскируется RedactionRegistry.
      LOG_DEBUG("postgres readiness probe failed: {}", error.what());
      return false;
    }
  };
}

}  // namespace p2p::adapters::storage
