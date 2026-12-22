#include <gtest/gtest.h>

#include <cstdint>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

#include "p2p/adapters/scanners/mock_provider.hpp"
#include "p2p/app/callbacks.hpp"
#include "p2p/app/scan_service.hpp"
#include "p2p/app/texts.hpp"
#include "p2p/app/update_router.hpp"
#include "p2p/domain/ports/provider.hpp"
#include "p2p/infra/app_services.hpp"
#include "support/fakes.hpp"

namespace {

using p2p::adapters::scanners::MockProvider;
using p2p::adapters::scanners::MockProviderOptions;
using p2p::app::IncomingUpdate;
using p2p::app::InlineButton;
using p2p::app::kMaxCallbackBytes;
using p2p::app::OutgoingMessage;
using p2p::app::parse_spread_callback;
using p2p::app::ScanService;
using p2p::app::ScanSettings;
using p2p::app::TextKey;
using p2p::app::UpdateRouter;
using p2p::app::tr;
using p2p::domain::OfferSide;

struct RouterFixture {
  p2p::test::FakeUserRepository users;
  p2p::test::FakeConsentRepository consents;
  p2p::test::FakeUpdateDedup dedup;
  p2p::infra::Sha256Hasher hasher;
  p2p::test::NullLogSink log;
};

IncomingUpdate scan_update(std::int64_t update_id, std::int64_t user_id) {
  IncomingUpdate update;
  update.update_id = update_id;
  update.chat_id = user_id;
  update.user_id = user_id;
  update.command = "/scan";
  return update;
}

IncomingUpdate callback_update(std::int64_t update_id, std::int64_t user_id, std::string data) {
  IncomingUpdate update;
  update.update_id = update_id;
  update.chat_id = user_id;
  update.user_id = user_id;
  update.is_callback = true;
  update.callback_data = std::move(data);
  return update;
}

std::vector<InlineButton> all_buttons(const OutgoingMessage& message) {
  std::vector<InlineButton> buttons;
  for (const auto& row : message.keyboard) {
    for (const auto& button : row) buttons.push_back(button);
  }
  return buttons;
}

// Провайдер с восемью способами оплаты — проверка обрезки кнопок фильтров до топ-6.
class ManyMethodsProvider final : public p2p::domain::IProvider {
 public:
  [[nodiscard]] std::string_view code() const noexcept override { return "mock"; }

  [[nodiscard]] p2p::domain::ProviderSnapshot fetch(
      const p2p::domain::OfferQuery&) override {
    p2p::domain::ProviderSnapshot snapshot;
    snapshot.provider_code = "mock";

    for (int index = 0; index < 8; ++index) {
      const std::string code(1, static_cast<char>('a' + index));

      p2p::domain::P2POffer buy;
      buy.external_id = "buy-" + code;
      buy.platform_code = "mock";
      buy.side = OfferSide::buy;
      buy.price = p2p::domain::Rub::parse("90");
      buy.limits = p2p::domain::OfferLimits{p2p::domain::Rub::parse("1000"),
                                            p2p::domain::Rub::parse("100000"),
                                            p2p::domain::Usdt::parse("5000")};
      buy.payment_method = code;
      snapshot.offers.push_back(buy);

      p2p::domain::P2POffer sell = buy;
      sell.external_id = "sell-" + code;
      sell.side = OfferSide::sell;
      sell.price = p2p::domain::Rub::parse("95");
      snapshot.offers.push_back(sell);
    }

    return snapshot;
  }
};

// В снимке есть способ оплаты, но нет ни одной полной пары «покупка → продажа»:
// фильтр по такому коду валиден, а выдача пуста — это отдельный текст, не «код устарел».
class BuyOnlyProvider final : public p2p::domain::IProvider {
 public:
  [[nodiscard]] std::string_view code() const noexcept override { return "mock"; }

  [[nodiscard]] p2p::domain::ProviderSnapshot fetch(
      const p2p::domain::OfferQuery&) override {
    p2p::domain::ProviderSnapshot snapshot;
    snapshot.provider_code = "mock";

    p2p::domain::P2POffer buy;
    buy.external_id = "buy-solo";
    buy.platform_code = "mock";
    buy.side = OfferSide::buy;
    buy.price = p2p::domain::Rub::parse("90");
    buy.limits = p2p::domain::OfferLimits{p2p::domain::Rub::parse("1000"),
                                          p2p::domain::Rub::parse("100000"),
                                          p2p::domain::Usdt::parse("5000")};
    buy.payment_method = "solo";
    snapshot.offers.push_back(buy);

    return snapshot;
  }
};

}  // namespace

TEST(ScanRouter, WithoutServiceReportsUnavailable) {
  RouterFixture fixture;
  UpdateRouter router{fixture.users, fixture.consents, fixture.dedup, fixture.hasher, fixture.log};

  const auto replies = router.handle(scan_update(1, 42));

  ASSERT_EQ(replies.size(), 1u);
  EXPECT_EQ(replies[0].text, std::string{tr(TextKey::scan_unavailable)});
  EXPECT_TRUE(replies[0].keyboard.empty());
}

TEST(ScanRouter, DisabledProviderGivesExplicitMessageAndNoButtons) {
  RouterFixture fixture;
  MockProvider provider{MockProviderOptions{"mock", 42, 6}};
  p2p::test::FakeOfferRepository offers;
  ScanService service{provider, offers, false, ScanSettings{}};
  UpdateRouter router{fixture.users, fixture.consents, fixture.dedup, fixture.hasher, fixture.log,
                      &service};

  const auto replies = router.handle(scan_update(1, 42));

  ASSERT_EQ(replies.size(), 1u);
  EXPECT_EQ(replies[0].text, std::string{tr(TextKey::scan_disabled)});
  EXPECT_TRUE(replies[0].keyboard.empty());
  EXPECT_TRUE(offers.snapshots.empty());
}

TEST(ScanRouter, EnabledProviderRendersCandidates) {
  RouterFixture fixture;
  MockProvider provider{MockProviderOptions{"mock", 42, 12}};
  p2p::test::FakeOfferRepository offers;
  ScanService service{provider, offers, true, ScanSettings{}};
  UpdateRouter router{fixture.users, fixture.consents, fixture.dedup, fixture.hasher, fixture.log,
                      &service};

  const auto replies = router.handle(scan_update(1, 42));

  ASSERT_EQ(replies.size(), 1u);
  EXPECT_NE(replies[0].text.find("покупка"), std::string::npos) << replies[0].text;
  EXPECT_NE(replies[0].text.find("USDT"), std::string::npos) << replies[0].text;
  EXPECT_EQ(offers.snapshots.size(), 1u);
}

TEST(ScanRouter, AddsDetailsAndFilterButtons) {
  RouterFixture fixture;
  MockProvider provider{MockProviderOptions{"mock", 42, 12}};
  p2p::test::FakeOfferRepository offers;
  ScanService service{provider, offers, true, ScanSettings{}};
  UpdateRouter router{fixture.users, fixture.consents, fixture.dedup, fixture.hasher, fixture.log,
                      &service};

  const auto replies = router.handle(scan_update(1, 42));
  ASSERT_EQ(replies.size(), 1u);

  const auto buttons = all_buttons(replies[0]);
  ASSERT_FALSE(buttons.empty());

  bool has_all = false;
  bool has_sber = false;
  bool has_tinkoff = false;
  bool has_sbp = false;
  int details = 0;

  for (const auto& button : buttons) {
    EXPECT_LE(button.callback_data.size(), kMaxCallbackBytes) << button.callback_data;

    if (button.callback_data == "scan:all") {
      has_all = true;
      EXPECT_EQ(button.text, "✓ " + std::string{tr(TextKey::btn_all_payments)});
    } else if (button.callback_data == "scan:pm:sber") {
      has_sber = true;
      EXPECT_EQ(button.text, "Сбербанк");
    } else if (button.callback_data == "scan:pm:tinkoff") {
      has_tinkoff = true;
      EXPECT_EQ(button.text, "Т-Банк");
    } else if (button.callback_data == "scan:pm:sbp") {
      has_sbp = true;
      EXPECT_EQ(button.text, "СБП");
    } else if (button.callback_data.rfind(p2p::app::kSpreadPrefix, 0) == 0) {
      ++details;
      EXPECT_NE(button.text.find(std::string{tr(TextKey::btn_details)}), std::string::npos)
          << button.text;

      const auto parsed = parse_spread_callback(button.callback_data);
      ASSERT_TRUE(parsed.has_value()) << button.callback_data;

      const auto buy = offers.find_by_id(parsed->buy_id);
      const auto sell = offers.find_by_id(parsed->sell_id);
      ASSERT_TRUE(buy.has_value()) << button.callback_data;
      ASSERT_TRUE(sell.has_value()) << button.callback_data;
      EXPECT_TRUE(buy->side == OfferSide::buy);
      EXPECT_TRUE(sell->side == OfferSide::sell);
    }
  }

  EXPECT_EQ(details, 3);
  EXPECT_TRUE(has_all);
  EXPECT_TRUE(has_sber);
  EXPECT_TRUE(has_tinkoff);
  EXPECT_TRUE(has_sbp);
}

TEST(ScanRouter, SkipsDetailsWhenOfferIdsMissing) {
  RouterFixture fixture;
  MockProvider provider{MockProviderOptions{"mock", 42, 12}};
  p2p::test::FakeOfferRepository offers;
  offers.assign_ids = false;
  ScanService service{provider, offers, true, ScanSettings{}};
  UpdateRouter router{fixture.users, fixture.consents, fixture.dedup, fixture.hasher, fixture.log,
                      &service};

  const auto replies = router.handle(scan_update(1, 42));
  ASSERT_EQ(replies.size(), 1u);

  bool has_details = false;
  bool has_all = false;
  for (const auto& button : all_buttons(replies[0])) {
    if (button.callback_data.rfind(p2p::app::kSpreadPrefix, 0) == 0) has_details = true;
    if (button.callback_data == "scan:all") has_all = true;
  }

  EXPECT_FALSE(has_details);
  EXPECT_TRUE(has_all);
  EXPECT_FALSE(fixture.log.warnings.empty());
}

TEST(ScanRouter, FilterButtonsAreCappedAtSixAndKeepActive) {
  RouterFixture fixture;
  ManyMethodsProvider provider;
  p2p::test::FakeOfferRepository offers;
  ScanService service{provider, offers, true, ScanSettings{}};
  UpdateRouter router{fixture.users, fixture.consents, fixture.dedup, fixture.hasher, fixture.log,
                      &service};

  auto update = scan_update(1, 42);
  update.args = {"h"};

  const auto replies = router.handle(update);
  ASSERT_EQ(replies.size(), 1u);

  std::vector<std::string> payment_callbacks;
  bool has_all = false;
  bool all_unmarked = false;
  bool active_marked = false;
  for (const auto& button : all_buttons(replies[0])) {
    if (button.callback_data == "scan:all") {
      has_all = true;
      all_unmarked = button.text == std::string{tr(TextKey::btn_all_payments)};
    }
    if (button.callback_data == "scan:pm:h") {
      active_marked = button.text == "✓ h";
    }
    if (button.callback_data.rfind(p2p::app::kScanFilterPrefix, 0) == 0) {
      payment_callbacks.push_back(button.callback_data);
    }
  }

  ASSERT_EQ(payment_callbacks.size(), 6u);
  EXPECT_EQ(payment_callbacks.front(), "scan:pm:h");
  EXPECT_TRUE(has_all);
  EXPECT_TRUE(all_unmarked);
  EXPECT_TRUE(active_marked);

  for (const auto& data : payment_callbacks) {
    EXPECT_LE(data.size(), kMaxCallbackBytes);
    EXPECT_NE(data, "scan:pm:f");
    EXPECT_NE(data, "scan:pm:g");
  }
}

TEST(ScanRouter, UnknownPaymentFilterGivesExplicitMessage) {
  RouterFixture fixture;
  MockProvider provider{MockProviderOptions{"mock", 42, 12}};
  p2p::test::FakeOfferRepository offers;
  ScanService service{provider, offers, true, ScanSettings{}};
  UpdateRouter router{fixture.users, fixture.consents, fixture.dedup, fixture.hasher, fixture.log,
                      &service};

  auto update = scan_update(1, 42);
  update.args = {"nope"};

  const auto replies = router.handle(update);

  ASSERT_EQ(replies.size(), 1u);
  EXPECT_EQ(replies[0].text, std::string{tr(TextKey::scan_filter_unknown)});
  EXPECT_TRUE(replies[0].keyboard.empty());
}

TEST(ScanRouter, KnownPaymentFilterWithoutPairsGivesNoDataMessage) {
  RouterFixture fixture;
  BuyOnlyProvider provider;
  p2p::test::FakeOfferRepository offers;
  ScanService service{provider, offers, true, ScanSettings{}};
  UpdateRouter router{fixture.users, fixture.consents, fixture.dedup, fixture.hasher, fixture.log,
                      &service};

  auto update = scan_update(1, 42);
  update.args = {"solo"};

  const auto replies = router.handle(update);

  ASSERT_EQ(replies.size(), 1u);
  EXPECT_EQ(replies[0].text, std::string{tr(TextKey::scan_filter_no_data)});
  EXPECT_TRUE(replies[0].keyboard.empty());
}

TEST(ScanCallbackRouter, AllCallbackRendersCandidatesWithButtons) {
  RouterFixture fixture;
  MockProvider provider{MockProviderOptions{"mock", 42, 12}};
  p2p::test::FakeOfferRepository offers;
  ScanService service{provider, offers, true, ScanSettings{}};
  UpdateRouter router{fixture.users, fixture.consents, fixture.dedup, fixture.hasher, fixture.log,
                      &service};

  const auto replies = router.handle(callback_update(1, 42, "scan:all"));

  ASSERT_EQ(replies.size(), 1u);
  EXPECT_NE(replies[0].text.find("покупка"), std::string::npos) << replies[0].text;
  EXPECT_FALSE(replies[0].keyboard.empty());
  EXPECT_EQ(offers.snapshots.size(), 1u);
}

TEST(ScanCallbackRouter, PaymentFilterShowsOnlyThatMethod) {
  RouterFixture fixture;
  MockProvider provider{MockProviderOptions{"mock", 42, 12}};
  p2p::test::FakeOfferRepository offers;
  ScanService service{provider, offers, true, ScanSettings{}};
  UpdateRouter router{fixture.users, fixture.consents, fixture.dedup, fixture.hasher, fixture.log,
                      &service};

  const auto replies = router.handle(callback_update(1, 42, "scan:pm:sber"));

  ASSERT_EQ(replies.size(), 1u);
  EXPECT_NE(replies[0].text.find("покупка"), std::string::npos) << replies[0].text;

  int details = 0;
  bool filtered_marked = false;
  bool all_unmarked = false;
  for (const auto& button : all_buttons(replies[0])) {
    if (button.callback_data == "scan:pm:sber") {
      filtered_marked = button.text == "✓ Сбербанк";
      continue;
    }
    if (button.callback_data == "scan:all") {
      all_unmarked = button.text == std::string{tr(TextKey::btn_all_payments)};
      continue;
    }
    if (button.callback_data.rfind(p2p::app::kSpreadPrefix, 0) != 0) continue;

    ++details;
    const auto parsed = parse_spread_callback(button.callback_data);
    ASSERT_TRUE(parsed.has_value());
    const auto buy = offers.find_by_id(parsed->buy_id);
    const auto sell = offers.find_by_id(parsed->sell_id);
    ASSERT_TRUE(buy.has_value());
    ASSERT_TRUE(sell.has_value());
    EXPECT_EQ(buy->payment_method, "sber");
    EXPECT_EQ(sell->payment_method, "sber");
  }

  EXPECT_GT(details, 0);
  EXPECT_TRUE(filtered_marked);
  EXPECT_TRUE(all_unmarked);
}

TEST(ScanCallbackRouter, UnknownPaymentCodeGivesExplicitMessage) {
  RouterFixture fixture;
  MockProvider provider{MockProviderOptions{"mock", 42, 12}};
  p2p::test::FakeOfferRepository offers;
  ScanService service{provider, offers, true, ScanSettings{}};
  UpdateRouter router{fixture.users, fixture.consents, fixture.dedup, fixture.hasher, fixture.log,
                      &service};

  const auto replies = router.handle(callback_update(1, 42, "scan:pm:nope"));

  ASSERT_EQ(replies.size(), 1u);
  EXPECT_EQ(replies[0].text, std::string{tr(TextKey::scan_filter_unknown)});
  EXPECT_TRUE(replies[0].keyboard.empty());
}

TEST(ScanCallbackRouter, KnownPaymentCodeWithoutPairsGivesNoDataMessage) {
  RouterFixture fixture;
  BuyOnlyProvider provider;
  p2p::test::FakeOfferRepository offers;
  ScanService service{provider, offers, true, ScanSettings{}};
  UpdateRouter router{fixture.users, fixture.consents, fixture.dedup, fixture.hasher, fixture.log,
                      &service};

  const auto replies = router.handle(callback_update(1, 42, "scan:pm:solo"));

  ASSERT_EQ(replies.size(), 1u);
  EXPECT_EQ(replies[0].text, std::string{tr(TextKey::scan_filter_no_data)});
  EXPECT_TRUE(replies[0].keyboard.empty());
}

TEST(ScanCallbackRouter, BrokenPayloadIsRejectedWithoutCrash) {
  RouterFixture fixture;
  MockProvider provider{MockProviderOptions{"mock", 42, 12}};
  p2p::test::FakeOfferRepository offers;
  ScanService service{provider, offers, true, ScanSettings{}};
  UpdateRouter router{fixture.users, fixture.consents, fixture.dedup, fixture.hasher, fixture.log,
                      &service};

  const std::vector<std::string> payloads = {
      "scan:pm:", "scan:pm:" + std::string(17, 'a'), "scan:xx:foo", "scan:all:foo",
      "scan:", "scan:pm:Sber", "scan:pm:sber-bank"};

  std::int64_t update_id = 1;
  for (const auto& payload : payloads) {
    const auto replies = router.handle(callback_update(update_id++, 42, payload));
    ASSERT_EQ(replies.size(), 1u) << payload;
    EXPECT_EQ(replies[0].text, std::string{tr(TextKey::scan_invalid)}) << payload;
    EXPECT_TRUE(replies[0].keyboard.empty()) << payload;
  }
}

TEST(ScanCallbackRouter, WithoutServiceReportsUnavailable) {
  RouterFixture fixture;
  UpdateRouter router{fixture.users, fixture.consents, fixture.dedup, fixture.hasher, fixture.log};

  const auto replies = router.handle(callback_update(1, 42, "scan:all"));

  ASSERT_EQ(replies.size(), 1u);
  EXPECT_EQ(replies[0].text, std::string{tr(TextKey::scan_unavailable)});
}

TEST(ScanCallbackRouter, DisabledProviderGivesDisabledMessage) {
  RouterFixture fixture;
  MockProvider provider{MockProviderOptions{"mock", 42, 12}};
  p2p::test::FakeOfferRepository offers;
  ScanService service{provider, offers, false, ScanSettings{}};
  UpdateRouter router{fixture.users, fixture.consents, fixture.dedup, fixture.hasher, fixture.log,
                      &service};

  const auto replies = router.handle(callback_update(1, 42, "scan:pm:sber"));

  ASSERT_EQ(replies.size(), 1u);
  EXPECT_EQ(replies[0].text, std::string{tr(TextKey::scan_disabled)});
}
