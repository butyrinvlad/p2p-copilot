#pragma once

#include <chrono>
#include <cstdint>
#include <functional>
#include <mutex>
#include <optional>
#include <string>
#include <unordered_map>

#include "p2p/domain/dynamic_money.hpp"
#include "p2p/domain/ids.hpp"

namespace p2p::app {

enum class JournalStep {
  idle,
  platform,
  asset,
  fiat,
  buy_price,
  sell_price,
  volume,
  fees,
  payment_method,
  notes,
  confirm,
};

struct JournalDraft {
  JournalStep step = JournalStep::idle;
  std::chrono::steady_clock::time_point started_at{};
  std::string platform_code;
  std::string asset;
  std::string fiat;
  domain::DynamicMoney buy_price;
  domain::DynamicMoney sell_price;
  domain::DynamicMoney volume;
  domain::DynamicMoney fees;
  std::optional<std::string> payment_method_code;
  std::optional<std::string> notes;
  std::optional<std::int64_t> buy_offer_id;
  std::optional<std::int64_t> sell_offer_id;
};

// Черновики /journal add в памяти. UpdateRouter вызывается из пула потоков,
// поэтому доступ к map защищён мьютексом; TTL проверяется лениво при обращении.
class JournalFsm {
 public:
  using NowFn = std::function<std::chrono::steady_clock::time_point()>;

  explicit JournalFsm(std::chrono::minutes ttl = std::chrono::minutes{10},
                      NowFn now = [] { return std::chrono::steady_clock::now(); });

  // Возвращает draft для actor, если активен и не истёк; иначе nullopt.
  [[nodiscard]] std::optional<JournalDraft> get(const domain::ExternalUserId& actor);

  // Начать новый черновик (сбрасывает старый).
  [[nodiscard]] JournalDraft start(const domain::ExternalUserId& actor);

  // Начать с предзаполненными полями (из /spread): следующий шаг — volume.
  [[nodiscard]] JournalDraft start_from_spread(const domain::ExternalUserId& actor,
                                               std::int64_t buy_offer_id,
                                               std::int64_t sell_offer_id,
                                               const JournalDraft& prefilled);

  // Обновить draft (после шага). nullopt, если черновика нет или он истёк.
  [[nodiscard]] std::optional<JournalDraft> put(const domain::ExternalUserId& actor,
                                                JournalDraft draft);

  // Удалить (после confirm/cancel).
  void clear(const domain::ExternalUserId& actor);

  JournalFsm(const JournalFsm&) = delete;
  JournalFsm& operator=(const JournalFsm&) = delete;

 private:
  [[nodiscard]] bool expired(const JournalDraft& draft) const;

  std::mutex mu_;
  std::unordered_map<domain::ExternalUserId, JournalDraft> drafts_;
  std::chrono::minutes ttl_;
  NowFn now_;
};

}  // namespace p2p::app
