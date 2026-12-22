#include <gtest/gtest.h>

#include <cstddef>
#include <cstdint>
#include <string>
#include <vector>

#include "p2p/adapters/scanners/mock_provider.hpp"
#include "p2p/domain/ports/provider.hpp"

namespace {

using p2p::adapters::scanners::MockProvider;
using p2p::adapters::scanners::MockProviderOptions;
using p2p::domain::OfferQuery;
using p2p::domain::PaymentMethodKind;

OfferQuery default_query() { return OfferQuery{}; }

std::string describe(const p2p::domain::P2POffer& offer) {
  return offer.external_id + "|" + offer.platform_code + "|" +
         std::string{p2p::domain::to_string(offer.side)} + "|" + offer.price.to_string(8) + "|" +
         offer.limits.min_amount.to_string(8) + "|" + offer.limits.max_amount.to_string(8) + "|" +
         offer.limits.available.to_string(8) + "|" + offer.payment_method + "|" +
         std::to_string(offer.counterparty_rating) + "|" + std::to_string(offer.completed_orders) +
         "|" + std::to_string(offer.account_age_days);
}

std::vector<std::string> describe_all(const p2p::domain::ProviderSnapshot& snapshot) {
  std::vector<std::string> result;
  result.reserve(snapshot.offers.size());
  for (const auto& offer : snapshot.offers) result.push_back(describe(offer));
  return result;
}

}  // namespace

TEST(MockProvider, SameSeedProducesIdenticalSnapshot) {
  MockProvider first{MockProviderOptions{"mock", 42, 12}};
  MockProvider second{MockProviderOptions{"mock", 42, 12}};

  const auto left = first.fetch(default_query());
  const auto right = second.fetch(default_query());

  EXPECT_EQ(left.provider_code, "mock");
  EXPECT_EQ(left.asset, "USDT");
  EXPECT_EQ(left.fiat, "RUB");
  ASSERT_EQ(left.offers.size(), 12u);
  EXPECT_EQ(describe_all(left), describe_all(right));
}

TEST(MockProvider, FetchIsRepeatableWithinSameInstance) {
  MockProvider provider{MockProviderOptions{"mock", 7, 8}};

  const auto first = describe_all(provider.fetch(default_query()));
  const auto second = describe_all(provider.fetch(default_query()));

  EXPECT_EQ(first, second);
}

TEST(MockProvider, DifferentSeedProducesDifferentSnapshot) {
  MockProvider first{MockProviderOptions{"mock", 42, 12}};
  MockProvider second{MockProviderOptions{"mock", 43, 12}};

  EXPECT_NE(describe_all(first.fetch(default_query())), describe_all(second.fetch(default_query())));
}

TEST(MockProvider, AlternatesSidesAndFillsFields) {
  MockProvider provider{MockProviderOptions{"mock", 42, 7}};
  const auto snapshot = provider.fetch(default_query());

  ASSERT_EQ(snapshot.offers.size(), 7u);
  for (std::size_t index = 0; index < snapshot.offers.size(); ++index) {
    const auto& offer = snapshot.offers[index];

    EXPECT_EQ(offer.platform_code, "mock");
    const auto expected_side = index % 2 == 0 ? p2p::domain::OfferSide::buy
                                              : p2p::domain::OfferSide::sell;
    EXPECT_TRUE(offer.side == expected_side);
    EXPECT_FALSE(offer.external_id.empty());
    EXPECT_FALSE(offer.payment_method.empty());

    EXPECT_TRUE(offer.price.minor() > 0);
    EXPECT_TRUE(offer.limits.min_amount.minor() > 0);
    EXPECT_TRUE(offer.limits.max_amount.minor() >= offer.limits.min_amount.minor());
    EXPECT_TRUE(offer.limits.available.minor() > 0);

    EXPECT_GE(offer.counterparty_rating, 60);
    EXPECT_LE(offer.counterparty_rating, 100);
    EXPECT_GE(offer.completed_orders, 0);
    EXPECT_GE(offer.account_age_days, 0);
    EXPECT_LE(offer.account_age_days, 1499);
  }
}

TEST(MockProvider, BuySideIsCheaperThanSellSideOnAverage) {
  MockProvider provider{MockProviderOptions{"mock", 42, 100}};
  const auto snapshot = provider.fetch(default_query());

  long long buy_sum = 0;
  long long sell_sum = 0;
  long long buys = 0;
  long long sells = 0;

  for (const auto& offer : snapshot.offers) {
    const auto price_minor = static_cast<long long>(offer.price.minor());
    if (offer.side == p2p::domain::OfferSide::buy) {
      buy_sum += price_minor;
      ++buys;
    } else {
      sell_sum += price_minor;
      ++sells;
    }
  }

  ASSERT_GT(buys, 0);
  ASSERT_GT(sells, 0);
  EXPECT_LT(buy_sum / buys, sell_sum / sells);
}

TEST(MockProvider, ReturnsEmptySnapshotForUnsupportedPair) {
  MockProvider provider{MockProviderOptions{"mock", 42, 12}};

  OfferQuery wrong_asset;
  wrong_asset.asset = "BTC";
  EXPECT_TRUE(provider.fetch(wrong_asset).offers.empty());

  OfferQuery wrong_fiat;
  wrong_fiat.fiat = "USD";
  EXPECT_TRUE(provider.fetch(wrong_fiat).offers.empty());
}

TEST(MockProvider, ReturnsEmptySnapshotForForeignPlatform) {
  MockProvider provider{MockProviderOptions{"mock", 42, 12}};

  OfferQuery other_platform;
  other_platform.platform_code = "binance";
  EXPECT_TRUE(provider.fetch(other_platform).offers.empty());

  OfferQuery own_platform;
  own_platform.platform_code = "mock";
  EXPECT_FALSE(provider.fetch(own_platform).offers.empty());
}

TEST(MockProvider, ZeroOffersIsValid) {
  MockProvider provider{MockProviderOptions{"mock", 42, 0}};
  const auto snapshot = provider.fetch(default_query());

  EXPECT_TRUE(snapshot.offers.empty());
  EXPECT_EQ(snapshot.provider_code, "mock");
}

TEST(MockProvider, AllOffersHavePaymentMethodKind) {
  MockProvider provider{MockProviderOptions{"mock", 42, 12}};
  const auto snapshot = provider.fetch(default_query());

  ASSERT_FALSE(snapshot.offers.empty());
  for (const auto& offer : snapshot.offers) {
    EXPECT_NE(offer.payment_method_kind, PaymentMethodKind::unknown)
        << "code=" << offer.payment_method;
  }
}

TEST(MockProvider, PaymentMethodKindMapping) {
  MockProvider provider{MockProviderOptions{"mock", 42, 12}};
  const auto snapshot = provider.fetch(default_query());

  bool saw_bank = false;
  bool saw_psp = false;
  for (const auto& offer : snapshot.offers) {
    if (offer.payment_method == "sber" || offer.payment_method == "tinkoff") {
      EXPECT_EQ(offer.payment_method_kind, PaymentMethodKind::bank) << offer.payment_method;
      saw_bank = true;
    } else if (offer.payment_method == "sbp") {
      EXPECT_EQ(offer.payment_method_kind, PaymentMethodKind::psp) << offer.payment_method;
      saw_psp = true;
    } else {
      ADD_FAILURE() << "unexpected mock payment code: " << offer.payment_method;
    }
  }
  // Снимок из 12 ставок обязан покрыть оба вида, иначе тест ничего не проверил.
  EXPECT_TRUE(saw_bank);
  EXPECT_TRUE(saw_psp);
}
