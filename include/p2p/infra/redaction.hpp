#pragma once

#include <cstddef>
#include <mutex>
#include <string>
#include <string_view>
#include <vector>

namespace p2p::infra {

// Реестр секретов, которые нельзя выпускать в лог (ADR-002).
// Хранит значения и их производные (например, пароль из DSN) и вырезает их из строки.
class RedactionRegistry {
 public:
  static constexpr std::string_view kMask = "***";

  void add(std::string secret);

  [[nodiscard]] std::string redact(std::string_view text) const;

  [[nodiscard]] std::size_t size() const;

 private:
  mutable std::mutex mutex_;
  std::vector<std::string> secrets_;
};

// Достаёт пароль из URL вида scheme://user:password@host:port/db.
// Возвращает пустую строку, если пароля в URL нет.
[[nodiscard]] std::string extract_url_password(std::string_view url);

}  // namespace p2p::infra
