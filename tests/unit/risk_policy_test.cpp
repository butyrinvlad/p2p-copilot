#include <gtest/gtest.h>

#include <filesystem>
#include <fstream>
#include <stdexcept>
#include <string>
#include <vector>

#include "p2p/domain/risk.hpp"

#ifndef P2P_GOLDEN_DIR
#define P2P_GOLDEN_DIR "tests/golden"
#endif

namespace {

using namespace p2p::domain;

struct RiskGoldenCase {
  int rating{0};
  int orders{0};
  int age{0};
  std::string kind;
  int blacklist_flag{0};
  int expected_score{0};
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

std::vector<RiskGoldenCase> load_cases() {
  // Как и ProfitPolicy: путь <P2P_GOLDEN_DIR>/risk_score/cases.csv.
  const auto path = std::filesystem::path{P2P_GOLDEN_DIR} / "risk_score" / "cases.csv";
  std::ifstream input{path};
  if (!input) return {};

  std::vector<RiskGoldenCase> cases;
  std::string line;
  bool header_skipped = false;

  while (std::getline(input, line)) {
    if (line.empty()) continue;
    if (!header_skipped) {
      header_skipped = true;
      continue;
    }

    const auto fields = split_csv(line);
    if (fields.size() != 6) continue;

    try {
      cases.push_back(RiskGoldenCase{std::stoi(fields[0]), std::stoi(fields[1]),
                                     std::stoi(fields[2]), fields[3], std::stoi(fields[4]),
                                     std::stoi(fields[5])});
    } catch (const std::exception&) {
      // Битые строки не роняют загрузку; их поймает проверка полноты таблицы.
    }
  }

  return cases;
}

class RiskGolden : public ::testing::TestWithParam<RiskGoldenCase> {};

}  // namespace

TEST(RiskGoldenTable, IsPresentAndComplete) {
  const auto cases = load_cases();
  EXPECT_GE(cases.size(), 20u) << "risk golden table is missing or truncated: " << P2P_GOLDEN_DIR;
}

TEST_P(RiskGolden, MatchesGolden) {
  const auto& item = GetParam();
  const RiskInput input{item.rating, item.orders, item.age,
                        payment_method_kind_from_string(item.kind), item.blacklist_flag != 0};
  const auto score = RiskPolicy::calculate(input);

  EXPECT_EQ(score.value, item.expected_score);
  EXPECT_EQ(score.factors.rating + score.factors.orders + score.factors.age + score.factors.payment,
            score.value);
  EXPECT_GE(score.value, 0);
  EXPECT_LE(score.value, 100);
}

INSTANTIATE_TEST_SUITE_P(Golden, RiskGolden, ::testing::ValuesIn(load_cases()),
                         [](const ::testing::TestParamInfo<RiskGoldenCase>& param_info) {
                           return "case_" + std::to_string(param_info.index);
                         });

TEST(RiskPolicyTest, FactorsMatchAdrExample) {
  const auto score =
      RiskPolicy::calculate(RiskInput{85, 120, 400, PaymentMethodKind::bank, false});

  EXPECT_EQ(score.value, 20);
  EXPECT_EQ(score.factors.rating, 15);
  EXPECT_EQ(score.factors.orders, 0);
  EXPECT_EQ(score.factors.age, 0);
  EXPECT_EQ(score.factors.payment, 5);
}

TEST(RiskPolicyTest, BlacklistNeverLowersPaymentRisk) {
  const auto bank_without =
      RiskPolicy::calculate(RiskInput{100, 50, 180, PaymentMethodKind::bank, false});
  const auto bank_with =
      RiskPolicy::calculate(RiskInput{100, 50, 180, PaymentMethodKind::bank, true});
  EXPECT_EQ(bank_without.factors.payment, 5);
  EXPECT_EQ(bank_with.factors.payment, 20);

  const auto crypto_without =
      RiskPolicy::calculate(RiskInput{100, 50, 180, PaymentMethodKind::crypto, false});
  const auto crypto_with =
      RiskPolicy::calculate(RiskInput{100, 50, 180, PaymentMethodKind::crypto, true});
  EXPECT_EQ(crypto_without.factors.payment, 20);
  EXPECT_EQ(crypto_with.factors.payment, 20);
  EXPECT_EQ(crypto_without.value, crypto_with.value);
}

TEST(RiskPolicyTest, ClampsOutOfRangeAndUnknownInputs) {
  const auto high =
      RiskPolicy::calculate(RiskInput{250, 1000, 10000, PaymentMethodKind::unknown, false});
  EXPECT_EQ(high.factors.rating, 0);
  EXPECT_EQ(high.factors.orders, 0);
  EXPECT_EQ(high.factors.age, 0);
  EXPECT_EQ(high.factors.payment, 20);

  const auto low =
      RiskPolicy::calculate(RiskInput{-50, -1, -1, PaymentMethodKind::bank, false});
  EXPECT_EQ(low.factors.rating, 40);
  EXPECT_EQ(low.factors.orders, 20);
  EXPECT_EQ(low.factors.age, 20);
  EXPECT_EQ(low.factors.payment, 5);
}

TEST(PaymentMethodKindTest, ParsesKnownValuesAndFallsBackToUnknown) {
  EXPECT_EQ(payment_method_kind_from_string("bank"), PaymentMethodKind::bank);
  EXPECT_EQ(payment_method_kind_from_string("psp"), PaymentMethodKind::psp);
  EXPECT_EQ(payment_method_kind_from_string("cash"), PaymentMethodKind::cash);
  EXPECT_EQ(payment_method_kind_from_string("crypto"), PaymentMethodKind::crypto);
  EXPECT_EQ(payment_method_kind_from_string("unknown"), PaymentMethodKind::unknown);
  EXPECT_EQ(payment_method_kind_from_string("SBER"), PaymentMethodKind::unknown);
  EXPECT_EQ(payment_method_kind_from_string(""), PaymentMethodKind::unknown);

  EXPECT_EQ(to_string(PaymentMethodKind::bank), "bank");
  EXPECT_EQ(to_string(PaymentMethodKind::crypto), "crypto");
  EXPECT_EQ(to_string(PaymentMethodKind::unknown), "unknown");
}
