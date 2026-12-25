#include <gtest/gtest.h>

#include <chrono>
#include <cstdint>
#include <optional>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

#include "p2p/adapters/scanners/mock_provider.hpp"
#include "p2p/app/callbacks.hpp"
#include "p2p/app/disclaimer.hpp"
#include "p2p/app/journal_fsm.hpp"
#include "p2p/app/scan_service.hpp"
#include "p2p/app/texts.hpp"
#include "p2p/app/trade_service.hpp"
#include "p2p/app/update_router.hpp"
#include "support/fakes.hpp"

namespace {

using namespace p2p::domain;
using namespace p2p::app;
using namespace p2p::test;

using p2p::adapters::scanners::MockProvider;
using p2p::adapters::scanners::MockProviderOptions;

constexpr std::int64_t kUserId = 42;

std::string fmt(TextKey key, std::initializer_list<std::string> args) {
  const std::string_view pattern = tr(key);
  std::string result;
  auto arg = args.begin();
  std::size_t pos = 0;
  while (pos < pattern.size()) {
    const auto placeholder = pattern.find("{}", pos);
    if (placeholder == std::string_view::npos || arg == args.end()) {
      result.append(pattern.substr(pos));
      break;
    }
    result.append(pattern.substr(pos, placeholder - pos));
    result.append(*arg);
    ++arg;
    pos = placeholder + 2;
  }
  return result;
}

const InlineButton* find_button(const OutgoingMessage& message, std::string_view callback_data) {
  for (const auto& row : message.keyboard) {
    for (const auto& button : row) {
      if (button.callback_data == callback_data) return &button;
    }
  }
  return nullptr;
}

bool has_button(const OutgoingMessage& message, std::string_view text,
                std::string_view callback_data) {
  for (const auto& row : message.keyboard) {
    for (const auto& button : row) {
      if (button.text == text && button.callback_data == callback_data) return true;
    }
  }
  return false;
}

P2POffer make_offer(std::int64_t id, std::int64_t snapshot_id, std::string platform, OfferSide side,
                    std::string_view price, std::string method = "sber") {
  P2POffer offer;
  offer.id = id;
  offer.snapshot_id = snapshot_id;
  offer.external_id = "ext-" + std::to_string(id);
  offer.platform_code = std::move(platform);
  offer.side = side;
  offer.price = Rub::parse(price);
  offer.limits = OfferLimits{Rub::parse("1000"), Rub::parse("1000000"), Usdt::parse("1000")};
  offer.payment_method = std::move(method);
  offer.counterparty_rating = 90;
  offer.completed_orders = 100;
  offer.account_age_days = 200;
  return offer;
}

IncomingUpdate command_update(std::int64_t update_id, ExternalUserId user, std::string command,
                              std::vector<std::string> args = {}) {
  IncomingUpdate update;
  update.update_id = update_id;
  update.chat_id = user;
  update.user_id = user;
  update.command = std::move(command);
  update.args = std::move(args);
  return update;
}

IncomingUpdate text_update(std::int64_t update_id, ExternalUserId user, std::string text) {
  IncomingUpdate update;
  update.update_id = update_id;
  update.chat_id = user;
  update.user_id = user;
  update.text = std::move(text);
  return update;
}

IncomingUpdate callback_update(std::int64_t update_id, ExternalUserId user, std::string data) {
  IncomingUpdate update;
  update.update_id = update_id;
  update.chat_id = user;
  update.user_id = user;
  update.is_callback = true;
  update.callback_data = std::move(data);
  return update;
}

struct JournalFixture {
  FakeUserRepository users;
  FakeConsentRepository consents;
  FakeUpdateDedup dedup;
  FakeHasher hasher;
  NullLogSink log;
  FakeTradeRepository trades;
  FakeOfferRepository offers;
  JournalFsm fsm;

  std::string disclaimer_sha;
  TradeService trade_service;

  ExternalUserId alice{1001};
  ExternalUserId bob{1002};
  ExternalUserId stranger{9999};

  JournalFixture()
      : disclaimer_sha(hasher.sha256(current_disclaimer().text)),
        trade_service(trades, users, consents, hasher, disclaimer_sha) {
    users.add_user(alice, kUserId, UserRole::user);
    users.add_user(bob, kUserId + 1, UserRole::user);
    consents.grant(alice, std::nullopt, ConsentDocument::risk_disclaimer,
                   ConsentVersion{"v1", disclaimer_sha});
  }

  UpdateRouter make_router(ScanService* scans = nullptr) {
    return UpdateRouter{users, consents, dedup, hasher, log, scans, nullptr, nullptr,
                        &trade_service, &fsm, &offers};
  }

  std::int64_t seed_trade(std::string platform, std::string_view net_profit,
                          std::int64_t pct_micro,
                          std::optional<std::string> method = std::nullopt) {
    Trade trade;
    trade.user_id = kUserId;
    trade.platform_code = std::move(platform);
    trade.asset = "USDT";
    trade.fiat = "RUB";
    trade.buy_price = DynamicMoney::parse("1", "RUB");
    trade.sell_price = DynamicMoney::parse("1", "RUB");
    trade.volume = DynamicMoney::parse("1", "USDT");
    trade.fees = DynamicMoney::from_minor(0, "RUB");
    trade.net_profit = DynamicMoney::parse(net_profit, "RUB");
    trade.net_profit_pct = Percent::from_micro(pct_micro);
    trade.payment_method_code = std::move(method);
    trade.created_at = std::chrono::system_clock::now();
    return trades.add(trade);
  }
};

}  // namespace

TEST(JournalRouter, UsageAndUnavailableWithoutServices) {
  JournalFixture fixture;
  UpdateRouter router{fixture.users, fixture.consents, fixture.dedup, fixture.hasher, fixture.log};

  auto replies = router.handle(command_update(1, fixture.alice, "/journal"));
  ASSERT_EQ(replies.size(), 1u);
  EXPECT_EQ(replies[0].text, std::string{tr(TextKey::journal_usage)});

  replies = router.handle(command_update(2, fixture.alice, "/journal", {"unknown"}));
  ASSERT_EQ(replies.size(), 1u);
  EXPECT_EQ(replies[0].text, std::string{tr(TextKey::journal_usage)});

  for (const std::string sub : {"add", "list", "stats", "export"}) {
    replies = router.handle(command_update(3 + static_cast<int>(sub.size()), fixture.alice,
                                           "/journal", {sub}));
    ASSERT_EQ(replies.size(), 1u) << sub;
    EXPECT_EQ(replies[0].text, std::string{tr(TextKey::journal_unavailable)}) << sub;
  }
}

TEST(JournalRouter, TextWithoutDraftIsIgnored) {
  JournalFixture fixture;
  auto router = fixture.make_router();

  const auto replies = router.handle(text_update(1, fixture.alice, "hello"));
  EXPECT_TRUE(replies.empty());
  EXPECT_FALSE(fixture.fsm.get(fixture.alice).has_value());
}

TEST(JournalRouter, AddRequiresConsent) {
  JournalFixture fixture;
  auto router = fixture.make_router();

  auto replies = router.handle(command_update(1, fixture.bob, "/journal", {"add"}));
  ASSERT_EQ(replies.size(), 1u);
  EXPECT_EQ(replies[0].text, std::string{tr(TextKey::journal_add_consent_required)});
  EXPECT_FALSE(fixture.fsm.get(fixture.bob).has_value());

  replies = router.handle(command_update(2, fixture.stranger, "/journal", {"add"}));
  ASSERT_EQ(replies.size(), 1u);
  EXPECT_EQ(replies[0].text, std::string{tr(TextKey::journal_add_consent_required)});
}

TEST(JournalRouter, FsmWalkFromCommandToConfirmAndSave) {
  JournalFixture fixture;
  auto router = fixture.make_router();
  std::int64_t update_id = 1;

  auto replies = router.handle(command_update(update_id++, fixture.alice, "/journal", {"add"}));
  ASSERT_EQ(replies.size(), 1u);
  EXPECT_EQ(replies[0].text, std::string{tr(TextKey::journal_add_ask_platform)});
  ASSERT_TRUE(fixture.fsm.get(fixture.alice).has_value());
  EXPECT_EQ(fixture.fsm.get(fixture.alice)->step, JournalStep::platform);

  replies = router.handle(text_update(update_id++, fixture.alice, "mock"));
  EXPECT_EQ(replies[0].text, std::string{tr(TextKey::journal_add_ask_asset)});

  replies = router.handle(text_update(update_id++, fixture.alice, "usdt"));
  EXPECT_EQ(replies[0].text, std::string{tr(TextKey::journal_add_ask_fiat)});
  EXPECT_EQ(fixture.fsm.get(fixture.alice)->asset, "USDT");

  replies = router.handle(text_update(update_id++, fixture.alice, "rub"));
  EXPECT_EQ(replies[0].text, fmt(TextKey::journal_add_ask_buy_price, {"RUB"}));
  EXPECT_EQ(fixture.fsm.get(fixture.alice)->fiat, "RUB");

  replies = router.handle(text_update(update_id++, fixture.alice, "92.5"));
  EXPECT_EQ(replies[0].text, fmt(TextKey::journal_add_ask_sell_price, {"RUB"}));

  replies = router.handle(text_update(update_id++, fixture.alice, "93.1"));
  EXPECT_EQ(replies[0].text, fmt(TextKey::journal_add_ask_volume, {"USDT"}));

  replies = router.handle(text_update(update_id++, fixture.alice, "10"));
  EXPECT_EQ(replies[0].text, fmt(TextKey::journal_add_ask_fees, {"RUB"}));

  replies = router.handle(text_update(update_id++, fixture.alice, "1"));
  EXPECT_EQ(replies[0].text, std::string{tr(TextKey::journal_add_ask_payment_method)});
  ASSERT_TRUE(fixture.fsm.get(fixture.alice).has_value());
  EXPECT_EQ(fixture.fsm.get(fixture.alice)->step, JournalStep::payment_method);
  ASSERT_NE(find_button(replies[0], "journal:skip"), nullptr);
  EXPECT_EQ(find_button(replies[0], "journal:keep"), nullptr);

  replies = router.handle(text_update(update_id++, fixture.alice, "sber"));
  EXPECT_EQ(replies[0].text, std::string{tr(TextKey::journal_add_ask_notes)});
  ASSERT_NE(find_button(replies[0], "journal:skip"), nullptr);

  replies = router.handle(text_update(update_id++, fixture.alice, "test note"));
  EXPECT_NE(replies[0].text.find(std::string{tr(TextKey::journal_add_ask_confirm)}),
            std::string::npos);
  EXPECT_NE(replies[0].text.find("mock"), std::string::npos);
  EXPECT_NE(replies[0].text.find("USDT/RUB"), std::string::npos);
  EXPECT_NE(replies[0].text.find("92.50"), std::string::npos);
  EXPECT_NE(replies[0].text.find("93.10"), std::string::npos);
  EXPECT_NE(replies[0].text.find("test note"), std::string::npos);
  ASSERT_NE(find_button(replies[0], "journal:confirm:yes"), nullptr);
  ASSERT_NE(find_button(replies[0], "journal:confirm:no"), nullptr);

  const auto draft = fixture.fsm.get(fixture.alice);
  ASSERT_TRUE(draft.has_value());
  EXPECT_EQ(draft->step, JournalStep::confirm);
  EXPECT_EQ(draft->platform_code, "mock");
  EXPECT_EQ(draft->asset, "USDT");
  EXPECT_EQ(draft->fiat, "RUB");
  EXPECT_EQ(draft->payment_method_code, std::string{"sber"});
  EXPECT_EQ(draft->notes, std::string{"test note"});

  replies = router.handle(callback_update(update_id++, fixture.alice, "journal:confirm:yes"));
  ASSERT_EQ(replies.size(), 1u);
  EXPECT_EQ(replies[0].text, "Сделка #1 сохранена.");
  EXPECT_FALSE(fixture.fsm.get(fixture.alice).has_value());
  ASSERT_EQ(fixture.trades.trades_.size(), 1u);

  const auto& saved = fixture.trades.trades_.back();
  EXPECT_EQ(saved.user_id, kUserId);
  EXPECT_EQ(saved.platform_code, "mock");
  EXPECT_EQ(saved.asset, "USDT");
  EXPECT_EQ(saved.fiat, "RUB");
  EXPECT_EQ(saved.net_profit.to_string(2), "5.00");
  EXPECT_EQ(saved.net_profit_pct.micro(), 540'541);
  EXPECT_EQ(saved.payment_method_code, std::string{"sber"});
  EXPECT_EQ(saved.notes, std::string{"test note"});
}

TEST(JournalRouter, FsmInvalidInputsKeepStepAndAllowRetry) {
  JournalFixture fixture;
  auto router = fixture.make_router();
  std::int64_t update_id = 1;
  (void)router.handle(command_update(update_id++, fixture.alice, "/journal", {"add"}));

  auto replies = router.handle(text_update(update_id++, fixture.alice, "Mock"));
  EXPECT_EQ(replies[0].text, std::string{tr(TextKey::journal_add_invalid_platform)});
  EXPECT_EQ(fixture.fsm.get(fixture.alice)->step, JournalStep::platform);

  (void)router.handle(text_update(update_id++, fixture.alice, "mock"));
  replies = router.handle(text_update(update_id++, fixture.alice, "U"));
  EXPECT_EQ(replies[0].text, std::string{tr(TextKey::journal_add_invalid_asset)});
  EXPECT_EQ(fixture.fsm.get(fixture.alice)->step, JournalStep::asset);

  (void)router.handle(text_update(update_id++, fixture.alice, "USDT"));
  (void)router.handle(text_update(update_id++, fixture.alice, "RUB"));

  replies = router.handle(text_update(update_id++, fixture.alice, "0"));
  EXPECT_EQ(replies[0].text, std::string{tr(TextKey::journal_add_invalid_price)});
  replies = router.handle(text_update(update_id++, fixture.alice, "abc"));
  EXPECT_EQ(replies[0].text, std::string{tr(TextKey::journal_add_invalid_price)});
  EXPECT_EQ(fixture.fsm.get(fixture.alice)->step, JournalStep::buy_price);

  (void)router.handle(text_update(update_id++, fixture.alice, "100"));
  replies = router.handle(text_update(update_id++, fixture.alice, "-5"));
  EXPECT_EQ(replies[0].text, std::string{tr(TextKey::journal_add_invalid_price)});
  EXPECT_EQ(fixture.fsm.get(fixture.alice)->step, JournalStep::sell_price);

  (void)router.handle(text_update(update_id++, fixture.alice, "101"));
  replies = router.handle(text_update(update_id++, fixture.alice, "0"));
  EXPECT_EQ(replies[0].text, std::string{tr(TextKey::journal_add_invalid_volume)});
  EXPECT_EQ(fixture.fsm.get(fixture.alice)->step, JournalStep::volume);

  (void)router.handle(text_update(update_id++, fixture.alice, "10"));
  replies = router.handle(text_update(update_id++, fixture.alice, "-1"));
  EXPECT_EQ(replies[0].text, std::string{tr(TextKey::journal_add_invalid_fees)});
  EXPECT_EQ(fixture.fsm.get(fixture.alice)->step, JournalStep::fees);

  replies = router.handle(text_update(update_id++, fixture.alice, "0"));
  EXPECT_EQ(fixture.fsm.get(fixture.alice)->step, JournalStep::payment_method);
  replies = router.handle(text_update(update_id++, fixture.alice, "BAD!"));
  EXPECT_EQ(replies[0].text, std::string{tr(TextKey::journal_add_invalid_payment_method)});
  EXPECT_EQ(fixture.fsm.get(fixture.alice)->step, JournalStep::payment_method);

  (void)router.handle(text_update(update_id++, fixture.alice, "sber"));
  replies = router.handle(text_update(update_id++, fixture.alice, std::string(501, 'x')));
  EXPECT_EQ(replies[0].text, std::string{tr(TextKey::journal_add_invalid_notes)});
  EXPECT_EQ(fixture.fsm.get(fixture.alice)->step, JournalStep::notes);

  replies = router.handle(callback_update(update_id++, fixture.alice, "journal:skip"));
  EXPECT_NE(replies[0].text.find(std::string{tr(TextKey::journal_add_ask_confirm)}),
            std::string::npos);
  const auto draft = fixture.fsm.get(fixture.alice);
  ASSERT_TRUE(draft.has_value());
  EXPECT_EQ(draft->step, JournalStep::confirm);
  EXPECT_FALSE(draft->notes.has_value());
}

TEST(JournalRouter, SpreadPrefillKeepAndSkip) {
  JournalFixture fixture;
  fixture.offers.seed_offer(make_offer(101, 10, "mock", OfferSide::buy, "92.5", "sber"));
  fixture.offers.seed_offer(make_offer(102, 10, "okx", OfferSide::sell, "93.1", "sbp"));

  auto router = fixture.make_router();
  std::int64_t update_id = 1;

  auto replies =
      router.handle(callback_update(update_id++, fixture.alice, "journal:add:101:102"));
  ASSERT_EQ(replies.size(), 1u);
  EXPECT_EQ(replies[0].text, std::string{tr(TextKey::journal_add_ask_volume)});
  EXPECT_TRUE(replies[0].keyboard.empty());

  auto draft = fixture.fsm.get(fixture.alice);
  ASSERT_TRUE(draft.has_value());
  EXPECT_EQ(draft->step, JournalStep::volume);
  EXPECT_EQ(draft->platform_code, "mock→okx");
  EXPECT_EQ(draft->asset, "USDT");
  EXPECT_EQ(draft->fiat, "RUB");
  EXPECT_EQ(draft->buy_price.to_string(2), "92.50");
  EXPECT_EQ(draft->sell_price.to_string(2), "93.10");
  EXPECT_EQ(draft->payment_method_code, std::string{"sber"});
  ASSERT_TRUE(draft->buy_offer_id.has_value());
  ASSERT_TRUE(draft->sell_offer_id.has_value());
  EXPECT_EQ(*draft->buy_offer_id, 101);
  EXPECT_EQ(*draft->sell_offer_id, 102);

  (void)router.handle(text_update(update_id++, fixture.alice, "10"));
  replies = router.handle(text_update(update_id++, fixture.alice, "1"));
  EXPECT_EQ(fixture.fsm.get(fixture.alice)->step, JournalStep::payment_method);
  ASSERT_NE(find_button(replies[0], "journal:keep"), nullptr);
  ASSERT_NE(find_button(replies[0], "journal:skip"), nullptr);
  EXPECT_NE(replies[0].text.find("sber"), std::string::npos);

  replies = router.handle(callback_update(update_id++, fixture.alice, "journal:keep"));
  EXPECT_EQ(replies[0].text, std::string{tr(TextKey::journal_add_ask_notes)});
  ASSERT_NE(find_button(replies[0], "journal:skip"), nullptr);
  draft = fixture.fsm.get(fixture.alice);
  ASSERT_TRUE(draft.has_value());
  EXPECT_EQ(draft->step, JournalStep::notes);
  EXPECT_EQ(draft->payment_method_code, std::string{"sber"});

  replies = router.handle(callback_update(update_id++, fixture.alice, "journal:skip"));
  draft = fixture.fsm.get(fixture.alice);
  ASSERT_TRUE(draft.has_value());
  EXPECT_EQ(draft->step, JournalStep::confirm);
  EXPECT_FALSE(draft->notes.has_value());

  // Второй проход: «Пропустить» на шаге payment_method очищает предзаполненный код.
  (void)router.handle(callback_update(update_id++, fixture.alice, "journal:add:101:102"));
  (void)router.handle(text_update(update_id++, fixture.alice, "10"));
  (void)router.handle(text_update(update_id++, fixture.alice, "0"));
  ASSERT_EQ(fixture.fsm.get(fixture.alice)->step, JournalStep::payment_method);
  replies = router.handle(callback_update(update_id++, fixture.alice, "journal:skip"));
  EXPECT_EQ(replies[0].text, std::string{tr(TextKey::journal_add_ask_notes)});
  draft = fixture.fsm.get(fixture.alice);
  ASSERT_TRUE(draft.has_value());
  EXPECT_FALSE(draft->payment_method_code.has_value());
}

TEST(JournalRouter, ConfirmCancelExpiredAndWrongStepSkip) {
  JournalFixture fixture;
  auto router = fixture.make_router();
  std::int64_t update_id = 1;

  // Нет черновика — кнопка устарела.
  auto replies =
      router.handle(callback_update(update_id++, fixture.alice, "journal:confirm:yes"));
  EXPECT_EQ(replies[0].text, std::string{tr(TextKey::journal_add_expired)});
  replies = router.handle(callback_update(update_id++, fixture.alice, "journal:skip"));
  EXPECT_EQ(replies[0].text, std::string{tr(TextKey::journal_add_expired)});

  (void)fixture.fsm.start(fixture.alice);
  // Черновик не на шаге подтверждения — сохранять нельзя.
  replies = router.handle(callback_update(update_id++, fixture.alice, "journal:confirm:yes"));
  EXPECT_EQ(replies[0].text, std::string{tr(TextKey::journal_add_expired)});
  EXPECT_TRUE(fixture.fsm.get(fixture.alice).has_value());

  // skip на неподходящем шаге (platform) — usage.
  replies = router.handle(callback_update(update_id++, fixture.alice, "journal:skip"));
  EXPECT_EQ(replies[0].text, std::string{tr(TextKey::journal_usage)});

  // Черновик на confirm: no отменяет и не сохраняет.
  JournalDraft draft = *fixture.fsm.get(fixture.alice);
  draft.step = JournalStep::confirm;
  draft.platform_code = "mock";
  draft.asset = "USDT";
  draft.fiat = "RUB";
  draft.buy_price = DynamicMoney::parse("100", "RUB");
  draft.sell_price = DynamicMoney::parse("101", "RUB");
  draft.volume = DynamicMoney::parse("10", "USDT");
  draft.fees = DynamicMoney::from_minor(0, "RUB");
  ASSERT_TRUE(fixture.fsm.put(fixture.alice, draft).has_value());

  replies = router.handle(callback_update(update_id++, fixture.alice, "journal:confirm:no"));
  EXPECT_EQ(replies[0].text, std::string{tr(TextKey::journal_cancel_done)});
  EXPECT_FALSE(fixture.fsm.get(fixture.alice).has_value());
  EXPECT_TRUE(fixture.trades.trades_.empty());

  // cancel — то же самое.
  (void)fixture.fsm.start(fixture.alice);
  ASSERT_TRUE(fixture.fsm.put(fixture.alice, draft).has_value());
  replies = router.handle(callback_update(update_id++, fixture.alice, "journal:confirm:cancel"));
  EXPECT_EQ(replies[0].text, std::string{tr(TextKey::journal_cancel_done)});
  EXPECT_FALSE(fixture.fsm.get(fixture.alice).has_value());
}

TEST(JournalRouter, ListEmptyAndInvalidPeriod) {
  JournalFixture fixture;
  auto router = fixture.make_router();

  auto replies = router.handle(command_update(1, fixture.alice, "/journal", {"list"}));
  ASSERT_EQ(replies.size(), 1u);
  EXPECT_EQ(replies[0].text, std::string{tr(TextKey::journal_list_empty)});
  ASSERT_NE(find_button(replies[0], "journal:list:today:0"), nullptr);
  ASSERT_NE(find_button(replies[0], "journal:list:week:0"), nullptr);
  ASSERT_NE(find_button(replies[0], "journal:list:month:0"), nullptr);
  ASSERT_NE(find_button(replies[0], "journal:list:all:0"), nullptr);
  const auto* month_button = find_button(replies[0], "journal:list:month:0");
  ASSERT_NE(month_button, nullptr);
  EXPECT_NE(month_button->text.find("✓"), std::string::npos);

  replies = router.handle(command_update(2, fixture.alice, "/journal", {"list", "year"}));
  ASSERT_EQ(replies.size(), 1u);
  EXPECT_EQ(replies[0].text, std::string{tr(TextKey::journal_usage)});
}

TEST(JournalRouter, ListPaginationAndCallbacks) {
  JournalFixture fixture;
  for (int index = 0; index < 12; ++index) {
    fixture.seed_trade("mock", "1", 1'000'000);
  }
  auto router = fixture.make_router();

  auto replies = router.handle(command_update(1, fixture.alice, "/journal", {"list"}));
  ASSERT_EQ(replies.size(), 1u);
  const auto& first = replies[0];
  EXPECT_NE(first.text.find("Журнал сделок (Месяц):"), std::string::npos) << first.text;
  EXPECT_NE(first.text.find("Страница 1 из 2 (всего 12)"), std::string::npos) << first.text;
  EXPECT_NE(first.text.find("#12 "), std::string::npos) << first.text;
  EXPECT_NE(first.text.find("#3 "), std::string::npos) << first.text;
  EXPECT_EQ(first.text.find("#2 "), std::string::npos) << first.text;

  const auto* next = find_button(first, "journal:list:month:1");
  ASSERT_NE(next, nullptr);
  EXPECT_EQ(next->text, std::string{tr(TextKey::journal_btn_next)});
  ASSERT_NE(find_button(first, "journal:export"), nullptr);
  ASSERT_NE(find_button(first, "journal:stats:month"), nullptr);

  replies = router.handle(callback_update(2, fixture.alice, "journal:list:month:1"));
  ASSERT_EQ(replies.size(), 1u);
  const auto& second = replies[0];
  EXPECT_NE(second.text.find("Страница 2 из 2 (всего 12)"), std::string::npos) << second.text;
  EXPECT_NE(second.text.find("#2 "), std::string::npos) << second.text;
  EXPECT_NE(second.text.find("#1 "), std::string::npos) << second.text;
  EXPECT_TRUE(has_button(second, tr(TextKey::journal_btn_prev), "journal:list:month:0"));
  EXPECT_EQ(find_button(second, "journal:list:month:1"), nullptr);

  replies = router.handle(command_update(3, fixture.alice, "/journal", {"list", "all"}));
  ASSERT_EQ(replies.size(), 1u);
  EXPECT_NE(replies[0].text.find("Журнал сделок (Всё):"), std::string::npos) << replies[0].text;
}

TEST(JournalRouter, StatsEmptyAndInvalidPeriod) {
  JournalFixture fixture;
  auto router = fixture.make_router();

  auto replies = router.handle(command_update(1, fixture.alice, "/journal", {"stats"}));
  ASSERT_EQ(replies.size(), 1u);
  EXPECT_EQ(replies[0].text, std::string{tr(TextKey::journal_stats_empty)});
  ASSERT_NE(find_button(replies[0], "journal:stats:today"), nullptr);
  ASSERT_NE(find_button(replies[0], "journal:stats:month"), nullptr);
  ASSERT_NE(find_button(replies[0], "journal:stats:all"), nullptr);

  replies = router.handle(command_update(2, fixture.alice, "/journal", {"stats", "nope"}));
  ASSERT_EQ(replies.size(), 1u);
  EXPECT_EQ(replies[0].text, std::string{tr(TextKey::journal_usage)});
}

TEST(JournalRouter, StatsAggregatesAndKeyboard) {
  JournalFixture fixture;
  const auto first = fixture.seed_trade("mock", "10", 1'000'000, std::string{"sber"});
  const auto second = fixture.seed_trade("okx", "-5", -500'000);
  const auto third = fixture.seed_trade("mock", "0", 0, std::string{"sber"});
  (void)first;
  (void)second;
  (void)third;

  auto router = fixture.make_router();
  const auto replies =
      router.handle(command_update(1, fixture.alice, "/journal", {"stats", "all"}));
  ASSERT_EQ(replies.size(), 1u);
  const auto& text = replies[0].text;

  EXPECT_NE(text.find("Статистика журнала (Всё):"), std::string::npos) << text;
  EXPECT_NE(text.find("Итог: 5.00 RUB · сделок: 3 · средняя доходность: 0.17%"),
            std::string::npos)
      << text;
  EXPECT_NE(text.find(std::string{tr(TextKey::journal_stats_top_worst)}), std::string::npos);
  EXPECT_NE(text.find(std::string{tr(TextKey::journal_stats_top_best)}), std::string::npos);
  EXPECT_NE(text.find("#2: -5.00 RUB"), std::string::npos) << text;
  EXPECT_NE(text.find("#1: 10.00 RUB"), std::string::npos) << text;
  EXPECT_NE(text.find("По площадкам:"), std::string::npos) << text;
  EXPECT_NE(text.find("mock: 2 сделок · 10.00 RUB"), std::string::npos) << text;
  EXPECT_NE(text.find("okx: 1 сделок · -5.00 RUB"), std::string::npos) << text;
  EXPECT_NE(text.find("По способам оплаты:"), std::string::npos) << text;
  EXPECT_NE(text.find("sber: 2 сделок · 10.00 RUB"), std::string::npos) << text;

  ASSERT_NE(find_button(replies[0], "journal:stats:week"), nullptr);
}

TEST(JournalRouter, ExportEmptyAndWithAttachment) {
  JournalFixture fixture;
  auto router = fixture.make_router();

  auto replies = router.handle(command_update(1, fixture.alice, "/journal", {"export"}));
  ASSERT_EQ(replies.size(), 1u);
  EXPECT_EQ(replies[0].text, std::string{tr(TextKey::journal_export_empty)});
  EXPECT_FALSE(replies[0].attachment.has_value());

  fixture.seed_trade("mock", "1", 1'000'000);
  fixture.seed_trade("okx", "2", 2'000'000);

  replies = router.handle(command_update(2, fixture.alice, "/journal", {"export"}));
  ASSERT_EQ(replies.size(), 1u);
  EXPECT_EQ(replies[0].text, fmt(TextKey::journal_export_caption, {"2"}));
  ASSERT_TRUE(replies[0].attachment.has_value());
  const Attachment attachment = *replies[0].attachment;
  EXPECT_EQ(attachment.mime, "text/csv");
  EXPECT_EQ(attachment.filename.rfind("journal-", 0), 0u);
  EXPECT_EQ(attachment.filename.substr(attachment.filename.size() - 4), ".csv");
  ASSERT_GE(attachment.data.size(), 3u);
  EXPECT_EQ(attachment.data.substr(0, 3), "\xEF\xBB\xBF");
  EXPECT_NE(attachment.data.find("id,created_at,platform_code"), std::string::npos);

  replies = router.handle(callback_update(3, fixture.alice, "journal:export"));
  ASSERT_EQ(replies.size(), 1u);
  ASSERT_TRUE(replies[0].attachment.has_value());
  EXPECT_EQ(replies[0].attachment->data, attachment.data);

  // Пользователь без согласия / без записи в users: журнал для чтения пуст.
  replies = router.handle(command_update(4, fixture.stranger, "/journal", {"export"}));
  ASSERT_EQ(replies.size(), 1u);
  EXPECT_EQ(replies[0].text, std::string{tr(TextKey::journal_export_empty)});
}

TEST(JournalRouter, SpreadAddCallbackChecksConsentStaleAndSides) {
  JournalFixture fixture;
  fixture.offers.seed_offer(make_offer(101, 10, "mock", OfferSide::buy, "92.5"));
  fixture.offers.seed_offer(make_offer(102, 10, "mock", OfferSide::sell, "93.1"));

  auto router = fixture.make_router();
  std::int64_t update_id = 1;

  auto replies = router.handle(callback_update(update_id++, fixture.bob, "journal:add:101:102"));
  EXPECT_EQ(replies[0].text, std::string{tr(TextKey::journal_add_consent_required)});
  EXPECT_FALSE(fixture.fsm.get(fixture.bob).has_value());

  replies =
      router.handle(callback_update(update_id++, fixture.stranger, "journal:add:101:102"));
  EXPECT_EQ(replies[0].text, std::string{tr(TextKey::journal_add_consent_required)});

  replies =
      router.handle(callback_update(update_id++, fixture.alice, "journal:add:101:999"));
  EXPECT_EQ(replies[0].text, std::string{tr(TextKey::journal_add_spread_stale)});
  EXPECT_FALSE(fixture.fsm.get(fixture.alice).has_value());

  replies =
      router.handle(callback_update(update_id++, fixture.alice, "journal:add:102:101"));
  EXPECT_EQ(replies[0].text, std::string{tr(TextKey::journal_add_spread_not_a_pair)});
  EXPECT_FALSE(fixture.fsm.get(fixture.alice).has_value());
}

TEST(JournalRouter, SpreadMessageShowsJournalButtonOnlyWhenWired) {
  JournalFixture fixture;
  MockProvider provider{MockProviderOptions{"mock", 42, 10}};
  ScanService scans{provider, fixture.offers, true, ScanSettings{}};

  const auto scan = scans.scan(OfferQuery{}, ScanFilters{});
  ASSERT_EQ(scan.status, ScanStatus::ok);
  ASSERT_FALSE(scan.candidates.empty());
  const auto& candidate = scan.candidates.front();

  const std::string spread_data = make_spread_callback(candidate.buy.id, candidate.sell.id);
  const std::string journal_data =
      make_journal_add_callback(candidate.buy.id, candidate.sell.id);

  UpdateRouter wired{fixture.users,  fixture.consents, fixture.dedup, fixture.hasher,
                     fixture.log,    &scans,           nullptr,         nullptr,
                     &fixture.trade_service, &fixture.fsm, &fixture.offers};
  auto replies = wired.handle(callback_update(1, fixture.alice, spread_data));
  ASSERT_EQ(replies.size(), 1u);
  EXPECT_NE(replies[0].text.find("Чистая прибыль"), std::string::npos);
  const auto* button = find_button(replies[0], journal_data);
  ASSERT_NE(button, nullptr);
  EXPECT_EQ(button->text, std::string{tr(TextKey::journal_btn_add)});

  UpdateRouter plain{fixture.users, fixture.consents, fixture.dedup, fixture.hasher, fixture.log,
                     &scans};
  replies = plain.handle(callback_update(2, fixture.alice, spread_data));
  ASSERT_EQ(replies.size(), 1u);
  EXPECT_EQ(find_button(replies[0], journal_data), nullptr);
}
