#include <gtest/gtest.h>

#include <cstdint>
#include <optional>
#include <string>
#include <utility>
#include <vector>

#include "p2p/app/disclaimer.hpp"
#include "p2p/app/texts.hpp"
#include "p2p/app/update_router.hpp"
#include "p2p/infra/app_services.hpp"
#include "support/fakes.hpp"

namespace {

using p2p::app::DisclaimerDocument;
using p2p::app::IncomingUpdate;
using p2p::app::TextKey;
using p2p::app::UpdateRouter;
using p2p::domain::ConsentDocument;
using p2p::domain::ConsentVersion;
using p2p::domain::UserStatus;

struct Fixture {
  p2p::test::FakeUserRepository users;
  p2p::test::FakeConsentRepository consents;
  p2p::test::FakeUpdateDedup dedup;
  p2p::infra::Sha256Hasher hasher;
  p2p::test::NullLogSink log;

  [[nodiscard]] UpdateRouter router() {
    return UpdateRouter{users, consents, dedup, hasher, log, p2p::app::current_disclaimer()};
  }

  [[nodiscard]] UpdateRouter router_with(DisclaimerDocument document) {
    return UpdateRouter{users, consents, dedup, hasher, log, document};
  }
};

IncomingUpdate start(std::int64_t update_id, std::int64_t user_id) {
  IncomingUpdate update;
  update.update_id = update_id;
  update.chat_id = user_id;
  update.user_id = user_id;
  update.command = "/start";
  return update;
}

IncomingUpdate callback(std::int64_t update_id, std::int64_t user_id, std::string data) {
  IncomingUpdate update;
  update.update_id = update_id;
  update.chat_id = user_id;
  update.user_id = user_id;
  update.is_callback = true;
  update.callback_data = std::move(data);
  return update;
}

std::string accept_token(const DisclaimerDocument& document, p2p::infra::Sha256Hasher& hasher) {
  return "consent:accept:" + hasher.sha256(document.text).substr(0, 16);
}

}  // namespace

TEST(ConsentFlow, StartBeforeConsentShowsDisclaimerAndTwoButtons) {
  Fixture fixture;
  const auto document = p2p::app::current_disclaimer();

  const auto replies = fixture.router().handle(start(1, 42));

  ASSERT_EQ(replies.size(), 1u);
  EXPECT_EQ(replies[0].text, std::string{document.text});
  ASSERT_EQ(replies[0].keyboard.size(), 1u);
  ASSERT_EQ(replies[0].keyboard[0].size(), 2u);
  EXPECT_EQ(replies[0].keyboard[0][0].callback_data, accept_token(document, fixture.hasher));
  EXPECT_EQ(replies[0].keyboard[0][1].callback_data, "consent:decline");
  EXPECT_TRUE(fixture.consents.rows.empty());
}

TEST(ConsentFlow, AcceptGrantsConsentExactlyOnce) {
  Fixture fixture;
  const auto document = p2p::app::current_disclaimer();
  const auto token = accept_token(document, fixture.hasher);

  auto router = fixture.router();
  (void)router.handle(callback(1, 42, token));
  (void)router.handle(callback(2, 42, token));

  // Роутер вызывает grant дважды, идемпотентность обеспечивает хранилище.
  EXPECT_EQ(fixture.consents.grant_calls, 2);
  EXPECT_EQ(fixture.consents.rows.size(), 1u);
}

// Главный сценарий, который часто ломается: согласие уже есть → меню, а не дисклеймер.
TEST(ConsentFlow, RepeatedStartAfterConsentShowsMenu) {
  Fixture fixture;
  const auto document = p2p::app::current_disclaimer();
  fixture.consents.grant(42, std::nullopt, ConsentDocument::risk_disclaimer,
                         ConsentVersion{std::string{document.version},
                                        fixture.hasher.sha256(document.text)});

  const auto replies = fixture.router().handle(start(2, 42));

  ASSERT_EQ(replies.size(), 1u);
  EXPECT_EQ(replies[0].text, std::string{p2p::app::tr(TextKey::menu_stub)});
  EXPECT_NE(replies[0].text, std::string{document.text});
  EXPECT_TRUE(replies[0].keyboard.empty());
}

TEST(ConsentFlow, DeclineWritesNothing) {
  Fixture fixture;

  const auto replies = fixture.router().handle(callback(1, 42, "consent:decline"));

  ASSERT_EQ(replies.size(), 1u);
  EXPECT_EQ(replies[0].text, std::string{p2p::app::tr(TextKey::consent_declined)});
  EXPECT_EQ(fixture.consents.grant_calls, 0);
  EXPECT_TRUE(fixture.consents.rows.empty());
  EXPECT_TRUE(fixture.users.users.empty());
}

TEST(ConsentFlow, DuplicateUpdateIdIsProcessedOnce) {
  Fixture fixture;
  auto router = fixture.router();

  const auto first = router.handle(start(7, 42));
  const auto second = router.handle(start(7, 42));

  EXPECT_EQ(first.size(), 1u);
  EXPECT_TRUE(second.empty());
  // Первый /start проверил согласие один раз; дубликат по update_id не обрабатывался.
  EXPECT_EQ(fixture.consents.has_calls, 1);
}

// Текст обновили, номер версии не подняли, пользователь жмёт старую кнопку.
TEST(ConsentFlow, StaleButtonAfterTextChangeShowsNewDisclaimer) {
  Fixture fixture;
  const DisclaimerDocument v1{"1.0", "disclaimer text version one"};
  const DisclaimerDocument v2{"2.0", "disclaimer text version two"};

  const auto v1_sha = fixture.hasher.sha256(v1.text);
  fixture.consents.grant(42, std::nullopt, ConsentDocument::risk_disclaimer,
                         ConsentVersion{"1.0", v1_sha});
  fixture.consents.grant_calls = 0;  // засев согласия — не вызов роутера

  auto router = fixture.router_with(v2);
  const auto replies = router.handle(callback(1, 42, "consent:accept:" + v1_sha.substr(0, 16)));

  ASSERT_EQ(replies.size(), 1u);
  EXPECT_EQ(replies[0].text, std::string{v2.text});
  EXPECT_EQ(fixture.consents.rows.size(), 1u);  // новое согласие не записано
  EXPECT_EQ(fixture.consents.grant_calls, 0);

  // И обычный /start снова показывает дисклеймер: согласия на новый текст нет.
  const auto start_replies = router.handle(start(2, 42));
  ASSERT_EQ(start_replies.size(), 1u);
  EXPECT_EQ(start_replies[0].text, std::string{v2.text});
}

TEST(ConsentFlow, TextChangeChangesHashDeterministically) {
  p2p::infra::Sha256Hasher hasher;
  const std::string text_v1 = "disclaimer v1";

  EXPECT_EQ(hasher.sha256(text_v1), hasher.sha256(text_v1));
  EXPECT_NE(hasher.sha256(text_v1), hasher.sha256(text_v1 + " "));
  EXPECT_EQ(hasher.sha256(text_v1).size(), 64u);

  // Реестр и текст не должны расходиться: номер версии обязан быть внутри текста.
  const auto& document = p2p::app::current_disclaimer();
  EXPECT_NE(std::string{document.text}.find(std::string{document.version}), std::string::npos);
  // В дисклеймере не должно быть ссылок на нереализованные команды.
  EXPECT_EQ(std::string{document.text}.find("/settings"), std::string::npos);
}

TEST(ConsentFlow, BlockedUserIsDenied) {
  Fixture fixture;
  p2p::domain::User blocked;
  blocked.external_id = 42;
  blocked.status = UserStatus::blocked;
  fixture.users.users[42] = blocked;

  const auto replies = fixture.router().handle(start(1, 42));

  ASSERT_EQ(replies.size(), 1u);
  EXPECT_EQ(replies[0].text, std::string{p2p::app::tr(TextKey::access_denied)});
}

// Сбой БД не должен выглядеть как «пользователь не давал согласия».
TEST(ConsentFlow, DatabaseFailureShowsUnavailableNotDisclaimer) {
  Fixture fixture;
  fixture.users.fail_find = true;

  const auto replies = fixture.router().handle(start(1, 42));

  ASSERT_EQ(replies.size(), 1u);
  EXPECT_EQ(replies[0].text, std::string{p2p::app::tr(TextKey::service_unavailable)});
  EXPECT_NE(replies[0].text, std::string{p2p::app::current_disclaimer().text});
  EXPECT_TRUE(replies[0].keyboard.empty());
}

TEST(ConsentFlow, GrantFailureAsksToRetryAndKeepsNoRecord) {
  Fixture fixture;
  fixture.consents.fail_grant = true;
  const auto token = accept_token(p2p::app::current_disclaimer(), fixture.hasher);

  const auto replies = fixture.router().handle(callback(1, 42, token));

  ASSERT_EQ(replies.size(), 1u);
  EXPECT_EQ(replies[0].text, std::string{p2p::app::tr(TextKey::consent_save_failed)});
  EXPECT_TRUE(fixture.consents.rows.empty());
}
