#pragma once

#include <string>
#include <string_view>
#include <vector>

#include "p2p/domain/offer.hpp"

namespace p2p::domain {

struct OfferQuery {
  std::string asset{"USDT"};
  std::string fiat{"RUB"};
  std::string platform_code;  // пусто — все площадки
};

struct ProviderSnapshot {
  std::string provider_code;
  std::string asset{"USDT"};
  std::string fiat{"RUB"};
  std::vector<P2POffer> offers;
};

// Порт источника ставок. Реализации живут в adapters/scanners;
// домен про сети и площадки не знает.
class IProvider {
 public:
  virtual ~IProvider() = default;

  [[nodiscard]] virtual std::string_view code() const noexcept = 0;

  // Снимок рынка по запросу. Пустой список — валидный ответ (нет данных/не та пара).
  [[nodiscard]] virtual ProviderSnapshot fetch(const OfferQuery& query) = 0;
};

}  // namespace p2p::domain
