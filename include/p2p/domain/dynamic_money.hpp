#pragma once

#include <cstdint>
#include <string>
#include <string_view>

#include "p2p/domain/money.hpp"

namespace p2p::domain {

// Деньги с валютой, известной только в рантайме (журнал сделок).
// Масштаб и диапазон те же, что у Money<Currency>: numeric(20,8) в БД.
// Валюта нормализуется в верхний регистр при создании.
class DynamicMoney {
 public:
  DynamicMoney() = default;

  [[nodiscard]] static DynamicMoney from_minor(Wide minor, std::string currency);
  [[nodiscard]] static DynamicMoney from_units(std::string_view units, std::string currency);
  [[nodiscard]] static DynamicMoney parse(std::string_view amount, std::string_view currency);

  [[nodiscard]] const std::string& currency() const noexcept { return currency_; }
  [[nodiscard]] Wide minor() const noexcept { return minor_; }
  [[nodiscard]] bool is_zero() const noexcept { return minor_ == 0; }
  [[nodiscard]] bool is_negative() const noexcept { return minor_ < 0; }

  [[nodiscard]] std::string to_string(int decimals = 8) const;

  [[nodiscard]] DynamicMoney operator+(const DynamicMoney& rhs) const;
  [[nodiscard]] DynamicMoney operator-(const DynamicMoney& rhs) const;
  [[nodiscard]] DynamicMoney operator-() const;

  [[nodiscard]] bool operator==(const DynamicMoney& rhs) const noexcept;

  DynamicMoney& operator+=(const DynamicMoney& rhs);
  DynamicMoney& operator-=(const DynamicMoney& rhs);

 private:
  Wide minor_{0};
  std::string currency_;  // upper-case, non-empty у валидного значения
};

// Цена за единицу × количество. Валюта результата — валюта цены; количество
// может быть в другой валюте (актив). Округление задаётся явно.
[[nodiscard]] DynamicMoney price_for_quantity(const DynamicMoney& price,
                                              const DynamicMoney& quantity,
                                              Rounding mode);

}  // namespace p2p::domain
