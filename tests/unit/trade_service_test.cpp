#include <gtest/gtest.h>

#include <chrono>
#include <cstdint>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

#include "p2p/app/trade_service.hpp"
#include "support/fakes.hpp"

namespace {

using namespace p2p::domain;
using namespace p2p::app;
using namespace p2p::test;

constexpr std::string_view kDisclaimerSha = "sha256:disclaimer-v1";
constexpr std::int64_t kAliceUserId = 42;

std::chrono::system_clock::time_point utc(int year_value, unsigned month_value,
                                          unsigned day_value, int hour = 0, int minute = 0,
                                          int second = 0) {
  return std::chrono::time_point_cast<std::chrono::system_clock::duration>(
      std::chrono::sys_days{std::chrono::year{year_value} / std::chrono::month{month_value} /
                            std::chrono::day{day_value}} +
      std::chrono::hours{hour} + std::chrono::minutes{minute} + std::chrono::seconds{second});
}

class TradeServiceTest : public ::testing::Test {
 protected:
  void SetUp() override {
    users.add_user(alice, kAliceUserId, UserRole::user);
    consents.grant(alice, std::nullopt, ConsentDocument::risk_disclaimer,
                   ConsentVersion{"v1", std::string{kDisclaimerSha}});
  }

  TradeService make_service() {
    return TradeService{repo, users, consents, hasher, std::string{kDisclaimerSha}};
  }

  static TradeInput valid_input() {
    TradeInput input;
    input.platform_code = "mock";
    input.asset = "USDT";
    input.fiat = "RUB";
    input.buy_price = DynamicMoney::parse("100", "RUB");
    input.sell_price = DynamicMoney::parse("101", "RUB");
    input.volume = DynamicMoney::parse("10", "USDT");
    input.fees = DynamicMoney::parse("0", "RUB");
    return input;
  }

  std::int64_t seed_trade(std::string platform, std::string fiat, std::string_view net_profit,
                          std::int64_t pct_micro,
                          std::optional<std::string> method = std::nullopt,
                          std::chrono::system_clock::time_point created_at =
                              std::chrono::system_clock::now()) {
    Trade trade;
    trade.user_id = kAliceUserId;
    trade.platform_code = std::move(platform);
    trade.asset = "USDT";
    trade.fiat = fiat;
    trade.buy_price = DynamicMoney::parse("1", fiat);
    trade.sell_price = DynamicMoney::parse("1", fiat);
    trade.volume = DynamicMoney::parse("1", "USDT");
    trade.fees = DynamicMoney::from_minor(0, fiat);
    trade.net_profit = DynamicMoney::parse(net_profit, fiat);
    trade.net_profit_pct = Percent::from_micro(pct_micro);
    trade.payment_method_code = std::move(method);
    trade.created_at = created_at;
    return repo.add(trade);
  }

  FakeTradeRepository repo;
  FakeUserRepository users;
  FakeConsentRepository consents;
  FakeHasher hasher;

  ExternalUserId alice{1001};
  ExternalUserId ghost{9999};
};

}  // namespace

TEST_F(TradeServiceTest, AddValidCalculatesAndStores) {
  auto service = make_service();
  const auto result = service.add(alice, valid_input());

  ASSERT_EQ(result.status, TradeServiceStatus::ok);
  ASSERT_TRUE(result.id.has_value());
  EXPECT_GT(*result.id, 0);
  ASSERT_EQ(repo.trades_.size(), 1u);

  const auto& trade = repo.trades_.back();
  EXPECT_EQ(trade.id, *result.id);
  EXPECT_EQ(trade.user_id, kAliceUserId);
  EXPECT_EQ(trade.platform_code, "mock");
  EXPECT_EQ(trade.asset, "USDT");
  EXPECT_EQ(trade.fiat, "RUB");
  EXPECT_EQ(trade.net_profit.currency(), "RUB");
  EXPECT_EQ(trade.net_profit.to_string(8), "10.00000000");
  EXPECT_EQ(trade.net_profit_pct.micro(), 1'000'000);
  EXPECT_FALSE(trade.payment_method_code.has_value());
  EXPECT_FALSE(trade.notes.has_value());
}

TEST_F(TradeServiceTest, AddWithoutConsentRequiresConsent) {
  consents.rows.clear();
  auto service = make_service();

  const auto result = service.add(alice, valid_input());
  EXPECT_EQ(result.status, TradeServiceStatus::consent_required);
  EXPECT_FALSE(result.id.has_value());
  EXPECT_TRUE(repo.trades_.empty());
}

TEST_F(TradeServiceTest, AddUnknownUserRequiresConsent) {
  auto service = make_service();
  const auto result = service.add(ghost, valid_input());
  EXPECT_EQ(result.status, TradeServiceStatus::consent_required);
  EXPECT_TRUE(repo.trades_.empty());
}

TEST_F(TradeServiceTest, AddNormalizesAssetFiatAndKeepsOptionalFields) {
  auto input = valid_input();
  input.asset = "usdt";
  input.fiat = "rub";
  input.payment_method_code = std::string{"sber"};
  input.notes = std::string{"hello"};

  auto service = make_service();
  const auto result = service.add(alice, input);
  ASSERT_EQ(result.status, TradeServiceStatus::ok);
  ASSERT_EQ(repo.trades_.size(), 1u);

  const auto& trade = repo.trades_.back();
  EXPECT_EQ(trade.asset, "USDT");
  EXPECT_EQ(trade.fiat, "RUB");
  ASSERT_TRUE(trade.payment_method_code.has_value());
  EXPECT_EQ(*trade.payment_method_code, "sber");
  ASSERT_TRUE(trade.notes.has_value());
  EXPECT_EQ(*trade.notes, "hello");
}

TEST_F(TradeServiceTest, AddAcceptsRoutePlatform) {
  auto input = valid_input();
  input.platform_code = "mock→binance";

  auto service = make_service();
  const auto result = service.add(alice, input);
  ASSERT_EQ(result.status, TradeServiceStatus::ok);
  ASSERT_EQ(repo.trades_.size(), 1u);
  EXPECT_EQ(repo.trades_.back().platform_code, "mock→binance");
}

TEST_F(TradeServiceTest, AddRejectsInvalidPlatformAndCodes) {
  auto service = make_service();
  const std::string too_long(33, 'a');

  const std::vector<std::string> platforms = {"",
                                              "Mock",
                                              too_long,
                                              "mock→binance→okx",
                                              "mock→",
                                              "→binance",
                                              "mock→Binance",
                                              "mock-binance"};
  for (const auto& platform : platforms) {
    auto input = valid_input();
    input.platform_code = platform;
    EXPECT_EQ(service.add(alice, input).status, TradeServiceStatus::invalid) << platform;
  }

  auto bad_payment = valid_input();
  bad_payment.payment_method_code = std::string{"BAD!"};
  EXPECT_EQ(service.add(alice, bad_payment).status, TradeServiceStatus::invalid);

  auto empty_payment = valid_input();
  empty_payment.payment_method_code = std::string{};
  EXPECT_EQ(service.add(alice, empty_payment).status, TradeServiceStatus::invalid);

  auto long_note = valid_input();
  long_note.notes = std::string(501, 'x');
  EXPECT_EQ(service.add(alice, long_note).status, TradeServiceStatus::invalid);

  auto max_note = valid_input();
  max_note.notes = std::string(500, 'x');
  EXPECT_EQ(service.add(alice, max_note).status, TradeServiceStatus::ok);
}

TEST_F(TradeServiceTest, AddRejectsCurrencyMismatch) {
  auto service = make_service();

  auto buy_mismatch = valid_input();
  buy_mismatch.buy_price = DynamicMoney::parse("100", "USDT");
  EXPECT_EQ(service.add(alice, buy_mismatch).status, TradeServiceStatus::invalid);

  auto volume_mismatch = valid_input();
  volume_mismatch.volume = DynamicMoney::parse("10", "RUB");
  EXPECT_EQ(service.add(alice, volume_mismatch).status, TradeServiceStatus::invalid);

  auto fees_mismatch = valid_input();
  fees_mismatch.fees = DynamicMoney::parse("0", "USDT");
  EXPECT_EQ(service.add(alice, fees_mismatch).status, TradeServiceStatus::invalid);
  EXPECT_TRUE(repo.trades_.empty());
}

TEST_F(TradeServiceTest, AddRejectsNonPositiveAndBadAsset) {
  auto service = make_service();

  auto zero_buy = valid_input();
  zero_buy.buy_price = DynamicMoney::from_minor(0, "RUB");
  EXPECT_EQ(service.add(alice, zero_buy).status, TradeServiceStatus::invalid);

  auto zero_sell = valid_input();
  zero_sell.sell_price = DynamicMoney::from_minor(0, "RUB");
  EXPECT_EQ(service.add(alice, zero_sell).status, TradeServiceStatus::invalid);

  auto zero_volume = valid_input();
  zero_volume.volume = DynamicMoney::from_minor(0, "USDT");
  EXPECT_EQ(service.add(alice, zero_volume).status, TradeServiceStatus::invalid);

  auto negative_fees = valid_input();
  negative_fees.fees = DynamicMoney::parse("-1", "RUB");
  EXPECT_EQ(service.add(alice, negative_fees).status, TradeServiceStatus::invalid);

  auto bad_asset = valid_input();
  bad_asset.asset = "U";
  EXPECT_EQ(service.add(alice, bad_asset).status, TradeServiceStatus::invalid);

  EXPECT_TRUE(repo.trades_.empty());
}

TEST_F(TradeServiceTest, AddCatchesNumericErrorFromResultCalculation) {
  auto input = valid_input();
  input.buy_price = DynamicMoney::from_minor(1, "RUB");
  input.sell_price = DynamicMoney::from_minor(10'002, "RUB");
  input.volume = DynamicMoney::from_minor(detail::kScale, "USDT");
  input.fees = DynamicMoney::from_minor(0, "RUB");

  auto service = make_service();
  EXPECT_EQ(service.add(alice, input).status, TradeServiceStatus::invalid);
  EXPECT_TRUE(repo.trades_.empty());
}

TEST_F(TradeServiceTest, ListPaginates) {
  std::vector<std::int64_t> ids;
  for (int index = 0; index < 25; ++index) {
    ids.push_back(seed_trade("mock", "RUB", "1", 1'000'000));
  }

  auto service = make_service();

  const auto first = service.list(alice, Period::all, 0);
  ASSERT_EQ(first.status, TradeServiceStatus::ok);
  EXPECT_EQ(first.page, 0u);
  EXPECT_EQ(first.total, 25u);
  ASSERT_EQ(first.items.size(), TradeListResult::kPageSize);
  EXPECT_EQ(first.items.front().id, ids[24]);
  EXPECT_EQ(first.items.back().id, ids[15]);

  const auto second = service.list(alice, Period::all, 1);
  ASSERT_EQ(second.status, TradeServiceStatus::ok);
  EXPECT_EQ(second.page, 1u);
  EXPECT_EQ(second.total, 25u);
  ASSERT_EQ(second.items.size(), 10u);
  EXPECT_EQ(second.items.front().id, ids[14]);
  EXPECT_EQ(second.items.back().id, ids[5]);

  const auto third = service.list(alice, Period::all, 2);
  ASSERT_EQ(third.status, TradeServiceStatus::ok);
  EXPECT_EQ(third.total, 25u);
  ASSERT_EQ(third.items.size(), 5u);
  EXPECT_EQ(third.items.front().id, ids[4]);
  EXPECT_EQ(third.items.back().id, ids[0]);

  const auto beyond = service.list(alice, Period::all, 3);
  EXPECT_EQ(beyond.status, TradeServiceStatus::ok);
  EXPECT_EQ(beyond.page, 3u);
  EXPECT_EQ(beyond.total, 25u);
  EXPECT_TRUE(beyond.items.empty());

  const auto huge = service.list(alice, Period::all, static_cast<std::size_t>(-1));
  EXPECT_EQ(huge.status, TradeServiceStatus::ok);
  EXPECT_TRUE(huge.items.empty());
}

TEST_F(TradeServiceTest, ListFiltersByPeriod) {
  const auto now = std::chrono::system_clock::now();
  seed_trade("mock", "RUB", "1", 1'000'000, std::nullopt, now);
  seed_trade("mock", "RUB", "2", 1'000'000, std::nullopt,
             now - std::chrono::hours{24} * 40);

  auto service = make_service();

  const auto month = service.list(alice, Period::month, 0);
  EXPECT_EQ(month.status, TradeServiceStatus::ok);
  EXPECT_EQ(month.total, 1u);

  const auto all = service.list(alice, Period::all, 0);
  EXPECT_EQ(all.status, TradeServiceStatus::ok);
  EXPECT_EQ(all.total, 2u);
}

TEST_F(TradeServiceTest, ListUnknownUserIsForbidden) {
  auto service = make_service();
  const auto result = service.list(ghost, Period::all, 1);
  EXPECT_EQ(result.status, TradeServiceStatus::forbidden);
  EXPECT_TRUE(result.items.empty());
  EXPECT_EQ(result.total, 0u);
  EXPECT_EQ(result.page, 1u);
}

TEST_F(TradeServiceTest, StatsEmptyJournal) {
  auto service = make_service();
  const auto result = service.stats(alice, Period::week);
  EXPECT_EQ(result.status, TradeServiceStatus::ok);
  EXPECT_EQ(result.period, Period::week);
  EXPECT_TRUE(result.per_currency.empty());
}

TEST_F(TradeServiceTest, StatsGroupsByCurrencySorted) {
  seed_trade("mock", "RUB", "5", 1'000'000);
  seed_trade("mock", "RUB", "-2", 3'000'000);
  seed_trade("okx", "USD", "7", 2'000'000);

  auto service = make_service();
  const auto result = service.stats(alice, Period::all);
  ASSERT_EQ(result.status, TradeServiceStatus::ok);
  ASSERT_EQ(result.per_currency.size(), 2u);

  const auto& rub = result.per_currency[0];
  EXPECT_EQ(rub.fiat, "RUB");
  EXPECT_EQ(rub.total_net_profit.currency(), "RUB");
  EXPECT_EQ(rub.total_net_profit.to_string(2), "3.00");
  EXPECT_EQ(rub.count, 2u);
  EXPECT_EQ(rub.avg_net_profit_pct.micro(), 2'000'000);

  const auto& usd = result.per_currency[1];
  EXPECT_EQ(usd.fiat, "USD");
  EXPECT_EQ(usd.total_net_profit.currency(), "USD");
  EXPECT_EQ(usd.total_net_profit.to_string(2), "7.00");
  EXPECT_EQ(usd.count, 1u);
  EXPECT_EQ(usd.avg_net_profit_pct.micro(), 2'000'000);
}

TEST_F(TradeServiceTest, StatsAveragePercentUsesHalfEven) {
  seed_trade("mock", "RUB", "1", 5);  // micro
  seed_trade("mock", "RUB", "1", 8);  // micro
  // 5 + 8 = 13; 13 / 2 = 6.5 -> half_even -> 6.
  auto service = make_service();
  const auto result = service.stats(alice, Period::all);
  ASSERT_EQ(result.per_currency.size(), 1u);
  EXPECT_EQ(result.per_currency[0].avg_net_profit_pct.micro(), 6);
}

TEST_F(TradeServiceTest, StatsTopWorstAndBestWithTieBreak) {
  const auto id1 = seed_trade("mock", "RUB", "10", 1'000'000);
  const auto id2 = seed_trade("mock", "RUB", "-5", 1'000'000);
  const auto id3 = seed_trade("mock", "RUB", "3", 1'000'000);
  const auto id4 = seed_trade("mock", "RUB", "-5", 1'000'000);
  const auto id5 = seed_trade("mock", "RUB", "7", 1'000'000);
  const auto id6 = seed_trade("mock", "RUB", "0", 1'000'000);

  auto service = make_service();
  const auto result = service.stats(alice, Period::all);
  ASSERT_EQ(result.per_currency.size(), 1u);
  const auto& stats = result.per_currency[0];

  ASSERT_EQ(stats.top_worst.size(), 3u);
  EXPECT_EQ(stats.top_worst[0].id, id2);
  EXPECT_EQ(stats.top_worst[1].id, id4);
  EXPECT_EQ(stats.top_worst[2].id, id6);

  ASSERT_EQ(stats.top_best.size(), 3u);
  EXPECT_EQ(stats.top_best[0].id, id1);
  EXPECT_EQ(stats.top_best[1].id, id5);
  EXPECT_EQ(stats.top_best[2].id, id3);
}

TEST_F(TradeServiceTest, StatsByPlatformAndMethod) {
  // RUB-итоги: mock = 10 - 4 = 6 (2 сделки), bybit = 6 (1), okx = 6 (1).
  // При равной сумме сортировка по коду: bybit, mock, okx.
  seed_trade("mock", "RUB", "10", 1'000'000, std::string{"sber"});
  seed_trade("bybit", "RUB", "6", 1'000'000, std::string{"sber"});
  seed_trade("okx", "RUB", "6", 1'000'000, std::string{"sbp"});
  seed_trade("mock", "RUB", "-4", -1'000'000, std::nullopt);

  auto service = make_service();
  const auto result = service.stats(alice, Period::all);
  ASSERT_EQ(result.per_currency.size(), 1u);
  const auto& stats = result.per_currency[0];

  ASSERT_EQ(stats.by_platform.size(), 3u);
  EXPECT_EQ(stats.by_platform[0].platform_code, "bybit");
  EXPECT_EQ(stats.by_platform[0].count, 1u);
  EXPECT_EQ(stats.by_platform[0].sum_net_profit.to_string(2), "6.00");
  EXPECT_EQ(stats.by_platform[1].platform_code, "mock");
  EXPECT_EQ(stats.by_platform[1].count, 2u);
  EXPECT_EQ(stats.by_platform[1].sum_net_profit.to_string(2), "6.00");
  EXPECT_EQ(stats.by_platform[2].platform_code, "okx");
  EXPECT_EQ(stats.by_platform[2].count, 1u);

  ASSERT_EQ(stats.by_method.size(), 2u);
  EXPECT_EQ(stats.by_method[0].payment_method_code, "sber");
  EXPECT_EQ(stats.by_method[0].count, 2u);
  EXPECT_EQ(stats.by_method[0].sum_net_profit.to_string(2), "16.00");
  EXPECT_EQ(stats.by_method[1].payment_method_code, "sbp");
  EXPECT_EQ(stats.by_method[1].count, 1u);
  EXPECT_EQ(stats.by_method[1].sum_net_profit.to_string(2), "6.00");
}

TEST_F(TradeServiceTest, StatsFiltersByPeriodAndRejectsUnknownUser) {
  const auto now = std::chrono::system_clock::now();
  seed_trade("mock", "RUB", "3", 1'000'000, std::nullopt, now);
  seed_trade("mock", "RUB", "9", 1'000'000, std::nullopt,
             now - std::chrono::hours{24} * 40);

  auto service = make_service();
  const auto month = service.stats(alice, Period::month);
  ASSERT_EQ(month.per_currency.size(), 1u);
  EXPECT_EQ(month.per_currency[0].count, 1u);
  EXPECT_EQ(month.per_currency[0].total_net_profit.to_string(2), "3.00");

  const auto all = service.stats(alice, Period::all);
  ASSERT_EQ(all.per_currency.size(), 1u);
  EXPECT_EQ(all.per_currency[0].count, 2u);
  EXPECT_EQ(all.per_currency[0].total_net_profit.to_string(2), "12.00");

  const auto ghost_result = service.stats(ghost, Period::month);
  EXPECT_EQ(ghost_result.status, TradeServiceStatus::forbidden);
  EXPECT_TRUE(ghost_result.per_currency.empty());
}

TEST_F(TradeServiceTest, ExportEmptyHasBomHeaderAndNoRows) {
  auto service = make_service();
  const auto result = service.export_csv(alice);
  EXPECT_EQ(result.status, TradeServiceStatus::ok);
  EXPECT_EQ(result.rows, 0u);
  EXPECT_FALSE(result.warning.has_value());

  const std::string expected =
      "\xEF\xBB\xBF"
      "id,created_at,platform_code,asset,fiat,buy_price,sell_price,volume,fees,"
      "net_profit,net_profit_pct,payment_method_code,notes\r\n";
  EXPECT_EQ(result.csv, expected);
}

TEST_F(TradeServiceTest, ExportEscapesRfc4180AndFormatsColumns) {
  Trade trade;
  trade.user_id = kAliceUserId;
  trade.platform_code = "mock→okx";
  trade.asset = "USDT";
  trade.fiat = "RUB";
  trade.buy_price = DynamicMoney::parse("100", "RUB");
  trade.sell_price = DynamicMoney::parse("101", "RUB");
  trade.volume = DynamicMoney::parse("10", "USDT");
  trade.fees = DynamicMoney::from_minor(0, "RUB");
  trade.net_profit = DynamicMoney::parse("10", "RUB");
  trade.net_profit_pct = Percent::from_micro(1'000'000);
  trade.payment_method_code = std::string{"sber"};
  trade.notes = std::string{"note, \"quoted\"\nline"};
  trade.created_at = utc(2026, 12, 25, 10, 15, 0);
  repo.add(trade);

  auto service = make_service();
  const auto result = service.export_csv(alice);
  EXPECT_EQ(result.status, TradeServiceStatus::ok);
  EXPECT_EQ(result.rows, 1u);
  ASSERT_GE(result.csv.size(), 3u);
  EXPECT_EQ(result.csv.substr(0, 3), "\xEF\xBB\xBF");

  const std::string expected_row =
      "1,2026-12-25T10:15:00Z,mock→okx,USDT,RUB,100.00000000,101.00000000,10.00000000,"
      "0.00000000,10.00000000,1.000000,sber,\"note, \"\"quoted\"\"\nline\"\r\n";
  EXPECT_NE(result.csv.find(expected_row), std::string::npos) << result.csv;
}

TEST_F(TradeServiceTest, ExportUnknownUserIsForbidden) {
  auto service = make_service();
  const auto result = service.export_csv(ghost);
  EXPECT_EQ(result.status, TradeServiceStatus::forbidden);
  EXPECT_TRUE(result.csv.empty());
  EXPECT_EQ(result.rows, 0u);
}

TEST_F(TradeServiceTest, ExportLargeJournalSetsWarning) {
  for (int index = 0; index < 10001; ++index) {
    seed_trade("mock", "RUB", "1", 1'000'000);
  }
  auto service = make_service();
  const auto result = service.export_csv(alice);
  EXPECT_EQ(result.status, TradeServiceStatus::ok);
  EXPECT_EQ(result.rows, 10001u);
  EXPECT_TRUE(result.warning.has_value());
}
