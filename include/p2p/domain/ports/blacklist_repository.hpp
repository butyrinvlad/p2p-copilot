#pragma once

#include <cstdint>
#include <optional>
#include <string>
#include <vector>

#include "p2p/domain/blacklist.hpp"

namespace p2p::domain {

// Результат remove: not_owned отличается от not_found, чтобы сервис мог
// вернуть пользователю разные статусы (forbidden vs not_found).
enum class RemoveOutcome { removed, not_found, not_owned };

class IBlacklistRepository {
 public:
  virtual ~IBlacklistRepository() = default;

  // Возвращает id созданной записи; nullopt при нарушении
  // UNIQUE (type, value_hash, added_by).
  virtual std::optional<std::int64_t> add(const BlacklistEntry& entry) = 0;

  // Физически удаляет только свою запись.
  [[nodiscard]] virtual RemoveOutcome remove(std::int64_t entry_id, std::int64_t user_id) = 0;

  [[nodiscard]] virtual std::vector<BlacklistEntry> list_by_user(std::int64_t user_id) = 0;
  [[nodiscard]] virtual std::vector<BlacklistEntry> list_pending() = 0;

  // Меняет статус, moderated_by и moderated_at (в БД — now()).
  // false, если записи с таким id нет.
  virtual bool moderate(std::int64_t entry_id, std::int64_t moderator_id,
                        BlacklistStatus new_status) = 0;

  // Глобальный факт (ADR-014 §5.3): есть approved-запись с этим value_hash.
  [[nodiscard]] virtual bool is_approved(const std::string& value_hash) = 0;
};

}  // namespace p2p::domain
