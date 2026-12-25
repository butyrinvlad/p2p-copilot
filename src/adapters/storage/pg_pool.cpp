#include "p2p/adapters/storage/pqxx_abi_compat.hpp"

#include "p2p/adapters/storage/pg_pool.hpp"

#include <stdexcept>
#include <utility>

namespace p2p::adapters::storage {

PgPool::PgPool(std::string connection_string, std::size_t size)
    : connection_string_(std::move(connection_string)), max_size_(size) {
  if (max_size_ == 0) throw std::invalid_argument("postgres pool size must be positive");
}

PgPool::~PgPool() = default;

std::unique_ptr<pqxx::connection> PgPool::checkout() {
  std::unique_lock lock{mutex_};
  cv_.wait(lock, [this] { return !idle_.empty() || created_ < max_size_; });

  if (!idle_.empty()) {
    auto connection = std::move(idle_.back());
    idle_.pop_back();
    return connection;
  }

  ++created_;
  lock.unlock();

  try {
    return std::make_unique<pqxx::connection>(connection_string_);
  } catch (...) {
    std::lock_guard guard{mutex_};
    --created_;
    cv_.notify_one();
    throw;
  }
}

void PgPool::checkin(std::unique_ptr<pqxx::connection> connection) {
  {
    std::lock_guard lock{mutex_};
    idle_.push_back(std::move(connection));
  }
  cv_.notify_one();
}

void PgPool::discard() {
  {
    std::lock_guard lock{mutex_};
    if (created_ > 0) --created_;
  }
  cv_.notify_one();
}

}  // namespace p2p::adapters::storage
