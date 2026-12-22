#include "p2p/infra/app_services.hpp"

#include <stdexcept>
#include <utility>

#include "p2p/infra/logging.hpp"
#include "p2p/infra/sha256.hpp"

namespace p2p::infra {
namespace {

std::string as_string(std::string_view value) { return std::string{value}; }

}  // namespace

MemoryUpdateDedup::MemoryUpdateDedup(std::size_t capacity, std::chrono::seconds ttl)
    : capacity_(capacity == 0 ? 1 : capacity), ttl_(ttl) {}

bool MemoryUpdateDedup::first_seen(std::int64_t update_id) {
  const auto now = std::chrono::steady_clock::now();

  std::lock_guard lock{mutex_};

  evict_expired(now);

  if (seen_.find(update_id) != seen_.end()) return false;

  if (seen_.size() >= capacity_ && !order_.empty()) {
    // Вытесняем самый старый по времени вставки.
    const auto oldest = order_.front().update_id;
    order_.pop_front();
    seen_.erase(oldest);
  }

  seen_.emplace(update_id, now + ttl_);
  order_.push_back(Entry{update_id, now + ttl_});
  return true;
}

void MemoryUpdateDedup::evict_expired(std::chrono::steady_clock::time_point now) {
  while (!order_.empty() && order_.front().expires_at <= now) {
    const auto expired = order_.front().update_id;
    order_.pop_front();
    seen_.erase(expired);
  }
}

std::string Sha256Hasher::sha256(std::string_view data) { return sha256_hex(data); }

void SpdlogLogSink::info(std::string_view message) { LOG_INFO("{}", as_string(message)); }

void SpdlogLogSink::warn(std::string_view message) { LOG_WARN("{}", as_string(message)); }

}  // namespace p2p::infra
