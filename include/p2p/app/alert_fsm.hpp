#pragma once

#include <chrono>
#include <cstdint>
#include <functional>
#include <mutex>
#include <optional>
#include <string>
#include <unordered_map>
#include <utility>
#include <vector>

#include "p2p/domain/dynamic_money.hpp"
#include "p2p/domain/ids.hpp"

namespace p2p::app {

enum class AlertStep {
  idle,
  min_net_profit,
  max_risk,
  assets,
  fiats,
  payment_methods,
  quiet_hours,
  confirm,
};

struct AlertDraft {
  AlertStep step = AlertStep::idle;
  std::chrono::steady_clock::time_point started_at{};
  std::optional<domain::DynamicMoney> min_net_profit;
  std::optional<int> max_risk;
  std::vector<std::string> assets;
  std::vector<std::string> fiats;
  std::vector<std::string> payment_methods;
  std::optional<std::pair<std::string, std::string>> quiet_hours;
};

// Черновики /alerts set в памяти (по образцу JournalFsm): mutex + ленивый TTL.
class AlertFsm {
 public:
  using NowFn = std::function<std::chrono::steady_clock::time_point()>;

  explicit AlertFsm(std::chrono::minutes ttl = std::chrono::minutes{10},
                    NowFn now = [] { return std::chrono::steady_clock::now(); });

  [[nodiscard]] std::optional<AlertDraft> get(const domain::ExternalUserId& actor);
  [[nodiscard]] AlertDraft start(const domain::ExternalUserId& actor);
  [[nodiscard]] std::optional<AlertDraft> put(const domain::ExternalUserId& actor,
                                              AlertDraft draft);
  void clear(const domain::ExternalUserId& actor);

  AlertFsm(const AlertFsm&) = delete;
  AlertFsm& operator=(const AlertFsm&) = delete;

 private:
  [[nodiscard]] bool expired(const AlertDraft& draft) const;

  std::mutex mu_;
  std::unordered_map<domain::ExternalUserId, AlertDraft> drafts_;
  std::chrono::minutes ttl_;
  NowFn now_;
};

}  // namespace p2p::app
