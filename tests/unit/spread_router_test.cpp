#include <gtest/gtest.h>

#include <cstdint>
#include <string>
#include <utility>

#include "p2p/adapters/scanners/mock_provider.hpp"
#include "p2p/app/callbacks.hpp"
#include "p2p/app/risk_service.hpp"
#include "p2p/app/scan_service.hpp"
#include "p2p/app/texts.hpp"
#include "p2p/app/update_router.hpp"
#include "p2p/infra/app_services.hpp"
#include "support/fakes.hpp"

namespace {

using p2p::adapters::scanners::MockProvider;
using p2p::adapters::scanners::MockProviderOptions;
using p2p::app::IncomingUpdate;
using p2p::app::ScanFilters;
using p2p::app::ScanService;
using p2p::app::ScanSettings;
using p2p::app::ScanStatus;
using p2p::app::SpreadStatus;
using p2p::app::TextKey;
using p2p::app::UpdateRouter;
using p2p::app::tr;
using p2p::domain::OfferQuery;
using p2p::domain::OfferSide;

struct SpreadFixture {
  p2p::test::FakeUserRepository users;
  p2p::test::FakeConsentRepository consents;
  p2p::test::FakeUpdateDedup dedup;
  p2p::infra::Sha256Hasher hasher;
  p2p::test::NullLogSink log;

  MockProvider provider{MockProviderOptions{"mock", 42, 12}};
  p2p::test::FakeOfferRepository offers;
  ScanSettings settings;
};

// ScanService не копируется и не перемещается; prvalue возвращается без перемещения.
ScanService make_service(SpreadFixture& fixture, bool enabled = true) {
  return ScanService{fixture.provider, fixture.offers, enabled, fixture.settings};
}

IncomingUpdate spread_update(std::int64_t update_id, std::int64_t user_id, std::int64_t buy_id,
                             std::int64_t sell_id) {
  IncomingUpdate update;
  update.update_id = update_id;
  update.chat_id = user_id;
  update.user_id = user_id;
  update.is_callback = true;
  update.callback_data = p2p::app::make_spread_callback(buy_id, sell_id);
  return update;
}

IncomingUpdate raw_callback(std::int64_t update_id, std::int64_t user_id, std::string data) {
  IncomingUpdate update;
  update.update_id = update_id;
  update.chat_id = user_id;
  update.user_id = user_id;
  update.is_callback = true;
  update.callback_data = std::move(data);
  return update;
}

p2p::domain::P2POffer make_offer(std::string external_id, OfferSide side, const char* price,
                                 const char* min_amount, const char* max_amount,
                                 const char* available) {
  p2p::domain::P2POffer offer;
  offer.external_id = std::move(external_id);
  offer.platform_code = "mock";
  offer.side = side;
  offer.price = p2p::domain::Rub::parse(price);
  offer.limits = p2p::domain::OfferLimits{p2p::domain::Rub::parse(min_amount),
                                          p2p::domain::Rub::parse(max_amount),
                                          p2p::domain::Usdt::parse(available)};
  offer.payment_method = "sber";
  offer.counterparty_rating = 90;
  offer.completed_orders = 500;
  offer.account_age_days = 400;
  return offer;
}

}  // namespace

TEST(SpreadRouter, ValidPairShowsProfitWithExplicitFees) {
  SpreadFixture fixture;
  auto service = make_service(fixture);

  const auto scan = service.scan(OfferQuery{}, ScanFilters{});
  ASSERT_EQ(scan.status, ScanStatus::ok);
  ASSERT_FALSE(scan.candidates.empty());

  const auto& candidate = scan.candidates.front();
  ASSERT_GT(candidate.buy.id, 0);
  ASSERT_GT(candidate.sell.id, 0);

  UpdateRouter router{fixture.users, fixture.consents, fixture.dedup, fixture.hasher, fixture.log,
                      &service};

  const auto replies = router.handle(spread_update(1, 42, candidate.buy.id, candidate.sell.id));

  ASSERT_EQ(replies.size(), 1u);
  const auto& text = replies[0].text;

  EXPECT_NE(text.find("Чистая прибыль"), std::string::npos) << text;
  EXPECT_NE(text.find("Итого издержек"), std::string::npos) << text;
  EXPECT_NE(text.find("комиссии площадок"), std::string::npos) << text;
  EXPECT_NE(text.find("платёжные комиссии"), std::string::npos) << text;
  EXPECT_NE(text.find("risk_cost"), std::string::npos) << text;
  EXPECT_NE(text.find("не вычитается"), std::string::npos) << text;
  EXPECT_NE(text.find("Безубыточная цена продажи"), std::string::npos) << text;
}

TEST(SpreadRouter, StaleSnapshotIsRefused) {
  SpreadFixture fixture;
  auto service = make_service(fixture);

  const auto first = service.scan(OfferQuery{}, ScanFilters{});
  ASSERT_EQ(first.status, ScanStatus::ok);
  const auto buy_id = first.candidates.front().buy.id;
  const auto sell_id = first.candidates.front().sell.id;

  // Второй скан — новый снимок: id из первого уже не из последнего снимка.
  const auto second = service.scan(OfferQuery{}, ScanFilters{});
  ASSERT_EQ(second.status, ScanStatus::ok);
  ASSERT_GE(fixture.offers.last_snapshot_id, 2);

  UpdateRouter router{fixture.users, fixture.consents, fixture.dedup, fixture.hasher, fixture.log,
                      &service};

  const auto replies = router.handle(spread_update(1, 42, buy_id, sell_id));

  ASSERT_EQ(replies.size(), 1u);
  EXPECT_EQ(replies[0].text, std::string{tr(TextKey::spread_stale)});
}

TEST(SpreadRouter, UnknownOfferIdsAreNotFound) {
  SpreadFixture fixture;
  auto service = make_service(fixture);
  UpdateRouter router{fixture.users, fixture.consents, fixture.dedup, fixture.hasher, fixture.log,
                      &service};

  const auto replies = router.handle(spread_update(1, 42, 999999, 1000000));

  ASSERT_EQ(replies.size(), 1u);
  EXPECT_EQ(replies[0].text, std::string{tr(TextKey::spread_not_found)});
}

TEST(SpreadRouter, SwappedSidesAreRejected) {
  SpreadFixture fixture;
  auto service = make_service(fixture);

  const auto scan = service.scan(OfferQuery{}, ScanFilters{});
  ASSERT_EQ(scan.status, ScanStatus::ok);

  const auto& candidate = scan.candidates.front();

  UpdateRouter router{fixture.users, fixture.consents, fixture.dedup, fixture.hasher, fixture.log,
                      &service};

  // Продажа слева, покупка справа — такая «связка» не существует.
  const auto replies = router.handle(spread_update(1, 42, candidate.sell.id, candidate.buy.id));

  ASSERT_EQ(replies.size(), 1u);
  EXPECT_EQ(replies[0].text, std::string{tr(TextKey::spread_invalid)});
}

TEST(SpreadRouter, BrokenPayloadIsRejectedWithoutCrash) {
  SpreadFixture fixture;
  auto service = make_service(fixture);
  UpdateRouter router{fixture.users, fixture.consents, fixture.dedup, fixture.hasher, fixture.log,
                      &service};

  const std::string payloads[] = {"spread:abc", "spread:1:", "spread::2", "spread:1:2:3"};

  std::int64_t update_id = 1;
  for (const auto& payload : payloads) {
    const auto replies = router.handle(raw_callback(update_id++, 42, payload));
    ASSERT_EQ(replies.size(), 1u) << payload;
    EXPECT_EQ(replies[0].text, std::string{tr(TextKey::spread_invalid)}) << payload;
  }
}

TEST(SpreadRouter, DisabledProviderIsReportedExplicitly) {
  SpreadFixture fixture;
  auto service = make_service(fixture, false);
  UpdateRouter router{fixture.users, fixture.consents, fixture.dedup, fixture.hasher, fixture.log,
                      &service};

  const auto replies = router.handle(spread_update(1, 42, 1, 2));

  ASSERT_EQ(replies.size(), 1u);
  EXPECT_EQ(replies[0].text, std::string{tr(TextKey::spread_disabled)});
}

TEST(SpreadRouter, WithoutServiceReportsUnavailable) {
  SpreadFixture fixture;
  UpdateRouter router{fixture.users, fixture.consents, fixture.dedup, fixture.hasher, fixture.log};

  const auto replies = router.handle(raw_callback(1, 42, "spread:1:2"));

  ASSERT_EQ(replies.size(), 1u);
  EXPECT_EQ(replies[0].text, std::string{tr(TextKey::spread_unavailable)});
}

TEST(SpreadRouter, NonIntersectingLimitsGiveNoVolume) {
  SpreadFixture fixture;

  p2p::domain::ProviderSnapshot snapshot;
  snapshot.provider_code = "mock";
  snapshot.offers.push_back(make_offer("buy-1", OfferSide::buy, "90", "300000", "400000", "5000"));
  snapshot.offers.push_back(make_offer("sell-1", OfferSide::sell, "91", "100", "500", "5000"));
  fixture.offers.save_snapshot(snapshot);

  ASSERT_EQ(snapshot.offers.size(), 2u);
  const auto buy_id = snapshot.offers[0].id;
  const auto sell_id = snapshot.offers[1].id;

  auto service = make_service(fixture);
  UpdateRouter router{fixture.users, fixture.consents, fixture.dedup, fixture.hasher, fixture.log,
                      &service};

  const auto replies = router.handle(spread_update(1, 42, buy_id, sell_id));

  ASSERT_EQ(replies.size(), 1u);
  EXPECT_EQ(replies[0].text, std::string{tr(TextKey::spread_no_volume)});
}

TEST(SpreadRouter, ShowsRiskForBothLegsWhenRiskServiceWired) {
  SpreadFixture fixture;
  auto service = make_service(fixture);

  const auto scan = service.scan(OfferQuery{}, ScanFilters{});
  ASSERT_EQ(scan.status, ScanStatus::ok);
  ASSERT_FALSE(scan.candidates.empty());
  const auto& candidate = scan.candidates.front();

  // Общий FakeOfferRepository: /spread и риск смотрят на одни и те же ставки.
  p2p::test::FakeBlacklistRepository blacklist;
  p2p::test::FakeHasher risk_hasher;
  p2p::app::RiskService risk_service{fixture.offers, blacklist, risk_hasher};

  UpdateRouter router{fixture.users, fixture.consents, fixture.dedup, fixture.hasher, fixture.log,
                      &service, &risk_service};

  const auto replies = router.handle(spread_update(1, 42, candidate.buy.id, candidate.sell.id));
  ASSERT_EQ(replies.size(), 1u);
  const auto& text = replies[0].text;

  const auto buy_risk = risk_service.evaluate_for_offer(candidate.buy);
  const auto sell_risk = risk_service.evaluate_for_offer(candidate.sell);
  ASSERT_EQ(buy_risk.status, p2p::domain::RiskStatus::ok);
  ASSERT_EQ(sell_risk.status, p2p::domain::RiskStatus::ok);
  ASSERT_TRUE(buy_risk.score.has_value());
  ASSERT_TRUE(sell_risk.score.has_value());

  const std::string expected_line = "Риск покупки: " +
                                    std::to_string(buy_risk.score->value) +
                                    "/100; Риск продажи: " +
                                    std::to_string(sell_risk.score->value) + "/100";
  EXPECT_NE(text.find(expected_line), std::string::npos) << text;

  const std::string expected_more = "Подробнее: /risk " + std::to_string(candidate.buy.id) +
                                    " и /risk " + std::to_string(candidate.sell.id);
  EXPECT_NE(text.find(expected_more), std::string::npos) << text;
}

TEST(SpreadRouter, NoRiskLineWhenRiskServiceIsNotWired) {
  SpreadFixture fixture;
  auto service = make_service(fixture);

  const auto scan = service.scan(OfferQuery{}, ScanFilters{});
  ASSERT_EQ(scan.status, ScanStatus::ok);
  const auto& candidate = scan.candidates.front();

  UpdateRouter router{fixture.users, fixture.consents, fixture.dedup, fixture.hasher, fixture.log,
                      &service};

  const auto replies = router.handle(spread_update(1, 42, candidate.buy.id, candidate.sell.id));
  ASSERT_EQ(replies.size(), 1u);
  EXPECT_EQ(replies[0].text.find("Риск покупки"), std::string::npos) << replies[0].text;
  EXPECT_EQ(replies[0].text.find("Подробнее: /risk"), std::string::npos) << replies[0].text;
}

TEST(SpreadRouter, ServiceMarksStaleSnapshot) {
  SpreadFixture fixture;
  auto service = make_service(fixture);

  const auto first = service.scan(OfferQuery{}, ScanFilters{});
  ASSERT_EQ(first.status, ScanStatus::ok);

  const auto buy_id = first.candidates.front().buy.id;
  const auto sell_id = first.candidates.front().sell.id;

  const auto fresh = service.spread(buy_id, sell_id);
  ASSERT_EQ(fresh.status, SpreadStatus::ok);
  EXPECT_TRUE(fresh.volume == first.candidates.front().volume);

  const auto second = service.scan(OfferQuery{}, ScanFilters{});
  ASSERT_EQ(second.status, ScanStatus::ok);

  const auto stale = service.spread(buy_id, sell_id);
  EXPECT_EQ(stale.status, SpreadStatus::stale);
}
