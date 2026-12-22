#pragma once

#include <optional>
#include <cstdint>
#include <string_view>
#include <vector>

#include "p2p/domain/offer.hpp"
#include "p2p/domain/ports/provider.hpp"

namespace p2p::domain {

class IOfferRepository {
 public:
  virtual ~IOfferRepository() = default;

  // Сохраняет снимок как историю: все ставки получают общий snapshot_id.
  // Повторное сохранение того же снимка — новая запись истории.
  //
  // Контракт: после успешного сохранения у каждой вставленной ставки заполнены
  // id и snapshot_id; ставки, не попавшие в БД (конфликт), остаются с id = 0.
  // Поэтому снимок передаётся по неконстантной ссылке, а не копируется обратно.
  virtual void save_snapshot(ProviderSnapshot& snapshot) = 0;

  // Ставки последнего снимка площадки.
  [[nodiscard]] virtual std::vector<P2POffer> latest(std::string_view platform_code) = 0;

  // Ставка по внутреннему id (для /spread: пользователь нажал кнопку из /scan).
  [[nodiscard]] virtual std::optional<P2POffer> find_by_id(std::int64_t id) = 0;

  // id последнего снимка площадки; 0 — снимков нет.
  // Нужен, чтобы отличить «ставка из текущего снимка» от устаревшей.
  [[nodiscard]] virtual std::int64_t latest_snapshot_id(std::string_view platform_code) = 0;
};

}  // namespace p2p::domain
