#include <gtest/gtest.h>

#include "p2p/domain/percent.hpp"

namespace {

using namespace p2p::domain;

}  // namespace

TEST(Percent, ParsesPercent) {
  EXPECT_EQ(Percent::from_percent("0.15").micro(), 150'000);
  EXPECT_EQ(Percent::from_percent("9.79").micro(), 9'790'000);
  EXPECT_EQ(Percent::from_percent("50").micro(), 50'000'000);
  EXPECT_EQ(Percent::from_percent("0.000001").micro(), 1);
  EXPECT_EQ(Percent::from_percent("-0.1").micro(), -100'000);
}

TEST(Percent, ConvertsBasisPoints) {
  EXPECT_EQ(Percent::from_bps(10).micro(), 100'000);  // 10 bp = 0.1%
  EXPECT_EQ(Percent::from_bps(1).micro(), 10'000);    // 1 bp = 0.01%
  EXPECT_EQ(Percent::from_bps(150).to_string(2), "1.50");
  EXPECT_THROW((void)Percent::from_bps(1'000'000'000), NumericError);
}

TEST(Percent, Formats) {
  EXPECT_EQ(Percent::from_micro(3'333'333).to_string(6), "3.333333");
  EXPECT_EQ(Percent::from_micro(-40'000'000).to_string(6), "-40.000000");
  EXPECT_EQ(Percent::from_micro(9'790'000).to_string(2), "9.79");
  EXPECT_EQ(Percent::from_micro(1).to_string(6), "0.000001");
  EXPECT_EQ(Percent::from_micro(0).to_string(4), "0.0000");
}

TEST(Percent, RejectsBadInput) {
  EXPECT_THROW((void)Percent::from_percent(""), NumericError);
  EXPECT_THROW((void)Percent::from_percent("abc"), NumericError);
  EXPECT_THROW((void)Percent::from_percent("1.1234567"), NumericError);
  EXPECT_THROW((void)Percent::from_percent("10000000"), NumericError);
}

TEST(Percent, ApplyHonoursRoundingMode) {
  const auto one_minor = Rub::from_minor(1);
  const auto half = Percent::from_percent("50");

  EXPECT_EQ(apply_percent(one_minor, half, Rounding::up).minor(), 1);         // 0.5 -> 1
  EXPECT_EQ(apply_percent(one_minor, half, Rounding::half_even).minor(), 0);  // 0.5 -> 0
  EXPECT_EQ(apply_percent(Rub::from_minor(3), half, Rounding::half_even).minor(), 2);  // 1.5 -> 2
  EXPECT_EQ(apply_percent(Rub{}, half, Rounding::up).minor(), 0);
  EXPECT_EQ(apply_percent(Rub::parse("90000"), Percent::from_percent("0.1"), Rounding::up)
                .to_string(8),
            "90.00000000");
}

TEST(Percent, Arithmetic) {
  EXPECT_EQ((Percent::from_percent("1.5") + Percent::from_percent("0.25")).micro(), 1'750'000);
  EXPECT_EQ((Percent::from_percent("1.5") - Percent::from_percent("2")).micro(), -500'000);
  EXPECT_EQ((-Percent::from_percent("0.1")).micro(), -100'000);
  EXPECT_TRUE(Percent::from_micro(0).is_zero());
}
