#pragma once

#include <cstddef>
#include <cstdint>
#include <optional>
#include <vector>

#include "p2p/domain/alert.hpp"

namespace p2p::domain {

class IAlertRepository {
 public:
  virtual ~IAlertRepository() = default;

  // Возвращает id созданной записи.
  virtual std::int64_t add(const Alert& alert) = 0;

  // Правила пользователя, новые сверху (created_at DESC, id DESC).
  [[nodiscard]] virtual std::vector<Alert> list_by_user(std::int64_t user_id) = 0;

  // Включённые правила активных пользователей + tg_user_id (JOIN users).
  [[nodiscard]] virtual std::vector<EnabledAlert> list_enabled() = 0;

  // enabled = false для всех правил пользователя (alert_id == nullopt) или одного.
  // Возвращает число реально выключенных правил (уже выключенные не считаются).
  virtual std::size_t disable(std::int64_t user_id, std::optional<std::int64_t> alert_id) = 0;

  // Удалить одно правило пользователя; false — не найдено / чужое.
  virtual bool remove(std::int64_t user_id, std::int64_t alert_id) = 0;
};

}  // namespace p2p::domain
