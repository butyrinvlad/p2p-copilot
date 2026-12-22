#include <gtest/gtest.h>

#include <stdexcept>

#include "p2p/domain/volume.hpp"

namespace {

using namespace p2p::domain;

P2POffer make_offer(OfferSide side, const char* price, const char* min_amount, const char* max_amount,
                    const char* available) {
  P2POffer offer;
  offer.side = side;
  offer.price = Rub::parse(price);
  offer.limits.min_amount = Rub::parse(min_amount);
  offer.limits.max_amount = Rub::parse(max_amount);
  offer.limits.available = Usdt::parse(available);
  return offer;
}

P2POffer buy_offer() { return make_offer(OfferSide::buy, "90", "9000", "900000", "5000"); }
P2POffer sell_offer() { return make_offer(OfferSide::sell, "92", "9200", "920000", "4000"); }

}  // namespace

TEST(Volume, AssetForFiatConvertsWithExplicitRounding) {
  // 9000 RUB / 90 RUB = 100 USDT
  EXPECT_EQ(asset_for_fiat(Rub::parse("9000"), Rub::parse("90"), Rounding::down).to_string(8),
            "100.00000000");

  // 1 RUB / 3 RUB = 0.333...: down -> 0.33333333, up -> 0.33333334
  EXPECT_EQ(asset_for_fiat(Rub::parse("1"), Rub::parse("3"), Rounding::down).to_string(8),
            "0.33333333");
  EXPECT_EQ(asset_for_fiat(Rub::parse("1"), Rub::parse("3"), Rounding::up).to_string(8),
            "0.33333334");

  EXPECT_THROW((void)asset_for_fiat(Rub::parse("1"), Rub{}, Rounding::down), std::invalid_argument);
}

TEST(Volume, DesiredWithinAllLimits) {
  const auto volume = feasible_volume(buy_offer(), sell_offer(), Usdt::from_units(1000));
  EXPECT_EQ(volume.to_string(8), "1000.00000000");
}

TEST(Volume, BelowMinLimitGivesZero) {
  // min buy = 9000 / 90 = 100 USDT, min sell = 9200 / 92 = 100 USDT
  EXPECT_TRUE(feasible_volume(buy_offer(), sell_offer(), Usdt::from_units(10)).is_zero());
}

TEST(Volume, AboveMaxLimitIsClampedToMax) {
  // max buy = 900000 / 90 = 10000 USDT, max sell = 920000 / 92 = 10000 USDT.
  // Доступный объём поднят выше 10000, чтобы проверялся именно лимит max_amount.
  auto buy = buy_offer();
  auto sell = sell_offer();
  buy.limits.available = Usdt::from_units(50000);
  sell.limits.available = Usdt::from_units(50000);

  const auto volume = feasible_volume(buy, sell, Usdt::from_units(50000));
  EXPECT_EQ(volume.to_string(8), "10000.00000000");
}

TEST(Volume, AvailableCapsTheVolume) {
  auto buy = buy_offer();
  buy.limits.available = Usdt::from_units(300);

  const auto volume = feasible_volume(buy, sell_offer(), Usdt::from_units(1000));
  EXPECT_EQ(volume.to_string(8), "300.00000000");
}

TEST(Volume, MinEqualsMaxGivesSinglePoint) {
  auto buy = make_offer(OfferSide::buy, "90", "9000", "9000", "5000");
  auto sell = make_offer(OfferSide::sell, "92", "9200", "9200", "4000");

  const auto volume = feasible_volume(buy, sell, Usdt::from_units(1000));
  EXPECT_EQ(volume.to_string(8), "100.00000000");
}

TEST(Volume, ZeroDesiredGivesZero) {
  EXPECT_TRUE(feasible_volume(buy_offer(), sell_offer(), Usdt{}).is_zero());
}

TEST(Volume, InsufficientAvailabilityBelowMinGivesZero) {
  auto buy = buy_offer();
  buy.limits.available = Usdt::from_units(50);  // меньше минимума 100 USDT

  EXPECT_TRUE(feasible_volume(buy, sell_offer(), Usdt::from_units(1000)).is_zero());
}

TEST(Volume, NegativeDesiredIsRejected) {
  EXPECT_THROW((void)feasible_volume(buy_offer(), sell_offer(), Usdt::from_units(-1)),
               std::invalid_argument);
}
