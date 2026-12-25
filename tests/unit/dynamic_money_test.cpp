#include <gtest/gtest.h>

#include <string>

#include "p2p/domain/dynamic_money.hpp"

namespace {

using namespace p2p::domain;

}  // namespace

TEST(DynamicMoney, DefaultIsZeroWithoutCurrency) {
  const DynamicMoney money;
  EXPECT_EQ(money.minor(), 0);
  EXPECT_TRUE(money.currency().empty());
  EXPECT_TRUE(money.is_zero());
  EXPECT_EQ(money.to_string(8), "0.00000000");
  EXPECT_EQ(DynamicMoney{}, DynamicMoney{});
  EXPECT_FALSE(DynamicMoney{} == DynamicMoney::from_minor(0, "RUB"));
}

TEST(DynamicMoney, NormalizesCurrencyToUpperCase) {
  const auto money = DynamicMoney::from_minor(12'345'678'900LL, "rub");
  EXPECT_EQ(money.currency(), "RUB");
  EXPECT_EQ(money.minor(), 12'345'678'900LL);
  EXPECT_EQ(money.to_string(8), "123.45678900");
  EXPECT_EQ(money.to_string(2), "123.46");
  EXPECT_EQ(DynamicMoney::from_minor(100, "rub"), DynamicMoney::from_minor(100, "RUB"));
}

TEST(DynamicMoney, ParsesAndFormats) {
  const auto price = DynamicMoney::parse("90.18", "rub");
  EXPECT_EQ(price.currency(), "RUB");
  EXPECT_EQ(price.minor(), 9'018'000'000LL);
  EXPECT_EQ(price.to_string(2), "90.18");

  const auto negative = DynamicMoney::parse("-1.5", "RUB");
  EXPECT_TRUE(negative.is_negative());
  EXPECT_EQ(negative.to_string(8), "-1.50000000");

  const auto from_units = DynamicMoney::from_units("12.5", "usdt");
  EXPECT_EQ(from_units.currency(), "USDT");
  EXPECT_EQ(from_units.to_string(8), "12.50000000");
}

TEST(DynamicMoney, RejectsInvalidCurrencyAndAmount) {
  EXPECT_THROW((void)DynamicMoney::from_minor(1, ""), NumericError);
  EXPECT_THROW((void)DynamicMoney::from_minor(1, "ABCDEFGHIJKLMNOPQ"), NumericError);
  EXPECT_NO_THROW((void)DynamicMoney::from_minor(1, "ABCDEFGHIJKLMNOP"));
  EXPECT_THROW((void)DynamicMoney::parse("1", ""), NumericError);
  EXPECT_THROW((void)DynamicMoney::parse("abc", "RUB"), NumericError);
  EXPECT_THROW((void)DynamicMoney::parse("1.123456789", "RUB"), NumericError);
  EXPECT_THROW((void)DynamicMoney::from_minor(detail::kMaxMinor + 1, "RUB"), NumericError);
  EXPECT_THROW((void)DynamicMoney::from_minor(-detail::kMaxMinor - 1, "RUB"), NumericError);
}

TEST(DynamicMoney, ArithmeticAndCurrencyMismatch) {
  EXPECT_EQ(DynamicMoney::parse("10", "RUB") + DynamicMoney::parse("2.5", "rub"),
            DynamicMoney::parse("12.5", "RUB"));
  EXPECT_EQ(DynamicMoney::parse("10", "RUB") - DynamicMoney::parse("12.5", "RUB"),
            DynamicMoney::parse("-2.5", "RUB"));
  EXPECT_EQ(-DynamicMoney::parse("1.5", "rub"), DynamicMoney::parse("-1.5", "RUB"));

  auto total = DynamicMoney::parse("10", "rub");
  total += DynamicMoney::parse("2.5", "RUB");
  EXPECT_EQ(total.to_string(2), "12.50");
  total -= DynamicMoney::parse("0.5", "RUB");
  EXPECT_EQ(total.to_string(2), "12.00");

  EXPECT_THROW((void)(DynamicMoney::parse("1", "RUB") + DynamicMoney::parse("1", "USDT")),
               NumericError);
  EXPECT_THROW((void)(DynamicMoney::parse("1", "RUB") - DynamicMoney::parse("1", "USDT")),
               NumericError);
  EXPECT_NE(DynamicMoney::parse("1", "RUB"), DynamicMoney::parse("1", "USDT"));
  EXPECT_NE(DynamicMoney::parse("1", "RUB"), DynamicMoney::parse("2", "RUB"));
}

TEST(DynamicMoney, AdditionAndSubtractionRespectRange) {
  const auto max = DynamicMoney::from_minor(detail::kMaxMinor, "RUB");
  const auto one = DynamicMoney::from_minor(1, "RUB");

  EXPECT_THROW((void)(max + one), NumericError);
  EXPECT_THROW((void)(max - (-DynamicMoney::from_minor(detail::kMaxMinor, "RUB"))), NumericError);

  auto acc = max;
  EXPECT_THROW(acc += one, NumericError);
}

TEST(DynamicMoney, ToStringRejectsInvalidDecimals) {
  const auto money = DynamicMoney::parse("1", "RUB");
  EXPECT_THROW((void)money.to_string(9), NumericError);
  EXPECT_THROW((void)money.to_string(-1), NumericError);
}

TEST(DynamicMoney, PriceForQuantityUsesPriceCurrencyAndExplicitRounding) {
  const auto cost = price_for_quantity(DynamicMoney::parse("90", "rub"),
                                       DynamicMoney::parse("1000", "usdt"),
                                       Rounding::half_even);
  EXPECT_EQ(cost.currency(), "RUB");
  EXPECT_EQ(cost.to_string(8), "90000.00000000");

  // 3e-8 × 0.5 = 1.5e-8 = 1.5 минорной единицы.
  const auto price = DynamicMoney::from_minor(3, "RUB");
  const auto half = DynamicMoney::from_minor(50'000'000, "USDT");

  EXPECT_EQ(price_for_quantity(price, half, Rounding::half_even).minor(), 2);
  EXPECT_EQ(price_for_quantity(price, half, Rounding::down).minor(), 1);
  EXPECT_EQ(price_for_quantity(price, half, Rounding::up).minor(), 2);
  EXPECT_EQ(price_for_quantity(price, half, Rounding::toward_zero).minor(), 1);

  const auto negative = DynamicMoney::from_minor(-3, "RUB");
  EXPECT_EQ(price_for_quantity(negative, half, Rounding::half_even).minor(), -2);
  EXPECT_EQ(price_for_quantity(negative, half, Rounding::down).minor(), -2);
  EXPECT_EQ(price_for_quantity(negative, half, Rounding::up).minor(), -1);
  EXPECT_EQ(price_for_quantity(negative, half, Rounding::toward_zero).minor(), -1);
}

TEST(DynamicMoney, PriceForQuantityRejectsOverflowAndOutOfRange) {
  const auto max = DynamicMoney::from_minor(detail::kMaxMinor, "RUB");
  const auto max_asset = DynamicMoney::from_minor(detail::kMaxMinor, "USDT");
  EXPECT_THROW((void)price_for_quantity(max, max_asset, Rounding::half_even), NumericError);

  const auto two_units = DynamicMoney::from_minor(detail::kScale * 2, "USDT");
  EXPECT_THROW((void)price_for_quantity(max, two_units, Rounding::half_even), NumericError);
}
