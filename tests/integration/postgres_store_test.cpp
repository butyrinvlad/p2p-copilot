#include <gtest/gtest.h>

#include <cstdint>
#include <optional>
#include <string>

#include "p2p/adapters/storage/migrator.hpp"
#include "p2p/adapters/storage/postgres_store.hpp"
#include "support/db_cleanup.hpp"

#ifndef P2P_MIGRATIONS_DIR
#define P2P_MIGRATIONS_DIR "migrations"
#endif

namespace {

using p2p::adapters::storage::PostgresStore;
using p2p::domain::ConsentDocument;
using p2p::domain::ConsentVersion;
using p2p::domain::ExternalUserId;
using p2p::domain::UserStatus;

class PostgresStoreTest : public ::testing::Test {
 protected:
  void SetUp() override {
    dsn_ = p2p::test::test_database_url();
    if (dsn_.empty()) GTEST_SKIP() << "P2P_TEST_DATABASE_URL is not set";

    // Применяем реальные миграции: тест проверяет и схему, и код.
    p2p::adapters::storage::Migrator migrator{dsn_, P2P_MIGRATIONS_DIR};
    migrator.run(false);

    p2p::test::exec_sql(dsn_, cleanup_sql());
  }

  void TearDown() override {
    if (dsn_.empty()) return;
    try {
      p2p::test::exec_sql(dsn_, cleanup_sql());
    } catch (...) {
      // Уборка не должна маскировать результат теста.
    }
  }

  [[nodiscard]] std::string cleanup_sql() const {
    const auto id = std::to_string(user_id_);
    return "DELETE FROM user_consents WHERE user_id IN "
           "(SELECT id FROM users WHERE tg_user_id = " + id + ");" +
           "DELETE FROM users WHERE tg_user_id = " + id + ";";
  }

  [[nodiscard]] std::int64_t consent_rows() const {
    return p2p::test::query_count(
        dsn_,
        "SELECT count(*) FROM user_consents c JOIN users u ON u.id = c.user_id "
        "WHERE u.tg_user_id = " + std::to_string(user_id_));
  }

  static constexpr ExternalUserId user_id_ = 900000001;
  std::string dsn_;
};

}  // namespace

TEST_F(PostgresStoreTest, GrantCreatesActiveUserAndConsent) {
  PostgresStore store{dsn_, 2};
  const auto sha = std::string(64, 'a');

  EXPECT_FALSE(store.find_by_external_id(user_id_).has_value());
  EXPECT_FALSE(store.has_consent(user_id_, ConsentDocument::risk_disclaimer, sha));

  store.grant(user_id_, std::string{"tester"}, ConsentDocument::risk_disclaimer,
              ConsentVersion{"1.0", sha});

  const auto user = store.find_by_external_id(user_id_);
  ASSERT_TRUE(user.has_value());
  EXPECT_TRUE(user->status == UserStatus::active);
  EXPECT_EQ(user->consent_version.value_or(""), "1.0");
  EXPECT_TRUE(store.has_consent(user_id_, ConsentDocument::risk_disclaimer, sha));
  EXPECT_EQ(consent_rows(), 1);
}

TEST_F(PostgresStoreTest, GrantIsIdempotentForSameText) {
  PostgresStore store{dsn_, 2};
  const ConsentVersion version{"1.0", std::string(64, 'a')};

  store.grant(user_id_, std::nullopt, ConsentDocument::risk_disclaimer, version);
  store.grant(user_id_, std::nullopt, ConsentDocument::risk_disclaimer, version);

  EXPECT_EQ(consent_rows(), 1);
}

// Ключевой кейс: текст изменили, номер версии остался прежним.
// Старый ключ (user_id, document, version) проглотил бы вторую запись через ON CONFLICT.
TEST_F(PostgresStoreTest, ChangedTextIsANewConsentNotASwallowedConflict) {
  PostgresStore store{dsn_, 2};
  const ConsentVersion first{"1.0", std::string(64, 'a')};
  const ConsentVersion second{"1.0", std::string(64, 'b')};

  store.grant(user_id_, std::nullopt, ConsentDocument::risk_disclaimer, first);

  EXPECT_TRUE(store.has_consent(user_id_, ConsentDocument::risk_disclaimer, first.sha256));
  EXPECT_FALSE(store.has_consent(user_id_, ConsentDocument::risk_disclaimer, second.sha256));

  store.grant(user_id_, std::nullopt, ConsentDocument::risk_disclaimer, second);

  EXPECT_EQ(consent_rows(), 2);
  EXPECT_TRUE(store.has_consent(user_id_, ConsentDocument::risk_disclaimer, first.sha256));
  EXPECT_TRUE(store.has_consent(user_id_, ConsentDocument::risk_disclaimer, second.sha256));
}
