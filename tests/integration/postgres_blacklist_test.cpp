#include <gtest/gtest.h>

#include <algorithm>
#include <cstdint>
#include <memory>
#include <optional>
#include <string>
#include <utility>

#include "p2p/adapters/storage/migrator.hpp"
#include "p2p/adapters/storage/postgres_blacklist.hpp"
#include "support/db_cleanup.hpp"

#ifndef P2P_MIGRATIONS_DIR
#define P2P_MIGRATIONS_DIR "migrations"
#endif

namespace {

using p2p::adapters::storage::PostgresBlacklistRepository;
using p2p::domain::BlacklistEntry;
using p2p::domain::BlacklistStatus;
using p2p::domain::BlacklistType;
using p2p::domain::RemoveOutcome;

// Выделенный диапазон tg_user_id, чтобы не пересекаться с postgres_store_test.
constexpr std::int64_t kAliceTg = 900000101;
constexpr std::int64_t kBobTg = 900000102;
constexpr std::int64_t kModeratorTg = 900000103;

class PostgresBlacklistTest : public ::testing::Test {
 protected:
  void SetUp() override {
    dsn_ = p2p::test::test_database_url();
    if (dsn_.empty()) GTEST_SKIP() << "P2P_TEST_DATABASE_URL is not set";

    // Реальные миграции: тест проверяет и схему 0007, и SQL репозитория.
    p2p::adapters::storage::Migrator migrator{dsn_, P2P_MIGRATIONS_DIR};
    migrator.run(false);

    p2p::test::exec_sql(dsn_, cleanup_sql());
    p2p::test::exec_sql(dsn_,
                        "INSERT INTO users (tg_user_id, status) VALUES "
                        "(900000101, 'active'), (900000102, 'active'), (900000103, 'active') "
                        "ON CONFLICT (tg_user_id) DO UPDATE SET status = 'active';");

    alice_id_ = user_id(kAliceTg);
    bob_id_ = user_id(kBobTg);
    moderator_id_ = user_id(kModeratorTg);
    ASSERT_GT(alice_id_, 0);
    ASSERT_GT(bob_id_, 0);
    ASSERT_GT(moderator_id_, 0);

    repo_ = std::make_unique<PostgresBlacklistRepository>(dsn_, 2);
  }

  void TearDown() override {
    repo_.reset();
    if (dsn_.empty()) return;
    try {
      p2p::test::exec_sql(dsn_, cleanup_sql());
    } catch (...) {
      // Уборка не должна маскировать результат теста.
    }
  }

  [[nodiscard]] std::int64_t user_id(std::int64_t tg_user_id) const {
    return p2p::test::query_count(
        dsn_, "SELECT id FROM users WHERE tg_user_id = " + std::to_string(tg_user_id));
  }

  static std::string cleanup_sql() {
    return "DELETE FROM blacklist_entries WHERE added_by IN "
           "(SELECT id FROM users WHERE tg_user_id IN "
           "(900000101, 900000102, 900000103));"
           "DELETE FROM users WHERE tg_user_id IN "
           "(900000101, 900000102, 900000103);";
  }

  static BlacklistEntry make_entry(std::int64_t added_by, std::string hash = "sha256:sber",
                                   std::optional<std::string> reason = std::nullopt) {
    BlacklistEntry entry;
    entry.type = BlacklistType::payment_method;
    entry.value_hash = std::move(hash);
    entry.reason = std::move(reason);
    entry.added_by = added_by;
    return entry;
  }

  std::string dsn_;
  std::int64_t alice_id_{0};
  std::int64_t bob_id_{0};
  std::int64_t moderator_id_{0};
  std::unique_ptr<PostgresBlacklistRepository> repo_;
};

}  // namespace

TEST_F(PostgresBlacklistTest, AddAndListByUser) {
  const auto id = repo_->add(make_entry(alice_id_, "sha256:sber", std::string{"test reason"}));
  ASSERT_TRUE(id.has_value());
  EXPECT_GT(*id, 0);

  const auto entries = repo_->list_by_user(alice_id_);
  ASSERT_EQ(entries.size(), 1u);
  EXPECT_EQ(entries[0].id, *id);
  EXPECT_EQ(entries[0].type, BlacklistType::payment_method);
  EXPECT_EQ(entries[0].status, BlacklistStatus::pending);
  EXPECT_EQ(entries[0].value_hash, "sha256:sber");
  EXPECT_EQ(entries[0].added_by, alice_id_);
  ASSERT_TRUE(entries[0].reason.has_value());
  EXPECT_EQ(*entries[0].reason, "test reason");
  EXPECT_FALSE(entries[0].moderated_by.has_value());
}

TEST_F(PostgresBlacklistTest, EmptyReasonIsStoredAsNull) {
  const auto id = repo_->add(make_entry(alice_id_, "sha256:sber", std::string{}));
  ASSERT_TRUE(id.has_value());

  const auto entries = repo_->list_by_user(alice_id_);
  ASSERT_EQ(entries.size(), 1u);
  EXPECT_FALSE(entries[0].reason.has_value());
}

TEST_F(PostgresBlacklistTest, AddDuplicateReturnsNullopt) {
  ASSERT_TRUE(repo_->add(make_entry(alice_id_, "sha256:sber")).has_value());
  EXPECT_FALSE(repo_->add(make_entry(alice_id_, "sha256:sber")).has_value());
  EXPECT_EQ(repo_->list_by_user(alice_id_).size(), 1u);
}

TEST_F(PostgresBlacklistTest, SameHashDifferentUsersAllowed) {
  ASSERT_TRUE(repo_->add(make_entry(alice_id_, "sha256:sber")).has_value());
  EXPECT_TRUE(repo_->add(make_entry(bob_id_, "sha256:sber")).has_value());
}

TEST_F(PostgresBlacklistTest, RemoveOwn) {
  const auto id = repo_->add(make_entry(alice_id_));
  ASSERT_TRUE(id.has_value());

  EXPECT_EQ(repo_->remove(*id, alice_id_), RemoveOutcome::removed);
  EXPECT_TRUE(repo_->list_by_user(alice_id_).empty());
}

TEST_F(PostgresBlacklistTest, RemoveOtherIsNotOwned) {
  const auto id = repo_->add(make_entry(alice_id_));
  ASSERT_TRUE(id.has_value());

  EXPECT_EQ(repo_->remove(*id, bob_id_), RemoveOutcome::not_owned);
  EXPECT_EQ(repo_->list_by_user(alice_id_).size(), 1u);
}

TEST_F(PostgresBlacklistTest, RemoveMissingIsNotFound) {
  EXPECT_EQ(repo_->remove(999999, alice_id_), RemoveOutcome::not_found);
}

TEST_F(PostgresBlacklistTest, ModerateApproveAndIsApproved) {
  const auto id = repo_->add(make_entry(alice_id_, "sha256:sber"));
  ASSERT_TRUE(id.has_value());
  ASSERT_TRUE(repo_->moderate(*id, moderator_id_, BlacklistStatus::approved));

  EXPECT_TRUE(repo_->is_approved("sha256:sber"));
  EXPECT_FALSE(repo_->is_approved("sha256:sbp"));

  const auto entries = repo_->list_by_user(alice_id_);
  ASSERT_EQ(entries.size(), 1u);
  EXPECT_EQ(entries[0].status, BlacklistStatus::approved);
  ASSERT_TRUE(entries[0].moderated_by.has_value());
  EXPECT_EQ(*entries[0].moderated_by, moderator_id_);
}

TEST_F(PostgresBlacklistTest, ModerateRejectDoesNotApprove) {
  const auto id = repo_->add(make_entry(alice_id_, "sha256:sber"));
  ASSERT_TRUE(id.has_value());
  ASSERT_TRUE(repo_->moderate(*id, moderator_id_, BlacklistStatus::rejected));

  EXPECT_FALSE(repo_->is_approved("sha256:sber"));

  const auto entries = repo_->list_by_user(alice_id_);
  ASSERT_EQ(entries.size(), 1u);
  EXPECT_EQ(entries[0].status, BlacklistStatus::rejected);
}

TEST_F(PostgresBlacklistTest, PendingNotApproved) {
  ASSERT_TRUE(repo_->add(make_entry(alice_id_, "sha256:sber")).has_value());
  EXPECT_FALSE(repo_->is_approved("sha256:sber"));
}

TEST_F(PostgresBlacklistTest, ListPendingOnlyPending) {
  const auto approved = repo_->add(make_entry(alice_id_, "sha256:sber"));
  const auto pending = repo_->add(make_entry(bob_id_, "sha256:sbp"));
  ASSERT_TRUE(approved.has_value());
  ASSERT_TRUE(pending.has_value());
  ASSERT_TRUE(repo_->moderate(*approved, moderator_id_, BlacklistStatus::approved));

  const auto entries = repo_->list_pending();
  const auto contains = [&entries](std::int64_t id) {
    return std::any_of(entries.begin(), entries.end(),
                       [id](const BlacklistEntry& entry) { return entry.id == id; });
  };
  EXPECT_FALSE(contains(*approved));
  EXPECT_TRUE(contains(*pending));
}

TEST_F(PostgresBlacklistTest, ModerateMissingReturnsFalse) {
  EXPECT_FALSE(repo_->moderate(999999, moderator_id_, BlacklistStatus::approved));
}
