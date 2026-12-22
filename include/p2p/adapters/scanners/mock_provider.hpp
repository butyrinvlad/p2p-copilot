#pragma once

#include <cstddef>
#include <cstdint>
#include <string>
#include <string_view>

#include "p2p/domain/ports/provider.hpp"

namespace p2p::adapters::scanners {

struct MockProviderOptions {
  std::string platform_code{"mock"};
  std::uint64_t seed{42};

  // Нечётное количество допустимо: стороны чередуются, последняя ставка может
  // остаться без пары — это нормально для снимка.
  std::size_t offer_count{12};
};

// Детерминированный генератор ставок (ADR-006: MVP без реальных API).
// Одинаковый seed и запрос всегда дают одинаковый снимок — на этом держатся
// воспроизводимые тесты и golden-таблицы.
class MockProvider final : public domain::IProvider {
 public:
  explicit MockProvider(MockProviderOptions options = {});

  [[nodiscard]] std::string_view code() const noexcept override;

  [[nodiscard]] domain::ProviderSnapshot fetch(const domain::OfferQuery& query) override;

 private:
  MockProviderOptions options_;
};

}  // namespace p2p::adapters::scanners
