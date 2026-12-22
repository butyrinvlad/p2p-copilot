#include <gtest/gtest.h>

#include <type_traits>

#include "p2p/domain/money.hpp"

namespace {

using namespace p2p::domain;

}  // namespace

TEST(Money, ParsesAndFormats) {
  EXPECT_EQ(Rub::parse("90.18").to_string(8), "90.18000000");
  EXPECT_EQ(Rub::parse("-1.5").to_string(2), "-1.50");
  EXPECT_EQ(Rub::parse("0.00000001").minor(), 1);
  EXPECT_EQ(Rub::parse(" 12 ").to_string(2), "12.00");
  EXPECT_EQ(Rub::parse("+3.5").to_string(8), "3.50000000");
  EXPECT_EQ(Usdt::from_units(1000).to_string(8), "1000.00000000");
  EXPECT_EQ(Rub::from_minor(1).to_string(8), "0.00000001");
  EXPECT_EQ(Rub::parse("999999999999.99999999").minor(), detail::kMaxMinor);
}

TEST(Money, FormatsHalfEvenAtBoundary) {
  EXPECT_EQ(Rub::parse("0.125").to_string(2), "0.12");
  EXPECT_EQ(Rub::parse("0.135").to_string(2), "0.14");
  EXPECT_EQ(Rub::parse("-0.125").to_string(2), "-0.12");
  EXPECT_EQ(Rub::parse("0.005").to_string(2), "0.00");
}

TEST(Money, RejectsBadInput) {
  EXPECT_THROW((void)Rub::parse(""), NumericError);
  EXPECT_THROW((void)Rub::parse("abc"), NumericError);
  EXPECT_THROW((void)Rub::parse("12,5"), NumericError);
  EXPECT_THROW((void)Rub::parse("1.123456789"), NumericError);
  EXPECT_THROW((void)Rub::parse("1000000000000"), NumericError);
  EXPECT_THROW((void)Rub::parse("999999999999.999999999"), NumericError);
}

TEST(Money, ArithmeticAndOverflow) {
  EXPECT_EQ(Rub::parse("10") + Rub::parse("2.5"), Rub::parse("12.5"));
  EXPECT_EQ(Rub::parse("10") - Rub::parse("12.5"), Rub::parse("-2.5"));
  EXPECT_EQ(-Rub::parse("1.5"), Rub::parse("-1.5"));
  EXPECT_EQ(Rub::parse("1.5") * 3, Rub::parse("4.5"));
  EXPECT_EQ(Rub::parse("0.1") < Rub::parse("0.2"), true);

  const auto max = Rub::from_minor(detail::kMaxMinor);
  EXPECT_EQ(max.minor(), detail::kMaxMinor);
  EXPECT_THROW((void)(max + Rub::parse("0.00000001")), NumericError);
  EXPECT_THROW((void)(-max - Rub::parse("0.00000001")), NumericError);
  EXPECT_THROW((void)(max * 2), NumericError);
}

TEST(Money, DivideUsesExplicitRounding) {
  const auto ten_minor = Rub::from_minor(10);

  EXPECT_EQ(divide(ten_minor, 4, Rounding::half_even).minor(), 2);   // 2.5 -> 2 (чётное)
  EXPECT_EQ(divide(Rub::from_minor(6), 4, Rounding::half_even).minor(), 2);  // 1.5 -> 2
  EXPECT_EQ(divide(ten_minor, 4, Rounding::up).minor(), 3);
  EXPECT_EQ(divide(ten_minor, 4, Rounding::toward_zero).minor(), 2);
  EXPECT_EQ(divide(Rub::from_minor(-10), 4, Rounding::up).minor(), -2);
  EXPECT_EQ(divide(Rub::from_minor(-10), 4, Rounding::down).minor(), -3);
  EXPECT_EQ(divide(Rub::from_minor(-10), 4, Rounding::half_even).minor(), -2);
  EXPECT_THROW((void)divide(ten_minor, 0, Rounding::half_even), NumericError);
}

TEST(Money, PriceTimesQuantity) {
  EXPECT_EQ(price_for_quantity(Rub::parse("90"), Usdt::from_units(1000), Rounding::half_even)
                .to_string(8),
            "90000.00000000");

  // Ничья ровно 0.5 минорной единицы: half_even -> 0, up -> 1.
  const auto half_unit = Usdt::from_minor(50'000'000);
  EXPECT_EQ(price_for_quantity(Rub::from_minor(1), half_unit, Rounding::half_even).minor(), 0);
  EXPECT_EQ(price_for_quantity(Rub::from_minor(1), half_unit, Rounding::up).minor(), 1);
}

TEST(Money, CurrenciesAreDistinctTypes) {
  static_assert(!std::is_same_v<Rub, Usdt>);
  static_assert(!std::is_same_v<Usdt, Usdc>);
  static_assert(std::is_same_v<decltype(Rub{} + Rub{}), Rub>);
}

TEST(Money, ToStringRejectsInvalidDecimals) {
  EXPECT_THROW((void)Rub::parse("1").to_string(9), NumericError);
  EXPECT_THROW((void)Rub::parse("1").to_string(-1), NumericError);
}
