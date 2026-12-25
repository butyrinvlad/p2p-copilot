#include <gtest/gtest.h>

#include <chrono>
#include <cstdint>
#include <optional>
#include <string>
#include <string_view>
#include <thread>
#include <utility>
#include <vector>

#include "p2p/app/alert_worker.hpp"
#include "p2p/app/scan_service.hpp"
#include "p2p/app/texts.hpp"
#include "p2p/domain/ports/provider.hpp"
#include "p2p/domain/profit.hpp"
#include "support/fakes.hpp"

namespace {

using namespace p2p::domain;
using namespace p2p::app;
using namespace p2p::test;

constexpr std::int64_t kUserId = 1;
constexpr std::int64_t kTgId = 5001;

class FakeProvider final : public IProvider {
 public:
  std::string_view code() const noexcept override { return "mock"; }
  ProviderSnapshot fetch(const OfferQuery&) override {
    ++fetch_calls;
    return snapshot;
  }

  ProviderSnapshot snapshot;
  int fetch_calls{0};
};

P2POffer make_offer(std::string external_id, OfferSide side, std::string price,
                    std::string payment = "sber", std::string platform = "mock",
                    int rating = 100, int completed = 100, int age = 400,
                    PaymentMethodKind kind = PaymentMethodKind::bank) {
  P2POffer offer;
  offer.external_id = std::move(external_id);
  offer.platform_code = std::move(platform);
  offer.side = side;
  offer.price = Rub::parse(price);
  offer.limits = OfferLimits{Rub::parse("1"), Rub::parse("1000000"), Usdt::parse("10000")};
  offer.payment_method = std::move(payment);
  offer.payment_method_kind = kind;
  offer.counterparty_rating = rating;
  offer.completed_orders = completed;
  offer.account_age_days = age;
  return offer;
}

std::chrono::system_clock::time_point utc_time(int hour, int minute = 0) {
  using namespace std::chrono;
  return time_point_cast<system_clock::duration>(
      sys_days{year{2026} / month{12} / day{25}} + hours{hour} + minutes{minute});
}

struct AlertWorkerTest : ::testing::Test {
  void SetUp() override {
    provider.snapshot = ProviderSnapshot{"mock", "USDT", "RUB", {}};
    alerts.seed_user(kUserId, kTgId, true);
  }

  void seed_default_offers() {
    provider.snapshot.offers.push_back(make_offer("mock-1", OfferSide::buy, "90", "sber"));
    provider.snapshot.offers.push_back(make_offer("mock-2", OfferSide::sell, "100", "sber"));
  }

  Alert make_alert() const {
    Alert alert;
    alert.user_id = kUserId;
    alert.enabled = true;
    return alert;
  }

  ProfitResult expected_profit() const {
    const P2POffer buy = make_offer("mock-1", OfferSide::buy, "90", "sber");
    const P2POffer sell = make_offer("mock-2", OfferSide::sell, "100", "sber");
    const Usdt volume = feasible_volume(buy, sell, Usdt::from_units(1000));
    return calculate_profit(ProfitInput{buy.price, sell.price, volume},
                            default_scan_profit_params());
  }

  AlertWorker make_worker(std::chrono::seconds interval = std::chrono::seconds{0}) {
    return AlertWorker{
        scans,
        risk,
        alerts,
        log,
        [this](const OutgoingMessage& message) { sent.push_back(message); },
        interval,
        [this] { return now; }};
  }

  FakeProvider provider;
  FakeOfferRepository offers;
  FakeBlacklistRepository blacklist;
  FakeHasher hasher;
  NullLogSink log;
  FakeAlertRepository alerts;
  ScanService scans{provider, offers, true, ScanSettings{}};
  RiskService risk{offers, blacklist, hasher};

  std::chrono::system_clock::time_point now = utc_time(12, 0);
  std::vector<OutgoingMessage> sent;
};

}  // namespace

TEST_F(AlertWorkerTest, RunOnceWithoutEnabledRulesDoesNotScan) {
  seed_default_offers();
  Alert disabled = make_alert();
  disabled.enabled = false;
  (void)alerts.add(disabled);

  auto worker = make_worker();
  const auto result = worker.run_once();

  EXPECT_EQ(result.rules_checked, 0u);
  EXPECT_EQ(result.alerts_sent, 0u);
  EXPECT_EQ(provider.fetch_calls, 0);
  EXPECT_TRUE(sent.empty());
}

TEST_F(AlertWorkerTest, RunOnceWithNoDataSkipsPass) {
  provider.snapshot.offers.clear();
  (void)alerts.add(make_alert());

  auto worker = make_worker();
  const auto result = worker.run_once();

  EXPECT_EQ(result.alerts_sent, 0u);
  EXPECT_EQ(result.rules_checked, 0u);
  EXPECT_EQ(provider.fetch_calls, 1);
  EXPECT_TRUE(sent.empty());
}

TEST_F(AlertWorkerTest, RunOnceSendsAlertAndRendersText) {
  seed_default_offers();
  (void)alerts.add(make_alert());
  const auto profit = expected_profit();

  auto worker = make_worker();
  const auto result = worker.run_once();

  ASSERT_EQ(result.alerts_sent, 1u);
  EXPECT_EQ(result.rules_checked, 1u);
  ASSERT_EQ(sent.size(), 1u);

  const auto& message = sent[0];
  EXPECT_EQ(message.chat_id, kTgId);
  EXPECT_TRUE(message.keyboard.empty());
  EXPECT_FALSE(message.attachment.has_value());
  EXPECT_NE(message.text.find("Алерт #1: mock · USDT/RUB"), std::string::npos) << message.text;
  EXPECT_NE(message.text.find("Покупка: 90.00 RUB · продажа: 100.00 RUB"), std::string::npos)
      << message.text;
  EXPECT_NE(message.text.find("Чистая прибыль: " + profit.net_profit.to_string(2) + " RUB"),
            std::string::npos)
      << message.text;
  EXPECT_NE(message.text.find(profit.net_profit_pct.to_string(2) + "%"), std::string::npos)
      << message.text;
  EXPECT_NE(message.text.find("Риск: 5"), std::string::npos) << message.text;
}

TEST_F(AlertWorkerTest, RunOnceSendsForEveryMatchingRule) {
  seed_default_offers();
  (void)alerts.add(make_alert());
  (void)alerts.add(make_alert());

  auto worker = make_worker();
  const auto result = worker.run_once();

  EXPECT_EQ(result.rules_checked, 2u);
  EXPECT_EQ(result.alerts_sent, 2u);
  EXPECT_EQ(sent.size(), 2u);
}

TEST_F(AlertWorkerTest, DedupSkipsSameCandidateWithinTtl) {
  seed_default_offers();
  (void)alerts.add(make_alert());

  auto worker = make_worker();
  const auto first = worker.run_once();
  ASSERT_EQ(first.alerts_sent, 1u);

  const auto second = worker.run_once();
  EXPECT_EQ(second.alerts_sent, 0u);
  EXPECT_EQ(second.skipped_dup, 1u);
  EXPECT_EQ(sent.size(), 1u);
}

TEST_F(AlertWorkerTest, DedupExpiresAfterHour) {
  seed_default_offers();
  (void)alerts.add(make_alert());

  auto worker = make_worker();
  ASSERT_EQ(worker.run_once().alerts_sent, 1u);

  now += std::chrono::minutes{30};
  const auto duplicate = worker.run_once();
  EXPECT_EQ(duplicate.alerts_sent, 0u);
  EXPECT_EQ(duplicate.skipped_dup, 1u);

  now += std::chrono::minutes{40};  // всего 70 минут > 1 час
  const auto again = worker.run_once();
  EXPECT_EQ(again.alerts_sent, 1u);
  EXPECT_EQ(again.skipped_dup, 0u);
  EXPECT_EQ(sent.size(), 2u);
}

TEST_F(AlertWorkerTest, DedupKeyUsesStableExternalIds) {
  seed_default_offers();
  (void)alerts.add(make_alert());

  auto worker = make_worker();
  ASSERT_EQ(worker.run_once().alerts_sent, 1u);

  // Новая ставка с другим external_id — это уже другая связка.
  provider.snapshot.offers[1].external_id = "mock-3";
  const auto second = worker.run_once();
  EXPECT_EQ(second.alerts_sent, 1u);
  EXPECT_EQ(second.skipped_dup, 0u);
  EXPECT_EQ(sent.size(), 2u);
}

TEST_F(AlertWorkerTest, MinNetProfitBoundaryAndCurrencyMismatch) {
  seed_default_offers();
  const auto profit = expected_profit();

  Alert equal_threshold = make_alert();
  equal_threshold.min_net_profit =
      DynamicMoney::from_minor(profit.net_profit.minor(), "RUB");
  (void)alerts.add(equal_threshold);

  Alert above_threshold = make_alert();
  above_threshold.min_net_profit =
      DynamicMoney::from_minor(profit.net_profit.minor() + 1, "RUB");
  (void)alerts.add(above_threshold);

  Alert foreign_currency = make_alert();
  foreign_currency.min_net_profit =
      DynamicMoney::from_minor(profit.net_profit.minor(), "USD");
  (void)alerts.add(foreign_currency);

  auto worker = make_worker();
  const auto result = worker.run_once();

  EXPECT_EQ(result.alerts_sent, 1u);
  EXPECT_EQ(result.skipped_threshold, 1u);
  EXPECT_EQ(result.rules_checked, 3u);
  ASSERT_EQ(sent.size(), 1u);
  EXPECT_NE(sent[0].text.find("Алерт #1:"), std::string::npos) << sent[0].text;
}

TEST_F(AlertWorkerTest, AssetAndFiatFilters) {
  seed_default_offers();

  Alert bad_asset = make_alert();
  bad_asset.assets = {"BTC"};
  (void)alerts.add(bad_asset);

  Alert bad_fiat = make_alert();
  bad_fiat.fiats = {"USD"};
  (void)alerts.add(bad_fiat);

  Alert matching = make_alert();
  matching.assets = {"USDT"};
  matching.fiats = {"RUB"};
  (void)alerts.add(matching);

  auto worker = make_worker();
  const auto result = worker.run_once();

  EXPECT_EQ(result.alerts_sent, 1u);
  EXPECT_EQ(result.skipped_filter, 2u);
  ASSERT_EQ(sent.size(), 1u);
  EXPECT_NE(sent[0].text.find("Алерт #3:"), std::string::npos) << sent[0].text;
}

TEST_F(AlertWorkerTest, PaymentMethodFilterRequiresBothLegs) {
  provider.snapshot.offers.push_back(make_offer("mock-1", OfferSide::buy, "90", "sber"));
  provider.snapshot.offers.push_back(make_offer("mock-2", OfferSide::sell, "100", "sbp"));

  Alert one_leg = make_alert();
  one_leg.payment_methods = {"sber"};
  (void)alerts.add(one_leg);

  Alert both_legs = make_alert();
  both_legs.payment_methods = {"sber", "sbp"};
  (void)alerts.add(both_legs);

  auto worker = make_worker();
  const auto result = worker.run_once();

  EXPECT_EQ(result.alerts_sent, 1u);
  EXPECT_EQ(result.skipped_filter, 1u);
  ASSERT_EQ(sent.size(), 1u);
  EXPECT_NE(sent[0].text.find("Алерт #2:"), std::string::npos) << sent[0].text;
}

TEST_F(AlertWorkerTest, MaxRiskBoundary) {
  seed_default_offers();

  Alert exact = make_alert();
  exact.max_risk = 5;  // риск низкорисковых ставок = 5
  (void)alerts.add(exact);

  Alert too_strict = make_alert();
  too_strict.max_risk = 4;
  (void)alerts.add(too_strict);

  auto worker = make_worker();
  const auto result = worker.run_once();

  EXPECT_EQ(result.alerts_sent, 1u);
  EXPECT_EQ(result.skipped_risk, 1u);
  ASSERT_EQ(sent.size(), 1u);
  EXPECT_NE(sent[0].text.find("Алерт #1:"), std::string::npos) << sent[0].text;
}

TEST_F(AlertWorkerTest, StaleRiskLegSkipsWhenMaxRiskSet) {
  // sell с другой площадкой: FakeOfferRepository считает его снимок не последним -> stale.
  provider.snapshot.offers.push_back(make_offer("mock-1", OfferSide::buy, "90", "sber"));
  provider.snapshot.offers.push_back(
      make_offer("other-2", OfferSide::sell, "100", "sber", "other"));

  Alert with_risk = make_alert();
  with_risk.max_risk = 100;
  (void)alerts.add(with_risk);

  Alert without_risk = make_alert();
  without_risk.max_risk = std::nullopt;
  (void)alerts.add(without_risk);

  auto worker = make_worker();
  const auto result = worker.run_once();

  EXPECT_EQ(result.alerts_sent, 1u);
  EXPECT_EQ(result.skipped_risk, 1u);
  ASSERT_EQ(sent.size(), 1u);
  EXPECT_NE(sent[0].text.find("Алерт #2:"), std::string::npos) << sent[0].text;
  EXPECT_NE(sent[0].text.find("Риск: —"), std::string::npos) << sent[0].text;
}

TEST_F(AlertWorkerTest, QuietHoursWrapMidnightAndDoNotAccumulate) {
  seed_default_offers();
  Alert alert = make_alert();
  alert.quiet_hours = std::pair<std::string, std::string>{"22:00", "08:00"};
  (void)alerts.add(alert);

  auto worker = make_worker();

  now = utc_time(23, 0);
  auto result = worker.run_once();
  EXPECT_EQ(result.alerts_sent, 0u);
  EXPECT_EQ(result.skipped_quiet, 1u);

  now = utc_time(7, 30);
  result = worker.run_once();
  EXPECT_EQ(result.alerts_sent, 0u);
  EXPECT_EQ(result.skipped_quiet, 1u);

  // 08:00 — конец окна не включён: отправляем (тихие часы не копили).
  now = utc_time(8, 0);
  result = worker.run_once();
  EXPECT_EQ(result.alerts_sent, 1u);
  EXPECT_EQ(result.skipped_quiet, 0u);
  EXPECT_EQ(sent.size(), 1u);
}

TEST_F(AlertWorkerTest, QuietHoursDaytimeWindow) {
  seed_default_offers();
  Alert alert = make_alert();
  alert.quiet_hours = std::pair<std::string, std::string>{"09:00", "18:00"};
  (void)alerts.add(alert);

  auto worker = make_worker();

  now = utc_time(9, 0);  // начало окна включено
  auto result = worker.run_once();
  EXPECT_EQ(result.alerts_sent, 0u);
  EXPECT_EQ(result.skipped_quiet, 1u);

  now = utc_time(12, 0);
  result = worker.run_once();
  EXPECT_EQ(result.alerts_sent, 0u);
  EXPECT_EQ(result.skipped_quiet, 1u);

  now = utc_time(18, 0);  // конец окна не включён
  result = worker.run_once();
  EXPECT_EQ(result.alerts_sent, 1u);
  EXPECT_EQ(sent.size(), 1u);
}

TEST_F(AlertWorkerTest, QuietHoursEqualStartEndMeansNoQuietHours) {
  seed_default_offers();
  Alert alert = make_alert();
  alert.quiet_hours = std::pair<std::string, std::string>{"22:00", "22:00"};
  (void)alerts.add(alert);

  now = utc_time(22, 30);
  auto worker = make_worker();
  const auto result = worker.run_once();
  EXPECT_EQ(result.alerts_sent, 1u);
  EXPECT_EQ(result.skipped_quiet, 0u);
  ASSERT_EQ(sent.size(), 1u);
}

TEST_F(AlertWorkerTest, LifecycleZeroIntervalIsNoop) {
  seed_default_offers();
  (void)alerts.add(make_alert());

  auto worker = make_worker(std::chrono::seconds{0});
  worker.start();
  worker.start();
  worker.stop();
  worker.stop();
  EXPECT_TRUE(sent.empty());

  // run_once вручную всё ещё работает.
  EXPECT_EQ(worker.run_once().alerts_sent, 1u);
}

TEST_F(AlertWorkerTest, LifecycleWithIntervalStartsAndStops) {
  seed_default_offers();
  (void)alerts.add(make_alert());

  auto worker = make_worker(std::chrono::seconds{1});
  worker.start();
  std::this_thread::sleep_for(std::chrono::milliseconds{20});
  worker.stop();
  worker.stop();
  EXPECT_TRUE(true);  // главное — не зависнуть и корректно заджойнить поток
}

TEST_F(AlertWorkerTest, AlertKeyHashAndEquality) {
  const AlertKey first{1, "mock", "mock-1", "okx", "okx-2"};
  const AlertKey same{1, "mock", "mock-1", "okx", "okx-2"};
  const AlertKey other{1, "mock", "mock-1", "okx", "okx-3"};

  EXPECT_EQ(first, same);
  EXPECT_NE(first, other);
  const AlertKeyHash hash;
  EXPECT_EQ(hash(first), hash(same));
  EXPECT_NE(hash(first), hash(other));
}
