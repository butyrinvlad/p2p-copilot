#pragma once

#include <condition_variable>
#include <cstddef>
#include <memory>
#include <mutex>
#include <string>
#include <utility>
#include <vector>

#include "p2p/adapters/storage/pqxx_abi_compat.hpp"

#include <pqxx/pqxx>

namespace p2p::adapters::storage {

// Ленивый пул соединений PostgreSQL: соединения создаются по требованию,
// битые не возвращаются в пул (следующий запрос создаст новое).
class PgPool {
 public:
  PgPool(std::string connection_string, std::size_t size);
  ~PgPool();

  PgPool(const PgPool&) = delete;
  PgPool& operator=(const PgPool&) = delete;
  PgPool(PgPool&&) = delete;
  PgPool& operator=(PgPool&&) = delete;

  template <typename Result, typename Fn>
  Result run(Fn&& fn) {
    auto connection = checkout();
    try {
      Result result = fn(*connection);
      checkin(std::move(connection));
      return result;
    } catch (...) {
      discard();
      throw;
    }
  }

 private:
  [[nodiscard]] std::unique_ptr<pqxx::connection> checkout();
  void checkin(std::unique_ptr<pqxx::connection> connection);
  void discard();

  std::string connection_string_;
  std::size_t max_size_;
  std::size_t created_{0};
  std::mutex mutex_;
  std::condition_variable cv_;
  std::vector<std::unique_ptr<pqxx::connection>> idle_;
};

}  // namespace p2p::adapters::storage
