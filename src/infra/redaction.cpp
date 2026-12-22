#include "p2p/infra/redaction.hpp"

#include <algorithm>
#include <utility>

namespace p2p::infra {
namespace {

// Слишком короткие строки не редактируем: иначе маска съест обычный текст.
constexpr std::size_t kMinSecretLength = 6;

void replace_all(std::string& text, std::string_view needle, std::string_view replacement) {
  std::size_t pos = 0;
  while ((pos = text.find(needle, pos)) != std::string::npos) {
    text.replace(pos, needle.size(), replacement);
    pos += replacement.size();
  }
}

}  // namespace

void RedactionRegistry::add(std::string secret) {
  if (secret.size() < kMinSecretLength) return;

  std::lock_guard lock{mutex_};
  if (std::find(secrets_.begin(), secrets_.end(), secret) != secrets_.end()) return;

  secrets_.push_back(std::move(secret));
  // Длинные секреты редактируем первыми, чтобы префикс не портил совпадение.
  std::sort(secrets_.begin(), secrets_.end(),
            [](const std::string& lhs, const std::string& rhs) { return lhs.size() > rhs.size(); });
}

std::string RedactionRegistry::redact(std::string_view text) const {
  std::string result{text};

  std::lock_guard lock{mutex_};
  for (const auto& secret : secrets_) {
    replace_all(result, secret, kMask);
  }
  return result;
}

std::size_t RedactionRegistry::size() const {
  std::lock_guard lock{mutex_};
  return secrets_.size();
}

std::string extract_url_password(std::string_view url) {
  const auto scheme_end = url.find("://");
  if (scheme_end == std::string_view::npos) return {};

  const auto authority_begin = scheme_end + 3;
  const auto authority_end = url.find_first_of("/?#", authority_begin);
  const auto authority = url.substr(
      authority_begin, authority_end == std::string_view::npos ? std::string_view::npos
                                                              : authority_end - authority_begin);

  const auto at = authority.rfind('@');
  if (at == std::string_view::npos) return {};

  const auto userinfo = authority.substr(0, at);
  const auto colon = userinfo.find(':');
  if (colon == std::string_view::npos) return {};

  const auto password = userinfo.substr(colon + 1);
  return std::string{password};
}

}  // namespace p2p::infra
