#include "p2p/app/blacklist_service.hpp"

#include <utility>

#include "p2p/app/callbacks.hpp"

namespace p2p::app {
using namespace p2p::domain;

namespace {

bool is_moderator(const User& user) {
  return user.role == UserRole::moderator || user.role == UserRole::admin;
}

}  // namespace

BlacklistService::BlacklistService(IBlacklistRepository& blacklist,
                                   IConsentRepository& consents,
                                   IUserRepository& users,
                                   IHasher& hasher,
                                   std::string disclaimer_sha256)
    : blacklist_(blacklist),
      consents_(consents),
      users_(users),
      hasher_(hasher),
      disclaimer_sha256_(std::move(disclaimer_sha256)) {}

BlacklistActionResult BlacklistService::add(const ExternalUserId& actor,
                                            std::string_view code,
                                            std::optional<std::string> reason) {
  // Код способа оплаты — часть контракта callback_data: тот же [a-z0-9_]{1,16}.
  if (!is_valid_payment_code(code)) {
    return {BlacklistResultStatus::invalid, std::nullopt};
  }

  const auto user = users_.find_by_external_id(actor);
  if (!user) return {BlacklistResultStatus::consent_required, std::nullopt};
  if (!consents_.has_consent(actor, ConsentDocument::risk_disclaimer, disclaimer_sha256_)) {
    return {BlacklistResultStatus::consent_required, std::nullopt};
  }

  BlacklistEntry entry;
  entry.type = BlacklistType::payment_method;
  entry.value_hash = hasher_.sha256(code);
  entry.reason = std::move(reason);
  entry.status = BlacklistStatus::pending;
  entry.added_by = user->id;

  const auto id = blacklist_.add(entry);
  if (!id) return {BlacklistResultStatus::already_exists, std::nullopt};
  return {BlacklistResultStatus::ok, id};
}

BlacklistActionResult BlacklistService::remove(const ExternalUserId& actor,
                                               std::int64_t entry_id) {
  const auto user = users_.find_by_external_id(actor);
  if (!user) return {BlacklistResultStatus::forbidden, std::nullopt};
  if (!consents_.has_consent(actor, ConsentDocument::risk_disclaimer, disclaimer_sha256_)) {
    return {BlacklistResultStatus::consent_required, std::nullopt};
  }

  switch (blacklist_.remove(entry_id, user->id)) {
    case RemoveOutcome::removed:
      return {BlacklistResultStatus::ok, std::optional<std::int64_t>{entry_id}};
    case RemoveOutcome::not_found:
      return {BlacklistResultStatus::not_found, std::nullopt};
    case RemoveOutcome::not_owned:
      return {BlacklistResultStatus::forbidden, std::nullopt};
  }
  return {BlacklistResultStatus::not_found, std::nullopt};
}

BlacklistListResult BlacklistService::list(const ExternalUserId& actor) {
  const auto user = users_.find_by_external_id(actor);
  if (!user) return {BlacklistResultStatus::forbidden, {}};
  return {BlacklistResultStatus::ok, blacklist_.list_by_user(user->id)};
}

BlacklistListResult BlacklistService::list_pending(const ExternalUserId& actor) {
  const auto user = users_.find_by_external_id(actor);
  if (!user || !is_moderator(*user)) return {BlacklistResultStatus::forbidden, {}};
  return {BlacklistResultStatus::ok, blacklist_.list_pending()};
}

BlacklistActionResult BlacklistService::approve(const ExternalUserId& actor,
                                                std::int64_t entry_id) {
  const auto user = users_.find_by_external_id(actor);
  if (!user || !is_moderator(*user)) return {BlacklistResultStatus::forbidden, std::nullopt};
  if (!blacklist_.moderate(entry_id, user->id, BlacklistStatus::approved)) {
    return {BlacklistResultStatus::not_found, std::nullopt};
  }
  return {BlacklistResultStatus::ok, std::optional<std::int64_t>{entry_id}};
}

BlacklistActionResult BlacklistService::reject(const ExternalUserId& actor,
                                               std::int64_t entry_id) {
  const auto user = users_.find_by_external_id(actor);
  if (!user || !is_moderator(*user)) return {BlacklistResultStatus::forbidden, std::nullopt};
  if (!blacklist_.moderate(entry_id, user->id, BlacklistStatus::rejected)) {
    return {BlacklistResultStatus::not_found, std::nullopt};
  }
  return {BlacklistResultStatus::ok, std::optional<std::int64_t>{entry_id}};
}

}  // namespace p2p::app
