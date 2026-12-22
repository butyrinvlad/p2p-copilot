#pragma once

#include <cstdint>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

#include "p2p/app/ports.hpp"
#include "p2p/domain/blacklist.hpp"
#include "p2p/domain/ids.hpp"
#include "p2p/domain/ports.hpp"
#include "p2p/domain/ports/blacklist_repository.hpp"

namespace p2p::app {

enum class BlacklistResultStatus {
  ok,
  consent_required,
  invalid,
  already_exists,
  not_found,
  forbidden,
};

struct BlacklistActionResult {
  BlacklistResultStatus status{BlacklistResultStatus::ok};
  std::optional<std::int64_t> entry_id;
};

struct BlacklistListResult {
  BlacklistResultStatus status{BlacklistResultStatus::ok};
  std::vector<domain::BlacklistEntry> entries;
};

// Чёрный список (ADR-014 §5): add/remove — write с consent-гейтом (ADR-011),
// list — read без гейта, модерация — только admin/moderator.
class BlacklistService {
 public:
  BlacklistService(domain::IBlacklistRepository& blacklist,
                   domain::IConsentRepository& consents,
                   domain::IUserRepository& users,
                   IHasher& hasher,
                   std::string disclaimer_sha256);

  BlacklistService(const BlacklistService&) = delete;
  BlacklistService& operator=(const BlacklistService&) = delete;

  [[nodiscard]] BlacklistActionResult add(const domain::ExternalUserId& actor,
                                          std::string_view code,
                                          std::optional<std::string> reason);
  [[nodiscard]] BlacklistActionResult remove(const domain::ExternalUserId& actor,
                                             std::int64_t entry_id);
  [[nodiscard]] BlacklistListResult list(const domain::ExternalUserId& actor);
  [[nodiscard]] BlacklistListResult list_pending(const domain::ExternalUserId& actor);
  [[nodiscard]] BlacklistActionResult approve(const domain::ExternalUserId& actor,
                                              std::int64_t entry_id);
  [[nodiscard]] BlacklistActionResult reject(const domain::ExternalUserId& actor,
                                             std::int64_t entry_id);

 private:
  domain::IBlacklistRepository& blacklist_;
  domain::IConsentRepository& consents_;
  domain::IUserRepository& users_;
  IHasher& hasher_;
  std::string disclaimer_sha256_;
};

}  // namespace p2p::app
