#pragma once

#include <optional>
#include <string>
#include <string_view>

#include "p2p/domain/consent.hpp"
#include "p2p/domain/ids.hpp"
#include "p2p/domain/user.hpp"

namespace p2p::domain {

class IUserRepository {
 public:
  virtual ~IUserRepository() = default;

  // Только чтение. До согласия пользователь в БД не создаётся.
  [[nodiscard]] virtual std::optional<User> find_by_external_id(ExternalUserId external_id) = 0;
};

class IConsentRepository {
 public:
  virtual ~IConsentRepository() = default;

  // Согласие проверяется по тексту документа (sha256), а не по номеру версии:
  // номер — метаданные, текст — то, с чем человек реально согласился.
  [[nodiscard]] virtual bool has_consent(ExternalUserId external_id, ConsentDocument document,
                                         std::string_view document_sha256) = 0;

  // Идемпотентно: создаёт/обновляет пользователя и пишет факт согласия в одной транзакции.
  // Повторный вызов для той же (пользователь, документ, текст) не создаёт дубль.
  virtual void grant(ExternalUserId external_id, const std::optional<std::string>& username,
                     ConsentDocument document, const ConsentVersion& consent_version) = 0;
};

}  // namespace p2p::domain
