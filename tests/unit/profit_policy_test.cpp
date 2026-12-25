#include <gtest/gtest.h>

#include <filesystem>
#include <fstream>
#include <stdexcept>
#include <string>
#include <vector>

#include "p2p/domain/profit.hpp"

#ifndef P2P_GOLDEN_DIR
#define P2P_GOLDEN_DIR "tests/golden"
#endif

namespace {

using namespace p2p::domain;

struct GoldenCase {
  std::string name;
  std::string buy_price;
  std::string sell_price;
  std::string amount;
  std::string fee_buy;
  std::string fee_sell;
  std::string pay_buy;
  std::string pay_sell;
  std::string slip_buy;
  std::string slip_sell;
  std::string buy_cost;
  std::string sell_proceeds;
  std::string exchange_fees;
  std::string payment_fees;
  std::string gross_profit;
  std::string total_fees;
  std::string net_profit;
  std::string net_pct;
  std::string break_even;
  std::string profitable;
};

std::vector<std::string> split_csv(const std::string& line) {
  std::vector<std::string> fields;
  std::string current;

  for (const char symbol : line) {
    if (symbol == ',') {
      fields.push_back(current);
      current.clear();
    } else if (symbol != '\r') {
      current.push_back(symbol);
    }
  }
  fields.push_back(current);
  return fields;
}

std::vector<GoldenCase> load_cases() {
  const auto path = std::filesystem::path{P2P_GOLDEN_DIR} / "profit_policy" / "cases.csv";
  std::ifstream input{path};
  if (!input) return {};

  std::vector<GoldenCase> cases;
  std::string line;
  bool header_skipped = false;

  while (std::getline(input, line)) {
    if (line.empty()) continue;
    if (!header_skipped) {
      header_skipped = true;
      continue;
    }

    const auto fields = split_csv(line);
    if (fields.size() != 20) continue;

    cases.push_back(GoldenCase{fields[0],  fields[1],  fields[2],  fields[3],  fields[4],
                               fields[5],  fields[6],  fields[7],  fields[8],  fields[9],
                               fields[10], fields[11], fields[12], fields[13], fields[14],
                               fields[15], fields[16], fields[17], fields[18], fields[19]});
  }

  return cases;
}

ProfitParams params_from(const GoldenCase& item) {
  ProfitParams params;
  params.exchange_fee_buy = Percent::from_percent(item.fee_buy);
  params.exchange_fee_sell = Percent::from_percent(item.fee_sell);
  params.payment_fee_buy = Percent::from_percent(item.pay_buy);
  params.payment_fee_sell = Percent::from_percent(item.pay_sell);
  params.slippage_buy = Percent::from_percent(item.slip_buy);
  params.slippage_sell = Percent::from_percent(item.slip_sell);
  return params;
}

class ProfitGolden : public ::testing::TestWithParam<GoldenCase> {};

}  // namespace

TEST(ProfitGoldenTable, IsPresentAndComplete) {
  const auto cases = load_cases();
  EXPECT_GE(cases.size(), 20u) << "golden table is missing or truncated: " << P2P_GOLDEN_DIR;
}

TEST_P(ProfitGolden, MatchesGolden) {
  const auto& item = GetParam();

  const ProfitInput input{Rub::parse(item.buy_price), Rub::parse(item.sell_price),
                          Usdt::parse(item.amount)};
  const auto result = calculate_profit(input, params_from(item));

  EXPECT_EQ(result.buy_cost.to_string(8), item.buy_cost) << item.name;
  EXPECT_EQ(result.sell_proceeds.to_string(8), item.sell_proceeds) << item.name;
  EXPECT_EQ(result.exchange_fees.to_string(8), item.exchange_fees) << item.name;
  EXPECT_EQ(result.payment_fees.to_string(8), item.payment_fees) << item.name;
  EXPECT_EQ(result.gross_profit.to_string(8), item.gross_profit) << item.name;
  EXPECT_EQ(result.total_fees.to_string(8), item.total_fees) << item.name;
  EXPECT_EQ(result.net_profit.to_string(8), item.net_profit) << item.name;
  EXPECT_EQ(result.net_profit_pct.to_string(6), item.net_pct) << item.name;
  EXPECT_EQ(result.break_even_sell_price.to_string(8), item.break_even) << item.name;
  EXPECT_EQ(result.is_profitable, item.profitable == "true") << item.name;

  // ADR-012: риск в деньги не подмешивается.
  EXPECT_TRUE(result.risk_cost.is_zero()) << item.name;
}

INSTANTIATE_TEST_SUITE_P(Golden, ProfitGolden, ::testing::ValuesIn(load_cases()),
                         [](const ::testing::TestParamInfo<GoldenCase>& param_info) {
                           return param_info.param.name;
                         });

TEST(ProfitPolicy, RejectsInvalidParams) {
  const ProfitInput input{Rub::parse("90"), Rub::parse("93"), Usdt::from_units(1000)};

  ProfitParams negative_fee;
  negative_fee.exchange_fee_buy = Percent::from_percent("-1");
  EXPECT_THROW((void)calculate_profit(input, negative_fee), std::invalid_argument);

  ProfitParams fee_over_hundred;
  fee_over_hundred.exchange_fee_sell = Percent::from_percent("100");
  EXPECT_THROW((void)calculate_profit(input, fee_over_hundred), std::invalid_argument);

  ProfitParams sell_side_overflow;
  sell_side_overflow.exchange_fee_sell = Percent::from_percent("60");
  sell_side_overflow.payment_fee_sell = Percent::from_percent("40");
  EXPECT_THROW((void)calculate_profit(input, sell_side_overflow), std::invalid_argument);
}

TEST(ProfitPolicy, RejectsNegativeInputs) {
  const ProfitParams params;

  const ProfitInput negative_buy{Rub::parse("-1"), Rub::parse("93"), Usdt::from_units(1)};
  EXPECT_THROW((void)calculate_profit(negative_buy, params), std::invalid_argument);

  const ProfitInput negative_amount{Rub::parse("90"), Rub::parse("93"), Usdt::from_units(-1)};
  EXPECT_THROW((void)calculate_profit(negative_amount, params), std::invalid_argument);
}

TEST(ProfitPolicy, ZeroAmountGivesZeroResult) {
  const ProfitInput input{Rub::parse("90"), Rub::parse("93"), Usdt{}};
  const auto result = calculate_profit(input, ProfitParams{});

  EXPECT_TRUE(result.buy_cost.is_zero());
  EXPECT_TRUE(result.net_profit.is_zero());
  EXPECT_TRUE(result.net_profit_pct.is_zero());
  EXPECT_TRUE(result.break_even_sell_price.is_zero());
  EXPECT_FALSE(result.is_profitable);
}
