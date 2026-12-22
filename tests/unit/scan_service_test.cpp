#include <gtest/gtest.h>

#include <cstddef>
#include <string>
#include <vector>

#include "p2p/adapters/scanners/mock_provider.hpp"
#include "p2p/app/scan_service.hpp"
#include "support/fakes.hpp"

namespace {

using p2p::adapters::scanners::MockProvider;
using p2p::adapters::scanners::MockProviderOptions;
using p2p::app::ScanFilters;
using p2p::app::ScanService;
using p2p::app::ScanSettings;
using p2p::app::ScanStatus;
using p2p::domain::OfferQuery;

struct ScanFixture {
  MockProvider provider{MockProviderOptions{"mock", 42, 12}};
  p2p::test::FakeOfferRepository offers;
  ScanSettings settings;

  [[nodiscard]] ScanService service(bool enabled) { return ScanService{provider, offers, enabled, settings}; }
};

}  // namespace

TEST(ScanService, DisabledProviderIsNotAnEmptyMarket) {
  ScanFixture fixture;
  auto service = fixture.service(false);

  const auto result = service.scan(OfferQuery{}, ScanFilters{});

  EXPECT_TRUE(result.status == ScanStatus::provider_disabled);
  EXPECT_TRUE(result.candidates.empty());
  EXPECT_TRUE(fixture.offers.snapshots.empty());
}

TEST(ScanService, ProducesCandidatesAndStoresSnapshot) {
  ScanFixture fixture;
  auto service = fixture.service(true);

  const auto result = service.scan(OfferQuery{}, ScanFilters{});

  EXPECT_TRUE(result.status == ScanStatus::ok);
  EXPECT_FALSE(result.candidates.empty());
  EXPECT_EQ(fixture.offers.snapshots.size(), 1u);

  for (const auto& candidate : result.candidates) {
    EXPECT_TRUE(candidate.buy.side == p2p::domain::OfferSide::buy);
    EXPECT_TRUE(candidate.sell.side == p2p::domain::OfferSide::sell);
    EXPECT_TRUE(candidate.buy.price < candidate.sell.price);
    EXPECT_FALSE(candidate.volume.is_zero());
  }
}

TEST(ScanService, CandidatesAreSortedByNetProfitDescending) {
  ScanFixture fixture;
  auto service = fixture.service(true);

  const auto result = service.scan(OfferQuery{}, ScanFilters{});
  ASSERT_GE(result.candidates.size(), 2u);

  for (std::size_t index = 1; index < result.candidates.size(); ++index) {
    EXPECT_TRUE(result.candidates[index - 1].profit.net_profit >=
                result.candidates[index].profit.net_profit);
  }
}

TEST(ScanService, LimitIsRespected) {
  ScanFixture fixture;
  fixture.settings.limit = 2;
  auto service = fixture.service(true);

  const auto result = service.scan(OfferQuery{}, ScanFilters{});

  EXPECT_LE(result.candidates.size(), 2u);
}

TEST(ScanService, PaymentMethodFilterIsApplied) {
  ScanFixture fixture;
  auto service = fixture.service(true);

  ScanFilters filters;
  filters.payment_method = "sber";

  const auto result = service.scan(OfferQuery{}, filters);
  ASSERT_FALSE(result.candidates.empty());

  for (const auto& candidate : result.candidates) {
    EXPECT_EQ(candidate.buy.payment_method, "sber");
    EXPECT_EQ(candidate.sell.payment_method, "sber");
  }
}

TEST(ScanService, UnknownPaymentMethodGivesNoData) {
  ScanFixture fixture;
  auto service = fixture.service(true);

  ScanFilters filters;
  filters.payment_method = "no-such-method";

  const auto result = service.scan(OfferQuery{}, filters);

  EXPECT_TRUE(result.status == ScanStatus::no_data);
  EXPECT_TRUE(result.candidates.empty());
}

TEST(ScanService, UnsupportedPairGivesNoData) {
  ScanFixture fixture;
  auto service = fixture.service(true);

  OfferQuery query;
  query.fiat = "USD";

  const auto result = service.scan(query, ScanFilters{});

  EXPECT_TRUE(result.status == ScanStatus::no_data);
}

TEST(ScanService, DesiredVolumeIsClampedIntoLimits) {
  ScanFixture fixture;
  fixture.settings.desired_volume = p2p::domain::Usdt::from_units(100000);  // больше любого max
  auto service = fixture.service(true);

  const auto result = service.scan(OfferQuery{}, ScanFilters{});
  ASSERT_FALSE(result.candidates.empty());

  for (const auto& candidate : result.candidates) {
    EXPECT_TRUE(candidate.volume <= candidate.buy.limits.available);
    EXPECT_TRUE(candidate.volume <= candidate.sell.limits.available);
  }
}

TEST(ScanService, PersistedOffersCarryIdsForDrillDown) {
  ScanFixture fixture;
  auto service = fixture.service(true);

  const auto result = service.scan(OfferQuery{}, ScanFilters{});
  ASSERT_EQ(result.status, ScanStatus::ok);
  ASSERT_FALSE(result.candidates.empty());

  for (const auto& candidate : result.candidates) {
    // Без id кнопка /spread не сможет сослаться на ставку.
    EXPECT_GT(candidate.buy.id, 0);
    EXPECT_GT(candidate.sell.id, 0);
    EXPECT_GT(candidate.buy.snapshot_id, 0);
    EXPECT_EQ(candidate.buy.snapshot_id, candidate.sell.snapshot_id);
  }
}

TEST(ScanService, ReportsPaymentMethodsFromWholeSnapshot) {
  ScanFixture fixture;
  auto service = fixture.service(true);

  ScanFilters filters;
  filters.payment_method = "sber";
  const auto result = service.scan(OfferQuery{}, filters);

  ASSERT_EQ(result.status, ScanStatus::ok);

  // Несмотря на фильтр, список способов оплаты строится по всему снимку.
  const std::vector<std::string> expected{"sber", "sbp", "tinkoff"};
  EXPECT_EQ(result.payment_methods, expected);
}
