#include <gtest/gtest.h>

#include <chrono>
#include <cstdint>
#include <initializer_list>
#include <optional>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

#include "p2p/app/alert_fsm.hpp"
#include "p2p/app/alert_service.hpp"
#include "p2p/app/callbacks.hpp"
#include "p2p/app/disclaimer.hpp"
#include "p2p/app/journal_fsm.hpp"
#include "p2p/app/texts.hpp"
#include "p2p/app/trade_service.hpp"
#include "p2p/app/update_router.hpp"
#include "support/fakes.hpp"

namespace {

using namespace p2p::domain;
using namespace p2p::app;
using namespace p2p::test;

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

struct AlertRouterFixture : ::testing::Test {
  FakeUserRepository users;
  FakeConsentRepository consents;
  FakeUpdateDedup dedup;
  FakeHasher hasher;
  NullLogSink log;
  FakeAlertRepository alerts;
  FakeTradeRepository trades;
  FakeOfferRepository offers;

  std::string disclaimer_sha;
  std::chrono::steady_clock::time_point alert_now{std::chrono::seconds{1000}};
  AlertFsm fsm;
  JournalFsm journal_fsm;
  AlertService alert_service;
  TradeService trade_service;

  ExternalUserId alice{1001};
  ExternalUserId bob{1002};
  ExternalUserId no_consent{1003};
  ExternalUserId stranger{9999};

  AlertRouterFixture()
      : disclaimer_sha(hasher.sha256(current_disclaimer().text)),
        fsm(std::chrono::minutes{10}, [this] { return alert_now; }),
        alert_service(alerts, users, consents, hasher, disclaimer_sha),
        trade_service(trades, users, consents, hasher, disclaimer_sha) {
    users.add_user(alice, kUserId, UserRole::user);
    users.add_user(bob, kUserId + 1, UserRole::user);
    users.add_user(no_consent, kUserId + 2, UserRole::user);
    grant(alice);
    grant(bob);
  }

  void grant(ExternalUserId actor) {
    consents.grant(actor, std::nullopt, ConsentDocument::risk_disclaimer,
                   ConsentVersion{"v1", disclaimer_sha});
  }

  UpdateRouter make_router() {
    return UpdateRouter{users, consents, dedup, hasher, log, nullptr, nullptr, nullptr,
                        &trade_service, &journal_fsm, &offers, &alert_service, &fsm};
  }

  std::int64_t seed_alert(AlertInput input = AlertInput{}, ExternalUserId actor = ExternalUserId{1001}) {
    const auto result = alert_service.add(actor, input);
    EXPECT_EQ(result.status, AlertServiceStatus::ok);
    return result.id.value_or(0);
  }
};

void walk_to_confirm(UpdateRouter& router, AlertRouterFixture& fixture, std::int64_t& update_id) {
  (void)router.handle(command_update(update_id++, fixture.alice, "/alerts", {"set"}));
  (void)router.handle(text_update(update_id++, fixture.alice, "10.5"));
  (void)router.handle(text_update(update_id++, fixture.alice, "50"));
  (void)router.handle(text_update(update_id++, fixture.alice, "usdt"));
  (void)router.handle(text_update(update_id++, fixture.alice, "rub"));
  (void)router.handle(text_update(update_id++, fixture.alice, "sber"));
  (void)router.handle(text_update(update_id++, fixture.alice, "22:00-08:00"));
}

}  // namespace

TEST_F(AlertRouterFixture, UsageAndUnavailableWithoutServices) {
  UpdateRouter router{users, consents, dedup, hasher, log};

  auto replies = router.handle(command_update(1, alice, "/alerts"));
  ASSERT_EQ(replies.size(), 1u);
  EXPECT_EQ(replies[0].text, std::string{tr(TextKey::alert_usage)});

  replies = router.handle(command_update(2, alice, "/alerts", {"unknown"}));
  ASSERT_EQ(replies.size(), 1u);
  EXPECT_EQ(replies[0].text, std::string{tr(TextKey::alert_usage)});

  replies = router.handle(command_update(3, alice, "/alerts", {"set"}));
  ASSERT_EQ(replies.size(), 1u);
  EXPECT_EQ(replies[0].text, std::string{tr(TextKey::journal_unavailable)});

  replies = router.handle(command_update(4, alice, "/alerts", {"list"}));
  ASSERT_EQ(replies.size(), 1u);
  EXPECT_EQ(replies[0].text, std::string{tr(TextKey::journal_unavailable)});

  replies = router.handle(command_update(5, alice, "/alerts", {"off"}));
  ASSERT_EQ(replies.size(), 1u);
  EXPECT_EQ(replies[0].text, std::string{tr(TextKey::journal_unavailable)});

  replies = router.handle(command_update(6, alice, "/alerts", {"remove", "1"}));
  ASSERT_EQ(replies.size(), 1u);
  EXPECT_EQ(replies[0].text, std::string{tr(TextKey::journal_unavailable)});
}

TEST_F(AlertRouterFixture, SetRequiresConsentAndStartsFsm) {
  auto router = make_router();

  auto replies = router.handle(command_update(1, alice, "/alerts", {"set"}));
  ASSERT_EQ(replies.size(), 1u);
  EXPECT_EQ(replies[0].text, std::string{tr(TextKey::alert_set_ask_min_net_profit)});
  ASSERT_NE(find_button(replies[0], "alert:skip"), nullptr);
  EXPECT_EQ(find_button(replies[0], "alert:skip")->text,
            std::string{tr(TextKey::alert_button_skip)});

  const auto draft = fsm.get(alice);
  ASSERT_TRUE(draft.has_value());
  EXPECT_EQ(draft->step, AlertStep::min_net_profit);

  replies = router.handle(command_update(2, no_consent, "/alerts", {"set"}));
  ASSERT_EQ(replies.size(), 1u);
  EXPECT_EQ(replies[0].text, std::string{tr(TextKey::alert_set_consent_required)});
  EXPECT_FALSE(fsm.get(no_consent).has_value());

  replies = router.handle(command_update(3, stranger, "/alerts", {"set"}));
  ASSERT_EQ(replies.size(), 1u);
  EXPECT_EQ(replies[0].text, std::string{tr(TextKey::alert_set_consent_required)});
  EXPECT_FALSE(fsm.get(stranger).has_value());
}

TEST_F(AlertRouterFixture, FsmWalkFromCommandToConfirmAndSave) {
  auto router = make_router();
  std::int64_t update_id = 1;

  auto replies = router.handle(command_update(update_id++, alice, "/alerts", {"set"}));
  ASSERT_EQ(replies.size(), 1u);
  EXPECT_EQ(replies[0].text, std::string{tr(TextKey::alert_set_ask_min_net_profit)});
  ASSERT_TRUE(fsm.get(alice).has_value());
  EXPECT_EQ(fsm.get(alice)->step, AlertStep::min_net_profit);

  replies = router.handle(text_update(update_id++, alice, "10.5"));
  EXPECT_EQ(replies[0].text, std::string{tr(TextKey::alert_set_ask_max_risk)});
  EXPECT_EQ(fsm.get(alice)->step, AlertStep::max_risk);
  ASSERT_TRUE(fsm.get(alice)->min_net_profit.has_value());
  EXPECT_EQ(fsm.get(alice)->min_net_profit->to_string(2), "10.50");
  EXPECT_EQ(fsm.get(alice)->min_net_profit->currency(), "RUB");

  replies = router.handle(text_update(update_id++, alice, "50"));
  EXPECT_EQ(replies[0].text, std::string{tr(TextKey::alert_set_ask_assets)});
  EXPECT_EQ(fsm.get(alice)->step, AlertStep::assets);
  ASSERT_TRUE(fsm.get(alice)->max_risk.has_value());
  EXPECT_EQ(*fsm.get(alice)->max_risk, 50);

  replies = router.handle(text_update(update_id++, alice, "usdt"));
  EXPECT_EQ(replies[0].text, std::string{tr(TextKey::alert_set_ask_fiats)});
  EXPECT_EQ(fsm.get(alice)->step, AlertStep::fiats);
  EXPECT_EQ(fsm.get(alice)->assets, std::vector<std::string>{"USDT"});

  replies = router.handle(text_update(update_id++, alice, "rub"));
  EXPECT_EQ(replies[0].text, std::string{tr(TextKey::alert_set_ask_payment_methods)});
  EXPECT_EQ(fsm.get(alice)->step, AlertStep::payment_methods);
  EXPECT_EQ(fsm.get(alice)->fiats, std::vector<std::string>{"RUB"});

  replies = router.handle(text_update(update_id++, alice, "sber"));
  EXPECT_EQ(replies[0].text, std::string{tr(TextKey::alert_set_ask_quiet_hours)});
  EXPECT_EQ(fsm.get(alice)->step, AlertStep::quiet_hours);
  EXPECT_EQ(fsm.get(alice)->payment_methods, std::vector<std::string>{"sber"});

  replies = router.handle(text_update(update_id++, alice, "22:00-08:00"));
  ASSERT_EQ(replies.size(), 1u);
  EXPECT_EQ(fsm.get(alice)->step, AlertStep::confirm);
  EXPECT_NE(replies[0].text.find("Мин. прибыль: 10.50 RUB"), std::string::npos) << replies[0].text;
  EXPECT_NE(replies[0].text.find("Макс. риск: 50"), std::string::npos) << replies[0].text;
  EXPECT_NE(replies[0].text.find("Активы: USDT"), std::string::npos) << replies[0].text;
  EXPECT_NE(replies[0].text.find("Фиаты: RUB"), std::string::npos) << replies[0].text;
  EXPECT_NE(replies[0].text.find("Оплата: sber"), std::string::npos) << replies[0].text;
  EXPECT_NE(replies[0].text.find("Тихие часы: 22:00-08:00"), std::string::npos) << replies[0].text;
  EXPECT_NE(replies[0].text.find(std::string{tr(TextKey::alert_set_ask_confirm)}),
            std::string::npos);
  ASSERT_NE(find_button(replies[0], "alert:confirm:yes"), nullptr);
  ASSERT_NE(find_button(replies[0], "alert:confirm:no"), nullptr);

  const auto draft = fsm.get(alice);
  ASSERT_TRUE(draft.has_value());
  EXPECT_EQ(draft->step, AlertStep::confirm);
  ASSERT_TRUE(draft->quiet_hours.has_value());
  EXPECT_EQ(draft->quiet_hours->first, "22:00");
  EXPECT_EQ(draft->quiet_hours->second, "08:00");

  replies = router.handle(callback_update(update_id++, alice, "alert:confirm:yes"));
  ASSERT_EQ(replies.size(), 1u);
  EXPECT_EQ(replies[0].text, fmt(TextKey::alert_set_saved, {"1"}));
  EXPECT_FALSE(fsm.get(alice).has_value());
  ASSERT_EQ(alerts.alerts_.size(), 1u);

  const auto& saved = alerts.alerts_.front();
  EXPECT_EQ(saved.user_id, kUserId);
  ASSERT_TRUE(saved.min_net_profit.has_value());
  EXPECT_EQ(saved.min_net_profit->to_string(2), "10.50");
  ASSERT_TRUE(saved.max_risk.has_value());
  EXPECT_EQ(*saved.max_risk, 50);
  EXPECT_EQ(saved.assets, std::vector<std::string>{"USDT"});
  EXPECT_EQ(saved.fiats, std::vector<std::string>{"RUB"});
  EXPECT_EQ(saved.payment_methods, std::vector<std::string>{"sber"});
  ASSERT_TRUE(saved.quiet_hours.has_value());
  EXPECT_EQ(saved.quiet_hours->first, "22:00");
  EXPECT_EQ(saved.quiet_hours->second, "08:00");
  EXPECT_TRUE(saved.enabled);
}

TEST_F(AlertRouterFixture, InvalidInputsKeepStepAndAllowRetry) {
  auto router = make_router();
  std::int64_t update_id = 1;
  (void)router.handle(command_update(update_id++, alice, "/alerts", {"set"}));

  auto replies = router.handle(text_update(update_id++, alice, "-5"));
  EXPECT_EQ(replies[0].text, std::string{tr(TextKey::alert_set_invalid_min_net_profit)});
  EXPECT_EQ(fsm.get(alice)->step, AlertStep::min_net_profit);
  EXPECT_FALSE(fsm.get(alice)->min_net_profit.has_value());
  ASSERT_NE(find_button(replies[0], "alert:skip"), nullptr);

  replies = router.handle(text_update(update_id++, alice, "abc"));
  EXPECT_EQ(replies[0].text, std::string{tr(TextKey::alert_set_invalid_min_net_profit)});
  EXPECT_EQ(fsm.get(alice)->step, AlertStep::min_net_profit);

  replies = router.handle(text_update(update_id++, alice, "0"));
  EXPECT_EQ(replies[0].text, std::string{tr(TextKey::alert_set_ask_max_risk)});
  EXPECT_EQ(fsm.get(alice)->step, AlertStep::max_risk);
  ASSERT_TRUE(fsm.get(alice)->min_net_profit.has_value());
  EXPECT_EQ(fsm.get(alice)->min_net_profit->to_string(2), "0.00");

  replies = router.handle(text_update(update_id++, alice, "150"));
  EXPECT_EQ(replies[0].text, std::string{tr(TextKey::alert_set_invalid_max_risk)});
  EXPECT_EQ(fsm.get(alice)->step, AlertStep::max_risk);

  replies = router.handle(text_update(update_id++, alice, "-1"));
  EXPECT_EQ(replies[0].text, std::string{tr(TextKey::alert_set_invalid_max_risk)});
  EXPECT_EQ(fsm.get(alice)->step, AlertStep::max_risk);

  replies = router.handle(text_update(update_id++, alice, "50"));
  EXPECT_EQ(replies[0].text, std::string{tr(TextKey::alert_set_ask_assets)});
  EXPECT_EQ(fsm.get(alice)->step, AlertStep::assets);

  replies = router.handle(text_update(update_id++, alice, "U"));
  EXPECT_EQ(replies[0].text, std::string{tr(TextKey::alert_set_invalid_assets)});
  EXPECT_EQ(fsm.get(alice)->step, AlertStep::assets);

  replies = router.handle(text_update(update_id++, alice, "usdt, btc"));
  EXPECT_EQ(replies[0].text, std::string{tr(TextKey::alert_set_ask_fiats)});
  EXPECT_EQ(fsm.get(alice)->step, AlertStep::fiats);
  EXPECT_EQ(fsm.get(alice)->assets, (std::vector<std::string>{"USDT", "BTC"}));

  replies = router.handle(text_update(update_id++, alice, "R!"));
  EXPECT_EQ(replies[0].text, std::string{tr(TextKey::alert_set_invalid_fiats)});
  EXPECT_EQ(fsm.get(alice)->step, AlertStep::fiats);

  replies = router.handle(text_update(update_id++, alice, "rub"));
  EXPECT_EQ(replies[0].text, std::string{tr(TextKey::alert_set_ask_payment_methods)});
  EXPECT_EQ(fsm.get(alice)->step, AlertStep::payment_methods);

  replies = router.handle(text_update(update_id++, alice, "BAD!"));
  EXPECT_EQ(replies[0].text, std::string{tr(TextKey::alert_set_invalid_payment_methods)});
  EXPECT_EQ(fsm.get(alice)->step, AlertStep::payment_methods);

  replies = router.handle(text_update(update_id++, alice, "sber, sbp"));
  EXPECT_EQ(replies[0].text, std::string{tr(TextKey::alert_set_ask_quiet_hours)});
  EXPECT_EQ(fsm.get(alice)->step, AlertStep::quiet_hours);
  EXPECT_EQ(fsm.get(alice)->payment_methods, (std::vector<std::string>{"sber", "sbp"}));

  replies = router.handle(text_update(update_id++, alice, "25:00-08:00"));
  EXPECT_EQ(replies[0].text, std::string{tr(TextKey::alert_set_invalid_quiet_hours)});
  EXPECT_EQ(fsm.get(alice)->step, AlertStep::quiet_hours);

  replies = router.handle(text_update(update_id++, alice, "22:00-08:00"));
  EXPECT_EQ(fsm.get(alice)->step, AlertStep::confirm);
  ASSERT_TRUE(fsm.get(alice)->quiet_hours.has_value());
  EXPECT_EQ(fsm.get(alice)->quiet_hours->first, "22:00");
  EXPECT_EQ(fsm.get(alice)->quiet_hours->second, "08:00");
}

TEST_F(AlertRouterFixture, QuietHoursEqualStartEndMeansNoQuietHours) {
  auto router = make_router();
  std::int64_t update_id = 1;

  // Равные границы трактуются как «нет тихих часов».
  (void)router.handle(command_update(update_id++, alice, "/alerts", {"set"}));
  (void)router.handle(text_update(update_id++, alice, "10.5"));
  (void)router.handle(text_update(update_id++, alice, "50"));
  (void)router.handle(text_update(update_id++, alice, "USDT"));
  (void)router.handle(text_update(update_id++, alice, "RUB"));
  (void)router.handle(text_update(update_id++, alice, "sber"));
  auto replies = router.handle(text_update(update_id++, alice, "22:00-22:00"));
  ASSERT_EQ(replies.size(), 1u);
  ASSERT_TRUE(fsm.get(alice).has_value());
  EXPECT_EQ(fsm.get(alice)->step, AlertStep::confirm);
  EXPECT_FALSE(fsm.get(alice)->quiet_hours.has_value());

  replies = router.handle(callback_update(update_id++, alice, "alert:confirm:yes"));
  ASSERT_EQ(replies.size(), 1u);
  EXPECT_EQ(replies[0].text, fmt(TextKey::alert_set_saved, {"1"}));
  ASSERT_EQ(alerts.alerts_.size(), 1u);
  EXPECT_FALSE(alerts.alerts_.front().quiet_hours.has_value());
}

TEST_F(AlertRouterFixture, SkipClearsOptionalFieldsAndAdvances) {
  auto router = make_router();
  std::int64_t update_id = 1;
  (void)router.handle(command_update(update_id++, alice, "/alerts", {"set"}));

  auto replies = router.handle(callback_update(update_id++, alice, "alert:skip"));
  EXPECT_EQ(replies[0].text, std::string{tr(TextKey::alert_set_ask_max_risk)});
  EXPECT_EQ(fsm.get(alice)->step, AlertStep::max_risk);
  EXPECT_FALSE(fsm.get(alice)->min_net_profit.has_value());
  ASSERT_NE(find_button(replies[0], "alert:skip"), nullptr);

  replies = router.handle(callback_update(update_id++, alice, "alert:skip"));
  EXPECT_EQ(replies[0].text, std::string{tr(TextKey::alert_set_ask_assets)});
  EXPECT_EQ(fsm.get(alice)->step, AlertStep::assets);
  EXPECT_FALSE(fsm.get(alice)->max_risk.has_value());

  replies = router.handle(callback_update(update_id++, alice, "alert:skip"));
  EXPECT_EQ(replies[0].text, std::string{tr(TextKey::alert_set_ask_fiats)});
  EXPECT_EQ(fsm.get(alice)->step, AlertStep::fiats);
  EXPECT_TRUE(fsm.get(alice)->assets.empty());

  replies = router.handle(callback_update(update_id++, alice, "alert:skip"));
  EXPECT_EQ(replies[0].text, std::string{tr(TextKey::alert_set_ask_payment_methods)});
  EXPECT_EQ(fsm.get(alice)->step, AlertStep::payment_methods);
  EXPECT_TRUE(fsm.get(alice)->fiats.empty());

  replies = router.handle(callback_update(update_id++, alice, "alert:skip"));
  EXPECT_EQ(replies[0].text, std::string{tr(TextKey::alert_set_ask_quiet_hours)});
  EXPECT_EQ(fsm.get(alice)->step, AlertStep::quiet_hours);
  EXPECT_TRUE(fsm.get(alice)->payment_methods.empty());

  replies = router.handle(callback_update(update_id++, alice, "alert:skip"));
  EXPECT_EQ(fsm.get(alice)->step, AlertStep::confirm);
  EXPECT_FALSE(fsm.get(alice)->quiet_hours.has_value());
  EXPECT_NE(replies[0].text.find(std::string{tr(TextKey::alert_set_ask_confirm)}),
            std::string::npos);
  ASSERT_NE(find_button(replies[0], "alert:confirm:yes"), nullptr);
  ASSERT_NE(find_button(replies[0], "alert:confirm:no"), nullptr);

  // На confirm кнопка «Пропустить» просто повторяет сводку.
  replies = router.handle(callback_update(update_id++, alice, "alert:skip"));
  EXPECT_EQ(fsm.get(alice)->step, AlertStep::confirm);
  EXPECT_NE(replies[0].text.find(std::string{tr(TextKey::alert_set_ask_confirm)}),
            std::string::npos);
  ASSERT_NE(find_button(replies[0], "alert:confirm:yes"), nullptr);
}

TEST_F(AlertRouterFixture, ConfirmCancelAndExpired) {
  auto router = make_router();
  std::int64_t update_id = 1;

  auto replies = router.handle(callback_update(update_id++, alice, "alert:confirm:yes"));
  EXPECT_EQ(replies[0].text, std::string{tr(TextKey::alert_set_expired)});
  replies = router.handle(callback_update(update_id++, alice, "alert:skip"));
  EXPECT_EQ(replies[0].text, std::string{tr(TextKey::alert_set_expired)});

  // Черновик не на шаге confirm — подтверждать нельзя.
  (void)router.handle(command_update(update_id++, alice, "/alerts", {"set"}));
  replies = router.handle(callback_update(update_id++, alice, "alert:confirm:yes"));
  EXPECT_EQ(replies[0].text, std::string{tr(TextKey::alert_set_expired)});
  ASSERT_TRUE(fsm.get(alice).has_value());
  EXPECT_EQ(fsm.get(alice)->step, AlertStep::min_net_profit);

  // Отмена на confirm не сохраняет правило.
  (void)fsm.start(alice);
  AlertDraft draft = *fsm.get(alice);
  draft.step = AlertStep::confirm;
  ASSERT_TRUE(fsm.put(alice, draft).has_value());
  replies = router.handle(callback_update(update_id++, alice, "alert:confirm:no"));
  EXPECT_EQ(replies[0].text, std::string{tr(TextKey::alert_cancel_done)});
  EXPECT_FALSE(fsm.get(alice).has_value());
  EXPECT_TRUE(alerts.alerts_.empty());

  // cancel — то же самое.
  (void)fsm.start(alice);
  draft = *fsm.get(alice);
  draft.step = AlertStep::confirm;
  ASSERT_TRUE(fsm.put(alice, draft).has_value());
  replies = router.handle(callback_update(update_id++, alice, "alert:confirm:cancel"));
  EXPECT_EQ(replies[0].text, std::string{tr(TextKey::alert_cancel_done)});
  EXPECT_FALSE(fsm.get(alice).has_value());

  // TTL: через 11 минут черновик истёк.
  (void)fsm.start(alice);
  alert_now += std::chrono::minutes{11};
  replies = router.handle(callback_update(update_id++, alice, "alert:skip"));
  EXPECT_EQ(replies[0].text, std::string{tr(TextKey::alert_set_expired)});
  EXPECT_FALSE(fsm.get(alice).has_value());
}

TEST_F(AlertRouterFixture, ConfirmYesAfterConsentRevoked) {
  auto router = make_router();
  std::int64_t update_id = 1;
  walk_to_confirm(router, *this, update_id);
  ASSERT_TRUE(fsm.get(alice).has_value());
  EXPECT_EQ(fsm.get(alice)->step, AlertStep::confirm);

  consents.rows.clear();

  const auto replies = router.handle(callback_update(update_id++, alice, "alert:confirm:yes"));
  ASSERT_EQ(replies.size(), 1u);
  EXPECT_EQ(replies[0].text, std::string{tr(TextKey::alert_set_consent_required)});
  EXPECT_FALSE(fsm.get(alice).has_value());
  EXPECT_TRUE(alerts.alerts_.empty());
}

TEST_F(AlertRouterFixture, ListEmptyAndPopulated) {
  auto router = make_router();
  std::int64_t update_id = 1;

  auto replies = router.handle(command_update(update_id++, alice, "/alerts", {"list"}));
  ASSERT_EQ(replies.size(), 1u);
  EXPECT_EQ(replies[0].text, std::string{tr(TextKey::alert_list_empty)});

  replies = router.handle(command_update(update_id++, no_consent, "/alerts", {"list"}));
  ASSERT_EQ(replies.size(), 1u);
  EXPECT_EQ(replies[0].text, std::string{tr(TextKey::alert_list_empty)});

  replies = router.handle(command_update(update_id++, stranger, "/alerts", {"list"}));
  ASSERT_EQ(replies.size(), 1u);
  EXPECT_EQ(replies[0].text, std::string{tr(TextKey::journal_unavailable)});

  AlertInput input;
  input.min_net_profit = DynamicMoney::parse("10.5", "RUB");
  input.max_risk = 55;
  input.assets = {"usdt", "btc"};
  input.fiats = {"rub"};
  input.payment_methods = {"sber", "sbp"};
  input.quiet_hours = std::pair<std::string, std::string>{"22:00", "08:00"};
  const auto first_id = seed_alert(input);
  const auto second_id = seed_alert(AlertInput{});
  ASSERT_EQ(alert_service.off(alice, second_id).status, AlertServiceStatus::ok);

  replies = router.handle(command_update(update_id++, alice, "/alerts", {"list"}));
  ASSERT_EQ(replies.size(), 1u);
  const auto& text = replies[0].text;
  EXPECT_EQ(text.rfind(std::string{tr(TextKey::alert_list_header)}, 0), 0u) << text;
  EXPECT_NE(text.find("#" + std::to_string(first_id) +
                      " [вкл] прибыль ≥ 10.50 RUB, риск ≤ 55, активы: USDT, BTC, "
                      "фиаты: RUB, оплата: sber, sbp, тихие: 22:00-08:00"),
            std::string::npos)
      << text;
  EXPECT_NE(text.find("#" + std::to_string(second_id) +
                      " [выкл] прибыль ≥ —, риск ≤ —, активы: —, фиаты: —, оплата: —, тихие: —"),
            std::string::npos)
      << text;
}

TEST_F(AlertRouterFixture, OffAllAndById) {
  auto router = make_router();
  std::int64_t update_id = 1;

  const auto first_id = seed_alert();
  const auto second_id = seed_alert();
  ASSERT_TRUE(first_id > 0);
  ASSERT_TRUE(second_id > 0);

  auto replies = router.handle(command_update(update_id++, alice, "/alerts", {"off"}));
  ASSERT_EQ(replies.size(), 1u);
  EXPECT_EQ(replies[0].text, fmt(TextKey::alert_off_all_done, {"2"}));
  for (const auto& alert : alerts.alerts_) EXPECT_FALSE(alert.enabled);

  replies = router.handle(command_update(update_id++, alice, "/alerts", {"off"}));
  ASSERT_EQ(replies.size(), 1u);
  EXPECT_EQ(replies[0].text, fmt(TextKey::alert_off_all_done, {"0"}));

  const auto third_id = seed_alert();
  replies = router.handle(command_update(update_id++, alice, "/alerts", {"off", std::to_string(third_id)}));
  ASSERT_EQ(replies.size(), 1u);
  EXPECT_EQ(replies[0].text, fmt(TextKey::alert_off_one_done, {std::to_string(third_id)}));

  replies = router.handle(command_update(update_id++, alice, "/alerts", {"off", "9999"}));
  ASSERT_EQ(replies.size(), 1u);
  EXPECT_EQ(replies[0].text, std::string{tr(TextKey::alert_off_not_found)});

  replies = router.handle(command_update(update_id++, alice, "/alerts", {"off", "abc"}));
  ASSERT_EQ(replies.size(), 1u);
  EXPECT_EQ(replies[0].text, std::string{tr(TextKey::alert_usage)});
}

TEST_F(AlertRouterFixture, RemoveById) {
  auto router = make_router();
  std::int64_t update_id = 1;

  const auto alice_id = seed_alert(AlertInput{}, alice);
  const auto bob_id = seed_alert(AlertInput{}, bob);

  auto replies = router.handle(
      command_update(update_id++, alice, "/alerts", {"remove", std::to_string(bob_id)}));
  ASSERT_EQ(replies.size(), 1u);
  EXPECT_EQ(replies[0].text, std::string{tr(TextKey::alert_remove_not_found)});
  EXPECT_EQ(alerts.alerts_.size(), 2u);

  replies = router.handle(
      command_update(update_id++, alice, "/alerts", {"remove", std::to_string(alice_id)}));
  ASSERT_EQ(replies.size(), 1u);
  EXPECT_EQ(replies[0].text, fmt(TextKey::alert_remove_done, {std::to_string(alice_id)}));
  EXPECT_EQ(alerts.alerts_.size(), 1u);

  replies = router.handle(
      command_update(update_id++, alice, "/alerts", {"remove", std::to_string(alice_id)}));
  ASSERT_EQ(replies.size(), 1u);
  EXPECT_EQ(replies[0].text, std::string{tr(TextKey::alert_remove_not_found)});

  replies = router.handle(command_update(update_id++, alice, "/alerts", {"remove"}));
  ASSERT_EQ(replies.size(), 1u);
  EXPECT_EQ(replies[0].text, std::string{tr(TextKey::alert_usage)});

  replies = router.handle(command_update(update_id++, alice, "/alerts", {"remove", "abc"}));
  ASSERT_EQ(replies.size(), 1u);
  EXPECT_EQ(replies[0].text, std::string{tr(TextKey::alert_usage)});
}

TEST_F(AlertRouterFixture, SetClearsJournalDraft) {
  auto router = make_router();
  std::int64_t update_id = 1;

  auto replies = router.handle(command_update(update_id++, alice, "/journal", {"add"}));
  ASSERT_EQ(replies.size(), 1u);
  EXPECT_EQ(replies[0].text, std::string{tr(TextKey::journal_add_ask_platform)});
  ASSERT_TRUE(journal_fsm.get(alice).has_value());

  replies = router.handle(command_update(update_id++, alice, "/alerts", {"set"}));
  ASSERT_EQ(replies.size(), 1u);
  EXPECT_EQ(replies[0].text, std::string{tr(TextKey::alert_set_ask_min_net_profit)});
  EXPECT_FALSE(journal_fsm.get(alice).has_value());
  ASSERT_TRUE(fsm.get(alice).has_value());
  EXPECT_EQ(fsm.get(alice)->step, AlertStep::min_net_profit);
}

TEST_F(AlertRouterFixture, JournalAddClearsAlertDraft) {
  auto router = make_router();
  std::int64_t update_id = 1;

  auto replies = router.handle(command_update(update_id++, alice, "/alerts", {"set"}));
  ASSERT_EQ(replies.size(), 1u);
  ASSERT_TRUE(fsm.get(alice).has_value());

  replies = router.handle(command_update(update_id++, alice, "/journal", {"add"}));
  ASSERT_EQ(replies.size(), 1u);
  EXPECT_EQ(replies[0].text, std::string{tr(TextKey::journal_add_ask_platform)});
  EXPECT_FALSE(fsm.get(alice).has_value());
  ASSERT_TRUE(journal_fsm.get(alice).has_value());
  EXPECT_EQ(journal_fsm.get(alice)->step, JournalStep::platform);
}

TEST_F(AlertRouterFixture, TextWithoutDraftIsIgnored) {
  auto router = make_router();
  const auto replies = router.handle(text_update(1, alice, "hello"));
  EXPECT_TRUE(replies.empty());
  EXPECT_FALSE(fsm.get(alice).has_value());
  EXPECT_FALSE(journal_fsm.get(alice).has_value());
}
