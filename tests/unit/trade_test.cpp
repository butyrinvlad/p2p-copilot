#include <gtest/gtest.h>

#include <cstdint>
#include <string_view>

#include "p2p/domain/trade.hpp"

namespace {

using namespace p2p::domain;

DynamicMoney rub(std::string_view amount) { return DynamicMoney::parse(amount, "RUB"); }
DynamicMoney usdt(std::string_view amount) { return DynamicMoney::parse(amount, "USDT"); }

}  // namespace

TEST(TradeResult, BasicProfitAndPercent) {
  const auto result = calculate_trade_result(rub("90"), rub("92"), usdt("100"), rub("10"));

  // 92*100 - 90*100 - 10 = 190 RUB; 190 / 9000 * 100% = 2.111111...%
  EXPECT_EQ(result.net_profit.currency(), "RUB");
  EXPECT_EQ(result.net_profit.minor(), 19'000'000'000LL);
  EXPECT_EQ(result.net_profit.to_string(2), "190.00");
  EXPECT_EQ(result.net_profit_pct.micro(), 2'111'111);
  EXPECT_EQ(result.net_profit_pct.to_string(6), "2.111111");
}

TEST(TradeResult, NegativeResultAndPercent) {
  const auto result = calculate_trade_result(rub("100"), rub("95"), usdt("10"), rub("1"));

  // 950 - 1000 - 1 = -51 RUB; -51 / 1000 * 100% = -5.1%.
  EXPECT_EQ(result.net_profit.to_string(2), "-51.00");
  EXPECT_TRUE(result.net_profit.is_negative());
  EXPECT_TRUE(result.net_profit_pct.is_negative());
  EXPECT_EQ(result.net_profit_pct.micro(), -5'100'000);
  EXPECT_EQ(result.net_profit_pct.to_string(2), "-5.10");
}

TEST(TradeResult, FeesReduceProfit) {
  const auto without_fees = calculate_trade_result(rub("90"), rub("92"), usdt("100"), rub("0"));
  const auto with_fees = calculate_trade_result(rub("90"), rub("92"), usdt("100"), rub("25"));

  EXPECT_EQ(without_fees.net_profit.to_string(2), "200.00");
  EXPECT_EQ(with_fees.net_profit.to_string(2), "175.00");
  EXPECT_EQ(with_fees.net_profit_pct.micro(), 1'944'444);
}

TEST(TradeResult, PercentUsesHalfEvenRounding) {
  const auto one_unit = DynamicMoney::from_minor(detail::kScale, "USDT");

  // 1 / 512 * 100% = 0.1953125% -> 195312.5 micro -> half_even -> 195312.
  const auto even_tie = calculate_trade_result(DynamicMoney::from_minor(512, "RUB"),
                                               DynamicMoney::from_minor(513, "RUB"),
                                               one_unit, DynamicMoney::from_minor(0, "RUB"));
  EXPECT_EQ(even_tie.net_profit.minor(), 1);
  EXPECT_EQ(even_tie.net_profit_pct.micro(), 195'312);

  // 3 / 512 * 100% = 0.5859375% -> 585937.5 micro -> half_even -> 585938.
  const auto odd_tie = calculate_trade_result(DynamicMoney::from_minor(512, "RUB"),
                                              DynamicMoney::from_minor(515, "RUB"),
                                              one_unit, DynamicMoney::from_minor(0, "RUB"));
  EXPECT_EQ(odd_tie.net_profit.minor(), 3);
  EXPECT_EQ(odd_tie.net_profit_pct.micro(), 585'938);
}

TEST(TradeResult, VolumeCurrencyMayDifferFromFiat) {
  const auto result = calculate_trade_result(rub("90"), rub("92"), DynamicMoney::parse("100", "BTC"),
                                              rub("0"));
  EXPECT_EQ(result.net_profit.currency(), "RUB");
  EXPECT_EQ(result.net_profit.to_string(8), "200.00000000");
}

TEST(TradeResult, FiatCurrencyMismatchThrows) {
  EXPECT_THROW((void)calculate_trade_result(rub("90"), DynamicMoney::parse("92", "USDT"),
                                            usdt("100"), rub("10")),
               NumericError);
  EXPECT_THROW((void)calculate_trade_result(rub("90"), rub("92"), usdt("100"),
                                            DynamicMoney::parse("10", "USDT")),
               NumericError);
  EXPECT_THROW((void)calculate_trade_result(DynamicMoney::parse("90", "USDT"),
                                            DynamicMoney::parse("92", "USDT"), usdt("100"),
                                            rub("10")),
               NumericError);
}

TEST(TradeResult, RejectsNonPositiveInputs) {
  EXPECT_THROW((void)calculate_trade_result(rub("0"), rub("92"), usdt("100"), rub("10")),
               NumericError);
  EXPECT_THROW((void)calculate_trade_result(rub("90"), rub("0"), usdt("100"), rub("10")),
               NumericError);
  EXPECT_THROW((void)calculate_trade_result(rub("90"), rub("92"), usdt("0"), rub("10")),
               NumericError);
  EXPECT_THROW((void)calculate_trade_result(rub("-90"), rub("92"), usdt("100"), rub("10")),
               NumericError);
  EXPECT_THROW((void)calculate_trade_result(rub("90"), rub("92"), usdt("100"), rub("-1")),
               NumericError);
}

TEST(TradeResult, ZeroBuyCostThrows) {
  // Цена 1e-8 и объём 1e-8 дают стоимость покупки 1e-16 -> округляется в ноль.
  EXPECT_THROW((void)calculate_trade_result(DynamicMoney::from_minor(1, "RUB"),
                                            DynamicMoney::from_minor(1, "RUB"),
                                            DynamicMoney::from_minor(1, "USDT"),
                                            DynamicMoney::from_minor(0, "RUB")),
               NumericError);
}

TEST(TradeResult, PercentOutOfRangeThrows) {
  const auto one_unit = DynamicMoney::from_minor(detail::kScale, "USDT");
  const auto zero = DynamicMoney::from_minor(0, "RUB");

  // Стоимость покупки 1 minor; результат 10001 minor -> 1'000'100% > предела Percent.
  EXPECT_THROW((void)calculate_trade_result(DynamicMoney::from_minor(1, "RUB"),
                                            DynamicMoney::from_minor(10'002, "RUB"), one_unit,
                                            zero),
               NumericError);

  // Ровно предел (1'000'000%) ещё представим.
  const auto boundary = calculate_trade_result(DynamicMoney::from_minor(1, "RUB"),
                                               DynamicMoney::from_minor(10'001, "RUB"), one_unit,
                                               zero);
  EXPECT_EQ(boundary.net_profit.minor(), 10'000);
  EXPECT_EQ(boundary.net_profit_pct.micro(), Percent::kMaxMicro);
}

TEST(Trade, DefaultsAreEmpty) {
  const Trade trade;
  EXPECT_EQ(trade.id, 0);
  EXPECT_EQ(trade.user_id, 0);
  EXPECT_FALSE(trade.payment_method_code.has_value());
  EXPECT_FALSE(trade.notes.has_value());
  EXPECT_TRUE(trade.net_profit_pct.is_zero());
  EXPECT_EQ(trade.created_at, std::chrono::system_clock::time_point{});
}
