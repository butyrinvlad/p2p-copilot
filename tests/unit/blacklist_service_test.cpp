#include <gtest/gtest.h>

#include <algorithm>
#include <optional>
#include <string>

#include "p2p/app/blacklist_service.hpp"
#include "support/fakes.hpp"

namespace {

using namespace p2p::domain;
using namespace p2p::app;
using namespace p2p::test;

constexpr std::string_view kDisclaimerSha = "sha256:disclaimer-v1";

class BlacklistServiceTest : public ::testing::Test {
 protected:
  void SetUp() override {
    users.add_user(alice, 1, UserRole::user);
    users.add_user(bob, 2, UserRole::user);
    users.add_user(admin, 3, UserRole::admin);
    users.add_user(moderator, 4, UserRole::moderator);

    grant(alice);
    grant(bob);
    grant(admin);
    grant(moderator);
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

  BlacklistService make() {
    return BlacklistService{blacklist, consents, users, hasher, std::string{kDisclaimerSha}};
  }

  std::int64_t seed_entry(std::int64_t added_by = 1) {
    BlacklistEntry entry;
    entry.value_hash = "sha256:x";
    entry.added_by = added_by;
    return blacklist.seed(entry);
  }

  FakeBlacklistRepository blacklist;
  FakeConsentRepository consents;
  FakeUserRepository users;
  FakeHasher hasher;

  ExternalUserId alice{1001};
  ExternalUserId bob{1002};
  ExternalUserId admin{2001};
  ExternalUserId moderator{2002};
};

}  // namespace

TEST_F(BlacklistServiceTest, AddWithoutConsent) {
  revoke(alice);

  const auto result = make().add(alice, "sber", std::nullopt);

  EXPECT_EQ(result.status, BlacklistResultStatus::consent_required);
  EXPECT_TRUE(blacklist.list_by_user(1).empty());
}

TEST_F(BlacklistServiceTest, AddUnknownUser) {
  const ExternalUserId ghost{9999};

  const auto result = make().add(ghost, "sber", std::nullopt);

  EXPECT_EQ(result.status, BlacklistResultStatus::consent_required);
}

TEST_F(BlacklistServiceTest, AddValidCreatesPending) {
  const auto result = make().add(alice, "sber", std::string{"test"});

  ASSERT_EQ(result.status, BlacklistResultStatus::ok);
  ASSERT_TRUE(result.entry_id.has_value());

  const auto entries = blacklist.list_by_user(1);
  ASSERT_EQ(entries.size(), 1u);
  EXPECT_EQ(entries[0].type, BlacklistType::payment_method);
  EXPECT_EQ(entries[0].value_hash, "sha256:sber");
  EXPECT_EQ(entries[0].status, BlacklistStatus::pending);
  EXPECT_EQ(entries[0].added_by, 1);
  ASSERT_TRUE(entries[0].reason.has_value());
  EXPECT_EQ(*entries[0].reason, "test");
}

TEST_F(BlacklistServiceTest, AddInvalidCode) {
  auto service = make();

  EXPECT_EQ(service.add(alice, "SBER", std::nullopt).status, BlacklistResultStatus::invalid);
  EXPECT_EQ(service.add(alice, "", std::nullopt).status, BlacklistResultStatus::invalid);
  EXPECT_EQ(service.add(alice, "sber-bank", std::nullopt).status, BlacklistResultStatus::invalid);
  EXPECT_EQ(service.add(bob, std::string(17, 'a'), std::nullopt).status,
            BlacklistResultStatus::invalid);

  // 16 символов — допустимый код по контракту [a-z0-9_]{1,16}.
  EXPECT_EQ(service.add(alice, "0123456789abcdef", std::nullopt).status,
            BlacklistResultStatus::ok);
}

TEST_F(BlacklistServiceTest, AddDuplicate) {
  auto service = make();
  ASSERT_EQ(service.add(alice, "sber", std::nullopt).status, BlacklistResultStatus::ok);

  const auto second = service.add(alice, "sber", std::nullopt);

  EXPECT_EQ(second.status, BlacklistResultStatus::already_exists);
  EXPECT_EQ(blacklist.list_by_user(1).size(), 1u);
}

TEST_F(BlacklistServiceTest, RemoveOwn) {
  auto service = make();
  const auto added = service.add(alice, "sber", std::nullopt);
  ASSERT_EQ(added.status, BlacklistResultStatus::ok);

  const auto result = service.remove(alice, *added.entry_id);

  EXPECT_EQ(result.status, BlacklistResultStatus::ok);
  EXPECT_TRUE(blacklist.list_by_user(1).empty());
}

TEST_F(BlacklistServiceTest, RemoveOtherForbidden) {
  auto service = make();
  const auto added = service.add(alice, "sber", std::nullopt);

  const auto result = service.remove(bob, *added.entry_id);

  EXPECT_EQ(result.status, BlacklistResultStatus::forbidden);
  EXPECT_EQ(blacklist.list_by_user(1).size(), 1u);
}

TEST_F(BlacklistServiceTest, RemoveMissing) {
  const auto result = make().remove(alice, 999);

  EXPECT_EQ(result.status, BlacklistResultStatus::not_found);
}

TEST_F(BlacklistServiceTest, RemoveWithoutConsent) {
  const auto id = seed_entry();
  revoke(alice);

  const auto result = make().remove(alice, id);

  EXPECT_EQ(result.status, BlacklistResultStatus::consent_required);
  EXPECT_EQ(blacklist.list_by_user(1).size(), 1u);
}

TEST_F(BlacklistServiceTest, RemoveUnknownUserForbidden) {
  const ExternalUserId ghost{9999};
  const auto id = seed_entry();

  const auto result = make().remove(ghost, id);

  EXPECT_EQ(result.status, BlacklistResultStatus::forbidden);
}

TEST_F(BlacklistServiceTest, ListReturnsOwnOnly) {
  auto service = make();
  ASSERT_EQ(service.add(alice, "sber", std::nullopt).status, BlacklistResultStatus::ok);
  ASSERT_EQ(service.add(bob, "tinkoff", std::nullopt).status, BlacklistResultStatus::ok);

  const auto result = service.list(alice);

  ASSERT_EQ(result.status, BlacklistResultStatus::ok);
  ASSERT_EQ(result.entries.size(), 1u);
  EXPECT_EQ(result.entries[0].value_hash, "sha256:sber");
}

TEST_F(BlacklistServiceTest, ListUnknownUserForbidden) {
  const ExternalUserId ghost{9999};

  const auto result = make().list(ghost);

  EXPECT_EQ(result.status, BlacklistResultStatus::forbidden);
  EXPECT_TRUE(result.entries.empty());
}

TEST_F(BlacklistServiceTest, ApproveByAdmin) {
  auto service = make();
  const auto added = service.add(alice, "sber", std::nullopt);

  const auto result = service.approve(admin, *added.entry_id);

  EXPECT_EQ(result.status, BlacklistResultStatus::ok);
  EXPECT_TRUE(blacklist.is_approved("sha256:sber"));

  const auto entries = blacklist.list_by_user(1);
  ASSERT_EQ(entries.size(), 1u);
  EXPECT_EQ(entries[0].status, BlacklistStatus::approved);
  ASSERT_TRUE(entries[0].moderated_by.has_value());
  EXPECT_EQ(*entries[0].moderated_by, 3);
  EXPECT_TRUE(entries[0].moderated_at.has_value());
}

TEST_F(BlacklistServiceTest, ApproveByModerator) {
  auto service = make();
  const auto added = service.add(bob, "tinkoff", std::nullopt);

  const auto result = service.approve(moderator, *added.entry_id);

  EXPECT_EQ(result.status, BlacklistResultStatus::ok);
  EXPECT_TRUE(blacklist.is_approved("sha256:tinkoff"));
}

TEST_F(BlacklistServiceTest, ApproveByRegularUserForbidden) {
  auto service = make();
  const auto added = service.add(alice, "sber", std::nullopt);

  EXPECT_EQ(service.approve(alice, *added.entry_id).status, BlacklistResultStatus::forbidden);
  EXPECT_EQ(service.approve(bob, *added.entry_id).status, BlacklistResultStatus::forbidden);
  EXPECT_FALSE(blacklist.is_approved("sha256:sber"));
}

TEST_F(BlacklistServiceTest, ApproveMissing) {
  const auto result = make().approve(admin, 999);

  EXPECT_EQ(result.status, BlacklistResultStatus::not_found);
}

TEST_F(BlacklistServiceTest, RejectByAdminMarksRejected) {
  auto service = make();
  const auto added = service.add(alice, "sber", std::nullopt);

  const auto result = service.reject(admin, *added.entry_id);

  EXPECT_EQ(result.status, BlacklistResultStatus::ok);
  EXPECT_FALSE(blacklist.is_approved("sha256:sber"));

  const auto entries = blacklist.list_by_user(1);
  ASSERT_EQ(entries.size(), 1u);
  EXPECT_EQ(entries[0].status, BlacklistStatus::rejected);
  ASSERT_TRUE(entries[0].moderated_by.has_value());
  EXPECT_EQ(*entries[0].moderated_by, 3);
}

TEST_F(BlacklistServiceTest, PendingIsNotApproved) {
  auto service = make();
  const auto added = service.add(alice, "sber", std::nullopt);
  ASSERT_EQ(added.status, BlacklistResultStatus::ok);

  EXPECT_FALSE(blacklist.is_approved("sha256:sber"));
  EXPECT_EQ(service.list_pending(admin).entries.size(), 1u);
}

TEST_F(BlacklistServiceTest, ListPendingAdminOnly) {
  auto service = make();
  ASSERT_EQ(service.add(alice, "sber", std::nullopt).status, BlacklistResultStatus::ok);
  const auto bob_added = service.add(bob, "tinkoff", std::nullopt);
  ASSERT_EQ(bob_added.status, BlacklistResultStatus::ok);

  const auto admin_pending = service.list_pending(admin);
  EXPECT_EQ(admin_pending.status, BlacklistResultStatus::ok);
  EXPECT_EQ(admin_pending.entries.size(), 2u);

  const auto moderator_pending = service.list_pending(moderator);
  EXPECT_EQ(moderator_pending.status, BlacklistResultStatus::ok);
  EXPECT_EQ(moderator_pending.entries.size(), 2u);

  EXPECT_EQ(service.list_pending(alice).status, BlacklistResultStatus::forbidden);

  ASSERT_EQ(service.approve(admin, *bob_added.entry_id).status, BlacklistResultStatus::ok);
  EXPECT_EQ(service.list_pending(admin).entries.size(), 1u);
}

TEST_F(BlacklistServiceTest, ListPendingUnknownUserForbidden) {
  const ExternalUserId ghost{9999};

  const auto result = make().list_pending(ghost);

  EXPECT_EQ(result.status, BlacklistResultStatus::forbidden);
}
