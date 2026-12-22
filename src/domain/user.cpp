#include "p2p/domain/user.hpp"

namespace p2p::domain {

std::string_view to_string(UserRole role) noexcept {
  switch (role) {
    case UserRole::user:
      return "user";
    case UserRole::moderator:
      return "moderator";
    case UserRole::admin:
      return "admin";
  }
  return "user";
}

std::string_view to_string(UserStatus status) noexcept {
  switch (status) {
    case UserStatus::pending_consent:
      return "pending_consent";
    case UserStatus::active:
      return "active";
    case UserStatus::blocked:
      return "blocked";
    case UserStatus::gone:
      return "gone";
  }
  return "pending_consent";
}

std::optional<UserRole> user_role_from_string(std::string_view value) noexcept {
  if (value == "user") return UserRole::user;
  if (value == "moderator") return UserRole::moderator;
  if (value == "admin") return UserRole::admin;
  return std::nullopt;
}

std::optional<UserStatus> user_status_from_string(std::string_view value) noexcept {
  if (value == "pending_consent") return UserStatus::pending_consent;
  if (value == "active") return UserStatus::active;
  if (value == "blocked") return UserStatus::blocked;
  if (value == "gone") return UserStatus::gone;
  return std::nullopt;
}

}  // namespace p2p::domain
