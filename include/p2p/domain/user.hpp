#pragma once

#include <optional>
#include <string>
#include <string_view>

#include "p2p/domain/ids.hpp"

namespace p2p::domain {

enum class UserRole { user, moderator, admin };
enum class UserStatus { pending_consent, active, blocked, gone };

struct User {
  std::int64_t id{0};  // внутренний id (bigserial); 0 — сущность ещё не сохранена
  ExternalUserId external_id{0};
  std::optional<std::string> username;
  std::string locale{"ru"};
  UserRole role{UserRole::user};
  UserStatus status{UserStatus::pending_consent};
  std::optional<std::string> consent_version;
};

[[nodiscard]] std::string_view to_string(UserRole role) noexcept;
[[nodiscard]] std::string_view to_string(UserStatus status) noexcept;

[[nodiscard]] std::optional<UserRole> user_role_from_string(std::string_view value) noexcept;
[[nodiscard]] std::optional<UserStatus> user_status_from_string(std::string_view value) noexcept;

}  // namespace p2p::domain
