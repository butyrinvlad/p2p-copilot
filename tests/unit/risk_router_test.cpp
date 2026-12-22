#include <gtest/gtest.h>

#include <cstdint>
#include <string>
#include <utility>
#include <vector>

#include "p2p/app/risk_service.hpp"
#include "p2p/app/texts.hpp"
#include "p2p/app/update_router.hpp"
#include "p2p/infra/app_services.hpp"
#include "support/fakes.hpp"

namespace {

using p2p::app::IncomingUpdate;
using p2p::app::RiskService;
using p2p::app::TextKey;
using p2p::app::UpdateRouter;
using p2p::app::tr;
using p2p::domain::BlacklistEntry;
using p2p::domain::BlacklistStatus;
using p2p::domain::BlacklistType;
using p2p::domain::OfferSide;
using p2p::domain::P2POffer;
using p2p::domain::PaymentMethodKind;
using p2p::test::FakeBlacklistRepository;
using p2p::test::FakeConsentRepository;
using p2p::test::FakeHasher;
using p2p::test::FakeOfferRepository;
using p2p::test::FakeUpdateDedup;
using p2p::test::FakeUserRepository;
using p2p::test::NullLogSink;

struct RiskFixture {
  FakeUserRepository users;
  FakeConsentRepository consents;
  FakeUpdateDedup dedup;
  p2p::infra::Sha256Hasher router_hasher;
  NullLogSink log;
  FakeOfferRepository offers;
  FakeBlacklistRepository blacklist;
  FakeHasher service_hasher;
};

IncomingUpdate risk_update(std::int64_t update_id, std::int64_t user_id, std::string argument) {
  IncomingUpdate update;
  update.update_id = update_id;
  update.chat_id = user_id;
  update.user_id = user_id;
  update.command = "/risk";
  if (!argument.empty()) update.args.push_back(std::move(argument));
  return update;
}

P2POffer make_offer() {
  P2POffer offer;
  offer.external_id = "offer-1";
  offer.platform_code = "mock";
  offer.side = OfferSide::buy;
  offer.price = p2p::domain::Rub::parse("90");
  offer.limits = p2p::domain::OfferLimits{p2p::domain::Rub::parse("1000"),
                                          p2p::domain::Rub::parse("100000"),
                                          p2p::domain::Usdt::parse("5000")};
  offer.payment_method = "sber";
  offer.payment_method_kind = PaymentMethodKind::bank;
  offer.counterparty_rating = 100;
  offer.completed_orders = 500;
  offer.account_age_days = 400;
  return offer;
}

// Кладёт снимок; id и snapshot_id назначает FakeOfferRepository (контракт репозитория).
std::vector<P2POffer> seed_snapshot(FakeOfferRepository& offers,
                                    std::vector<P2POffer> snapshot_offers) {
  p2p::domain::ProviderSnapshot snapshot;
  snapshot.provider_code = "mock";
  snapshot.offers = std::move(snapshot_offers);
  offers.save_snapshot(snapshot);
  return snapshot.offers;
}

UpdateRouter make_router(RiskFixture& fixture, RiskService* risk_service) {
  return UpdateRouter{fixture.users, fixture.consents, fixture.dedup, fixture.router_hasher,
                      fixture.log, nullptr, risk_service};
}

}  // namespace

TEST(RiskRouter, ShowsScoreFactorsChecklistAndDisclaimer) {
  RiskFixture fixture;
  RiskService risk{fixture.offers, fixture.blacklist, fixture.service_hasher};
  const auto offers = seed_snapshot(fixture.offers, {make_offer()});
  ASSERT_EQ(offers.size(), 1u);
  ASSERT_EQ(offers[0].id, 1);
  ASSERT_EQ(offers[0].snapshot_id, 1);

  auto router = make_router(fixture, &risk);
  const auto replies = router.handle(risk_update(1, 42, "1"));

  ASSERT_EQ(replies.size(), 1u);
  const auto& text = replies[0].text;

  EXPECT_NE(text.find("Риск по ставке #1:"), std::string::npos) << text;
  // rating 100 -> 0, orders 500 -> 0, age 400 -> 0, bank -> 5.
  EXPECT_NE(text.find("Риск: 5/100"), std::string::npos) << text;
  EXPECT_NE(text.find("Факторы:"), std::string::npos) << text;
  EXPECT_NE(text.find("• рейтинг 100 → +0"), std::string::npos) << text;
  EXPECT_NE(text.find("• завершённых ордеров 500 → +0"), std::string::npos) << text;
  EXPECT_NE(text.find("• возраст аккаунта 400 дн → +0"), std::string::npos) << text;
  EXPECT_NE(text.find("• способ оплаты bank → +5"), std::string::npos) << text;
  EXPECT_EQ(text.find("в одобренном чёрном списке"), std::string::npos) << text;
  EXPECT_NE(text.find("Чек-лист безопасной сделки"), std::string::npos) << text;
  EXPECT_NE(text.find("не юридическая консультация"), std::string::npos) << text;
  EXPECT_TRUE(replies[0].keyboard.empty());
}

TEST(RiskRouter, MissingInvalidAndUnknownIdsReportNotFound) {
  RiskFixture fixture;
  RiskService risk{fixture.offers, fixture.blacklist, fixture.service_hasher};
  (void)seed_snapshot(fixture.offers, {make_offer()});
  auto router = make_router(fixture, &risk);

  const auto missing = router.handle(risk_update(1, 42, ""));
  ASSERT_EQ(missing.size(), 1u);
  EXPECT_EQ(missing[0].text, std::string{tr(TextKey::risk_not_found)});

  const auto invalid = router.handle(risk_update(2, 42, "abc"));
  ASSERT_EQ(invalid.size(), 1u);
  EXPECT_EQ(invalid[0].text, std::string{tr(TextKey::risk_not_found)});

  const auto unknown = router.handle(risk_update(3, 42, "999"));
  ASSERT_EQ(unknown.size(), 1u);
  EXPECT_EQ(unknown[0].text, std::string{tr(TextKey::risk_not_found)});
}

TEST(RiskRouter, StaleOfferIsRefused) {
  RiskFixture fixture;
  RiskService risk{fixture.offers, fixture.blacklist, fixture.service_hasher};
  const auto first = seed_snapshot(fixture.offers, {make_offer()});
  ASSERT_EQ(first[0].id, 1);

  // Второй снимок делает ставку из первого устаревшей.
  const auto second = seed_snapshot(fixture.offers, {make_offer()});
  ASSERT_GE(second[0].snapshot_id, 2);

  auto router = make_router(fixture, &risk);
  const auto replies = router.handle(risk_update(1, 42, "1"));

  ASSERT_EQ(replies.size(), 1u);
  EXPECT_EQ(replies[0].text, std::string{tr(TextKey::risk_stale)});
}

TEST(RiskRouter, WithoutRiskServiceReportsUnavailable) {
  RiskFixture fixture;
  auto router = make_router(fixture, nullptr);

  const auto replies = router.handle(risk_update(1, 42, "1"));

  ASSERT_EQ(replies.size(), 1u);
  EXPECT_EQ(replies[0].text, std::string{tr(TextKey::risk_unavailable)});
}

TEST(RiskRouter, ApprovedBlacklistHitIsShownAndRaisesPaymentFactor) {
  RiskFixture fixture;
  BlacklistEntry entry;
  entry.type = BlacklistType::payment_method;
  entry.value_hash = fixture.service_hasher.sha256("sber");
  entry.status = BlacklistStatus::approved;
  entry.added_by = 1;
  fixture.blacklist.seed(std::move(entry));

  RiskService risk{fixture.offers, fixture.blacklist, fixture.service_hasher};
  (void)seed_snapshot(fixture.offers, {make_offer()});
  auto router = make_router(fixture, &risk);

  const auto replies = router.handle(risk_update(1, 42, "1"));

  ASSERT_EQ(replies.size(), 1u);
  const auto& text = replies[0].text;
  // bank 5, но одобренная запись поднимает способ оплаты до max(5, 20) = 20.
  EXPECT_NE(text.find("Риск: 20/100"), std::string::npos) << text;
  EXPECT_NE(text.find("• способ оплаты bank → +20"), std::string::npos) << text;
  EXPECT_NE(text.find("в одобренном чёрном списке"), std::string::npos) << text;
}

TEST(RiskRouter, UnknownPaymentKindGetsConservativeTwenty) {
  RiskFixture fixture;
  RiskService risk{fixture.offers, fixture.blacklist, fixture.service_hasher};
  auto offer = make_offer();
  offer.payment_method = "weird_wallet";
  offer.payment_method_kind = PaymentMethodKind::unknown;
  (void)seed_snapshot(fixture.offers, {offer});
  auto router = make_router(fixture, &risk);

  const auto replies = router.handle(risk_update(1, 42, "1"));

  ASSERT_EQ(replies.size(), 1u);
  const auto& text = replies[0].text;
  EXPECT_NE(text.find("Риск: 20/100"), std::string::npos) << text;
  EXPECT_NE(text.find("• способ оплаты unknown → +20"), std::string::npos) << text;
  EXPECT_EQ(text.find("в одобренном чёрном списке"), std::string::npos) << text;
}
