#include <gtest/gtest.h>

#include <algorithm>
#include <cstdint>
#include <optional>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

#include "p2p/app/blacklist_service.hpp"
#include "p2p/app/texts.hpp"
#include "p2p/app/update_router.hpp"
#include "p2p/infra/app_services.hpp"
#include "support/fakes.hpp"

namespace {

using namespace p2p::domain;
using namespace p2p::app;
using namespace p2p::test;

// Хэш дисклеймера, с которым сервис сверяет согласие (тот же, что у роутера в prod).
constexpr std::string_view kDisclaimerSha = "sha256:test-disclaimer";

struct BlacklistFixture {
  FakeUserRepository users;
  FakeConsentRepository consents;
  FakeUpdateDedup dedup;
  p2p::infra::Sha256Hasher router_hasher;
  NullLogSink log;
  FakeBlacklistRepository blacklist;
  FakeHasher service_hasher;
  BlacklistService service{blacklist, consents, users, service_hasher, std::string{kDisclaimerSha}};

  BlacklistFixture() {
    users.add_user(alice, 1, UserRole::user);
    users.add_user(bob, 2, UserRole::user);
    users.add_user(no_consent, 3, UserRole::user);
    grant(alice);
    grant(bob);
  }

  void grant(ExternalUserId external_id) {
    consents.grant(external_id, std::nullopt, ConsentDocument::risk_disclaimer,
                   ConsentVersion{"v1", std::string{kDisclaimerSha}});
  }

  void revoke(ExternalUserId external_id) {
    consents.rows.erase(std::remove_if(consents.rows.begin(), consents.rows.end(),
                                       [external_id](const FakeConsentRepository::Record& row) {
                                         return row.user == external_id;
                                       }),
                        consents.rows.end());
  }

  UpdateRouter router() {
    return UpdateRouter{users, consents, dedup, router_hasher, log, nullptr, nullptr, &service};
  }

  ExternalUserId alice{1001};
  ExternalUserId bob{1002};
  ExternalUserId no_consent{1003};
  ExternalUserId stranger{9999};  // нет строки в users
};

IncomingUpdate blacklist_command(std::int64_t update_id, ExternalUserId user_id,
                                 std::vector<std::string> args) {
  IncomingUpdate update;
  update.update_id = update_id;
  update.chat_id = user_id;
  update.user_id = user_id;
  update.command = "/blacklist";
  update.args = std::move(args);
  return update;
}

}  // namespace

TEST(BlacklistRouter, AddRequiresConsent) {
  BlacklistFixture fixture;
  auto router = fixture.router();

  const auto replies = router.handle(blacklist_command(1, fixture.no_consent, {"add", "sber"}));
  ASSERT_EQ(replies.size(), 1u);
  EXPECT_EQ(replies[0].text, std::string{tr(TextKey::bl_add_consent_required)});
  EXPECT_TRUE(fixture.blacklist.list_by_user(3).empty());

  const auto unknown =
      router.handle(blacklist_command(2, fixture.stranger, {"add", "sber"}));
  ASSERT_EQ(unknown.size(), 1u);
  EXPECT_EQ(unknown[0].text, std::string{tr(TextKey::bl_add_consent_required)});
}

TEST(BlacklistRouter, AddCreatesPendingEntryWithReason) {
  BlacklistFixture fixture;
  auto router = fixture.router();

  const auto replies =
      router.handle(blacklist_command(1, fixture.alice, {"add", "sber", "test", "reason"}));
  ASSERT_EQ(replies.size(), 1u);
  EXPECT_EQ(replies[0].text,
            std::string{"Добавлено в чёрный список (id 1). Запись ждёт модерации."});

  const auto entries = fixture.blacklist.list_by_user(1);
  ASSERT_EQ(entries.size(), 1u);
  EXPECT_EQ(entries[0].status, BlacklistStatus::pending);
  EXPECT_EQ(entries[0].value_hash, "sha256:sber");
  ASSERT_TRUE(entries[0].reason.has_value());
  EXPECT_EQ(*entries[0].reason, "test reason");
}

TEST(BlacklistRouter, AddRejectsInvalidCode) {
  BlacklistFixture fixture;
  auto router = fixture.router();

  const auto replies = router.handle(blacklist_command(1, fixture.alice, {"add", "SBER"}));
  ASSERT_EQ(replies.size(), 1u);
  EXPECT_EQ(replies[0].text, std::string{tr(TextKey::bl_add_invalid_code)});
  EXPECT_TRUE(fixture.blacklist.list_by_user(1).empty());
}

TEST(BlacklistRouter, AddDuplicateIsReported) {
  BlacklistFixture fixture;
  auto router = fixture.router();
  (void)router.handle(blacklist_command(1, fixture.alice, {"add", "sber"}));

  const auto second = router.handle(blacklist_command(2, fixture.alice, {"add", "sber"}));
  ASSERT_EQ(second.size(), 1u);
  EXPECT_EQ(second[0].text, std::string{tr(TextKey::bl_add_duplicate)});
  EXPECT_EQ(fixture.blacklist.list_by_user(1).size(), 1u);
}

TEST(BlacklistRouter, ListEmpty) {
  BlacklistFixture fixture;
  auto router = fixture.router();

  const auto replies = router.handle(blacklist_command(1, fixture.alice, {"list"}));
  ASSERT_EQ(replies.size(), 1u);
  EXPECT_EQ(replies[0].text, std::string{tr(TextKey::bl_list_empty)});
}

TEST(BlacklistRouter, ListUnknownUserIsEmpty) {
  BlacklistFixture fixture;
  auto router = fixture.router();

  const auto replies = router.handle(blacklist_command(1, fixture.stranger, {"list"}));
  ASSERT_EQ(replies.size(), 1u);
  EXPECT_EQ(replies[0].text, std::string{tr(TextKey::bl_list_empty)});
}

TEST(BlacklistRouter, ListIsReadOnlyAndShowsEntriesWithoutConsent) {
  BlacklistFixture fixture;
  BlacklistEntry entry;
  entry.type = BlacklistType::payment_method;
  entry.value_hash = "sha256:sber";
  entry.reason = "test reason";
  entry.status = BlacklistStatus::pending;
  entry.added_by = 1;
  fixture.blacklist.seed(std::move(entry));
  fixture.revoke(fixture.alice);  // согласие отозвано — чтение всё равно доступно

  auto router = fixture.router();
  const auto replies = router.handle(blacklist_command(1, fixture.alice, {"list"}));

  ASSERT_EQ(replies.size(), 1u);
  const auto& text = replies[0].text;
  EXPECT_NE(text.find("Ваши записи в чёрном списке:"), std::string::npos) << text;
  EXPECT_NE(text.find("#1 [pending] sha256:sber test reason"), std::string::npos) << text;
}

TEST(BlacklistRouter, ListShowsApprovedStatus) {
  BlacklistFixture fixture;
  BlacklistEntry entry;
  entry.value_hash = "sha256:tinkoff";
  entry.status = BlacklistStatus::approved;
  entry.added_by = 1;
  fixture.blacklist.seed(std::move(entry));

  auto router = fixture.router();
  const auto replies = router.handle(blacklist_command(1, fixture.alice, {"list"}));

  ASSERT_EQ(replies.size(), 1u);
  EXPECT_NE(replies[0].text.find("#1 [approved] sha256:tinkoff"), std::string::npos)
      << replies[0].text;
}

TEST(BlacklistRouter, ListEscapesHtmlInReason) {
  BlacklistFixture fixture;
  auto router = fixture.router();
  (void)router.handle(blacklist_command(1, fixture.alice, {"add", "sber", "<b>spam</b>"}));

  const auto replies = router.handle(blacklist_command(2, fixture.alice, {"list"}));
  ASSERT_EQ(replies.size(), 1u);
  const auto& text = replies[0].text;
  // Telegram parseMode=HTML: пользовательская причина не должна ломать разметку.
  EXPECT_NE(text.find("&lt;b&gt;spam&lt;/b&gt;"), std::string::npos) << text;
  EXPECT_EQ(text.find("<b>spam</b>"), std::string::npos) << text;
}

TEST(BlacklistRouter, RemoveOwnEntry) {
  BlacklistFixture fixture;
  auto router = fixture.router();
  (void)router.handle(blacklist_command(1, fixture.alice, {"add", "sber"}));

  const auto replies = router.handle(blacklist_command(2, fixture.alice, {"remove", "1"}));
  ASSERT_EQ(replies.size(), 1u);
  EXPECT_EQ(replies[0].text, std::string{"Запись #1 удалена."});
  EXPECT_TRUE(fixture.blacklist.list_by_user(1).empty());
}

TEST(BlacklistRouter, RemoveForeignEntryIsForbidden) {
  BlacklistFixture fixture;
  auto router = fixture.router();
  (void)router.handle(blacklist_command(1, fixture.alice, {"add", "sber"}));

  const auto replies = router.handle(blacklist_command(2, fixture.bob, {"remove", "1"}));
  ASSERT_EQ(replies.size(), 1u);
  EXPECT_EQ(replies[0].text, std::string{tr(TextKey::bl_remove_forbidden)});
  EXPECT_EQ(fixture.blacklist.list_by_user(1).size(), 1u);
}

TEST(BlacklistRouter, RemoveUnknownEntryIsNotFound) {
  BlacklistFixture fixture;
  auto router = fixture.router();

  const auto replies = router.handle(blacklist_command(1, fixture.alice, {"remove", "999"}));
  ASSERT_EQ(replies.size(), 1u);
  EXPECT_EQ(replies[0].text, std::string{tr(TextKey::bl_remove_not_found)});
}

TEST(BlacklistRouter, RemoveRequiresConsent) {
  BlacklistFixture fixture;
  BlacklistEntry entry;
  entry.value_hash = "sha256:sber";
  entry.added_by = 1;
  fixture.blacklist.seed(std::move(entry));
  fixture.revoke(fixture.alice);

  auto router = fixture.router();
  const auto replies = router.handle(blacklist_command(1, fixture.alice, {"remove", "1"}));

  ASSERT_EQ(replies.size(), 1u);
  EXPECT_EQ(replies[0].text, std::string{tr(TextKey::bl_remove_consent_required)});
  EXPECT_EQ(fixture.blacklist.list_by_user(1).size(), 1u);
}

TEST(BlacklistRouter, UsageForMalformedCommands) {
  BlacklistFixture fixture;
  auto router = fixture.router();

  const std::vector<std::vector<std::string>> cases = {
      {}, {"unknown"}, {"add"}, {"remove"}, {"remove", "abc"}};

  std::int64_t update_id = 1;
  for (const auto& args : cases) {
    const auto replies = router.handle(blacklist_command(update_id++, fixture.alice, args));
    ASSERT_EQ(replies.size(), 1u);
    EXPECT_EQ(replies[0].text, std::string{tr(TextKey::bl_usage)});
  }
}

TEST(BlacklistRouter, WithoutServiceReportsUnavailable) {
  BlacklistFixture fixture;
  UpdateRouter router{fixture.users, fixture.consents, fixture.dedup, fixture.router_hasher,
                      fixture.log};

  const auto replies = router.handle(blacklist_command(1, fixture.alice, {"list"}));

  ASSERT_EQ(replies.size(), 1u);
  EXPECT_EQ(replies[0].text, std::string{tr(TextKey::service_unavailable)});
}
