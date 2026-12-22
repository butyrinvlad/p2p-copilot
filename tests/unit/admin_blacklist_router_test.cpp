#include <gtest/gtest.h>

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

constexpr std::string_view kDisclaimerSha = "sha256:test-disclaimer";

struct AdminFixture {
  FakeUserRepository users;
  FakeConsentRepository consents;
  FakeUpdateDedup dedup;
  p2p::infra::Sha256Hasher router_hasher;
  NullLogSink log;
  FakeBlacklistRepository blacklist;
  FakeHasher service_hasher;
  BlacklistService service{blacklist, consents, users, service_hasher, std::string{kDisclaimerSha}};

  AdminFixture() {
    users.add_user(alice, 1, UserRole::user);
    users.add_user(admin, 10, UserRole::admin);
    users.add_user(moderator, 11, UserRole::moderator);
    consents.grant(alice, std::nullopt, ConsentDocument::risk_disclaimer,
                   ConsentVersion{"v1", std::string{kDisclaimerSha}});
  }

  // Заводит pending-запись от имени alice (id 1) и возвращает её id.
  std::int64_t add_pending(std::string reason = "test") {
    const auto result = service.add(alice, "sber", std::move(reason));
    EXPECT_EQ(result.status, BlacklistResultStatus::ok);
    return result.entry_id.value_or(0);
  }

  UpdateRouter router() {
    return UpdateRouter{users, consents, dedup, router_hasher, log, nullptr, nullptr, &service};
  }

  ExternalUserId alice{1001};
  ExternalUserId admin{2001};
  ExternalUserId moderator{2002};
};

IncomingUpdate admin_command(std::int64_t update_id, ExternalUserId user_id,
                             std::vector<std::string> args) {
  IncomingUpdate update;
  update.update_id = update_id;
  update.chat_id = user_id;
  update.user_id = user_id;
  update.command = "/admin";
  update.args = std::move(args);
  return update;
}

}  // namespace

TEST(AdminBlacklistRouter, RegularUserIsForbidden) {
  AdminFixture fixture;
  const auto entry_id = fixture.add_pending();
  ASSERT_GT(entry_id, 0);
  auto router = fixture.router();

  const std::vector<std::vector<std::string>> commands = {
      {"blacklist", "pending"},
      {"blacklist", "approve", std::to_string(entry_id)},
      {"blacklist", "reject", std::to_string(entry_id)}};

  std::int64_t update_id = 1;
  for (const auto& args : commands) {
    const auto replies = router.handle(admin_command(update_id++, fixture.alice, args));
    ASSERT_EQ(replies.size(), 1u);
    EXPECT_EQ(replies[0].text, std::string{tr(TextKey::admin_bl_forbidden)});
  }

  // Чужая попытка ничего не изменила: запись всё ещё pending.
  const auto entries = fixture.blacklist.list_by_user(1);
  ASSERT_EQ(entries.size(), 1u);
  EXPECT_EQ(entries[0].status, BlacklistStatus::pending);
}

TEST(AdminBlacklistRouter, UnknownUserIsForbidden) {
  AdminFixture fixture;
  auto router = fixture.router();

  const auto replies =
      router.handle(admin_command(1, ExternalUserId{9999}, {"blacklist", "pending"}));
  ASSERT_EQ(replies.size(), 1u);
  EXPECT_EQ(replies[0].text, std::string{tr(TextKey::admin_bl_forbidden)});
}

TEST(AdminBlacklistRouter, PendingIsEmptyForAdmin) {
  AdminFixture fixture;
  auto router = fixture.router();

  const auto replies = router.handle(admin_command(1, fixture.admin, {"blacklist", "pending"}));
  ASSERT_EQ(replies.size(), 1u);
  EXPECT_EQ(replies[0].text, std::string{tr(TextKey::admin_bl_pending_empty)});
}

TEST(AdminBlacklistRouter, PendingListsHashAuthorAndReason) {
  AdminFixture fixture;
  const auto entry_id = fixture.add_pending("test");
  ASSERT_GT(entry_id, 0);
  auto router = fixture.router();

  const auto replies = router.handle(admin_command(1, fixture.admin, {"blacklist", "pending"}));

  ASSERT_EQ(replies.size(), 1u);
  const auto& text = replies[0].text;
  EXPECT_NE(text.find("Ожидают модерации:"), std::string::npos) << text;
  EXPECT_NE(text.find("#" + std::to_string(entry_id) + " sha256:sber (от 1, причина: test)"),
            std::string::npos)
      << text;
}

TEST(AdminBlacklistRouter, PendingEscapesHtmlInReason) {
  AdminFixture fixture;
  (void)fixture.add_pending("<i>tag</i>");
  auto router = fixture.router();

  const auto replies = router.handle(admin_command(1, fixture.admin, {"blacklist", "pending"}));

  ASSERT_EQ(replies.size(), 1u);
  const auto& text = replies[0].text;
  EXPECT_NE(text.find("&lt;i&gt;tag&lt;/i&gt;"), std::string::npos) << text;
  EXPECT_EQ(text.find("<i>tag</i>"), std::string::npos) << text;
}

TEST(AdminBlacklistRouter, ApproveChangesStatus) {
  AdminFixture fixture;
  const auto entry_id = fixture.add_pending();
  auto router = fixture.router();

  const auto replies = router.handle(
      admin_command(1, fixture.admin, {"blacklist", "approve", std::to_string(entry_id)}));

  ASSERT_EQ(replies.size(), 1u);
  EXPECT_EQ(replies[0].text, "Запись #" + std::to_string(entry_id) + " одобрена.");

  const auto entries = fixture.blacklist.list_by_user(1);
  ASSERT_EQ(entries.size(), 1u);
  EXPECT_EQ(entries[0].status, BlacklistStatus::approved);
  EXPECT_TRUE(fixture.blacklist.list_pending().empty());
}

TEST(AdminBlacklistRouter, RejectChangesStatus) {
  AdminFixture fixture;
  const auto entry_id = fixture.add_pending();
  auto router = fixture.router();

  const auto replies = router.handle(
      admin_command(1, fixture.admin, {"blacklist", "reject", std::to_string(entry_id)}));

  ASSERT_EQ(replies.size(), 1u);
  EXPECT_EQ(replies[0].text, "Запись #" + std::to_string(entry_id) + " отклонена.");

  const auto entries = fixture.blacklist.list_by_user(1);
  ASSERT_EQ(entries.size(), 1u);
  EXPECT_EQ(entries[0].status, BlacklistStatus::rejected);
  EXPECT_TRUE(fixture.blacklist.list_pending().empty());
}

TEST(AdminBlacklistRouter, ModeratorCanReviewAndModerate) {
  AdminFixture fixture;
  const auto entry_id = fixture.add_pending();
  auto router = fixture.router();

  const auto pending =
      router.handle(admin_command(1, fixture.moderator, {"blacklist", "pending"}));
  ASSERT_EQ(pending.size(), 1u);
  EXPECT_NE(pending[0].text.find("Ожидают модерации:"), std::string::npos) << pending[0].text;

  const auto approved = router.handle(
      admin_command(2, fixture.moderator, {"blacklist", "approve", std::to_string(entry_id)}));
  ASSERT_EQ(approved.size(), 1u);
  EXPECT_EQ(approved[0].text, "Запись #" + std::to_string(entry_id) + " одобрена.");
}

TEST(AdminBlacklistRouter, UnknownEntryIsNotFound) {
  AdminFixture fixture;
  auto router = fixture.router();

  const auto approve = router.handle(admin_command(1, fixture.admin, {"blacklist", "approve", "999"}));
  ASSERT_EQ(approve.size(), 1u);
  EXPECT_EQ(approve[0].text, std::string{tr(TextKey::admin_bl_not_found)});

  const auto reject = router.handle(admin_command(2, fixture.admin, {"blacklist", "reject", "999"}));
  ASSERT_EQ(reject.size(), 1u);
  EXPECT_EQ(reject[0].text, std::string{tr(TextKey::admin_bl_not_found)});
}

TEST(AdminBlacklistRouter, UsageForMalformedCommands) {
  AdminFixture fixture;
  auto router = fixture.router();

  const std::vector<std::vector<std::string>> cases = {
      {}, {"other"}, {"blacklist"}, {"blacklist", "other"},
      {"blacklist", "approve"}, {"blacklist", "approve", "abc"},
      {"blacklist", "reject"}};

  std::int64_t update_id = 1;
  for (const auto& args : cases) {
    const auto replies = router.handle(admin_command(update_id++, fixture.admin, args));
    ASSERT_EQ(replies.size(), 1u);
    EXPECT_EQ(replies[0].text, std::string{tr(TextKey::admin_bl_usage)});
  }
}

TEST(AdminBlacklistRouter, WithoutServiceReportsUnavailable) {
  AdminFixture fixture;
  UpdateRouter router{fixture.users, fixture.consents, fixture.dedup, fixture.router_hasher,
                      fixture.log};

  const auto replies = router.handle(admin_command(1, fixture.admin, {"blacklist", "pending"}));

  ASSERT_EQ(replies.size(), 1u);
  EXPECT_EQ(replies[0].text, std::string{tr(TextKey::service_unavailable)});
}
