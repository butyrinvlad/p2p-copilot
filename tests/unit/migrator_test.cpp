#include <gtest/gtest.h>

#include <stdexcept>
#include <string>
#include <string_view>

#include "p2p/adapters/storage/migrator.hpp"
#include "support/db_cleanup.hpp"
#include "support/temp_dir.hpp"

namespace {

using p2p::adapters::storage::Migrator;

class MigratorFilesTest : public ::testing::Test {
 protected:
  p2p::test::TempDir dir_;
};

class MigratorDbTest : public ::testing::Test {
 protected:
  void SetUp() override {
    dsn_ = p2p::test::test_database_url();
    if (dsn_.empty()) {
      GTEST_SKIP() << "P2P_TEST_DATABASE_URL is not set: integration tests are skipped";
    }
  }

  void TearDown() override {
    if (dsn_.empty() || version_.empty() || table_.empty()) return;
    try {
      p2p::test::exec_sql(dsn_, "DROP TABLE IF EXISTS " + table_ + ";" +
                                   "DELETE FROM schema_migrations WHERE version = '" + version_ +
                                   "';");
    } catch (...) {
      // Уборка не должна маскировать результат теста.
    }
  }

  std::string dsn_;
  std::string version_;
  std::string table_;
  p2p::test::TempDir dir_;
};

}  // namespace

TEST_F(MigratorFilesTest, ParsesVersionsAndNamesInOrder) {
  dir_.write("0002_second.sql", "SELECT 2;");
  dir_.write("0001_init.sql", "SELECT 1;");
  dir_.write("notes.txt", "ignored");

  Migrator migrator{"", dir_.path()};
  const auto files = migrator.load_files();

  ASSERT_EQ(files.size(), 2u);
  EXPECT_EQ(files[0].version, "0001");
  EXPECT_EQ(files[0].name, "init");
  EXPECT_EQ(files[1].version, "0002");
  EXPECT_EQ(files[1].name, "second");
}

TEST_F(MigratorFilesTest, ChecksumIgnoresLineEndings) {
  dir_.write("0001_init.sql", "SELECT 1;\nSELECT 2;\n");
  const auto lf_checksum = Migrator{"", dir_.path()}.load_files().at(0).checksum;

  dir_.write("0001_init.sql", "SELECT 1;\r\nSELECT 2;\r\n");
  const auto crlf_checksum = Migrator{"", dir_.path()}.load_files().at(0).checksum;

  EXPECT_EQ(lf_checksum, crlf_checksum);
}

TEST_F(MigratorFilesTest, ChecksumChangesWithContent) {
  dir_.write("0001_init.sql", "SELECT 1;");
  const auto first = Migrator{"", dir_.path()}.load_files().at(0).checksum;

  dir_.write("0001_init.sql", "SELECT 2;");
  const auto second = Migrator{"", dir_.path()}.load_files().at(0).checksum;

  EXPECT_NE(first, second);
}

TEST_F(MigratorFilesTest, RejectsDuplicateVersion) {
  dir_.write("0001_first.sql", "SELECT 1;");
  dir_.write("0001_second.sql", "SELECT 2;");

  Migrator migrator{"", dir_.path()};
  EXPECT_THROW((void)migrator.load_files(), std::runtime_error);
}

TEST_F(MigratorFilesTest, RejectsMissingDirectory) {
  Migrator migrator{"", dir_.path() / "does-not-exist"};
  EXPECT_THROW((void)migrator.load_files(), std::runtime_error);
}

TEST_F(MigratorDbTest, AppliesOnceAndIsIdempotent) {
  version_ = "9001";
  table_ = "p2p_test_idempotent";
  dir_.write(version_ + "_create.sql", "CREATE TABLE " + table_ + " (id integer);");

  Migrator migrator{dsn_, dir_.path()};

  EXPECT_EQ(migrator.run(false), 1);
  EXPECT_EQ(migrator.run(false), 0);
}

TEST_F(MigratorDbTest, DryRunDoesNotApplyAnything) {
  version_ = "9002";
  table_ = "p2p_test_dry_run";
  dir_.write(version_ + "_create.sql", "CREATE TABLE " + table_ + " (id integer);");

  Migrator migrator{dsn_, dir_.path()};

  EXPECT_EQ(migrator.run(true), 1);
  EXPECT_FALSE(p2p::test::table_exists(dsn_, table_));

  // После dry-run обычный запуск должен применить миграцию.
  EXPECT_EQ(migrator.run(false), 1);
  EXPECT_TRUE(p2p::test::table_exists(dsn_, table_));
}

TEST_F(MigratorDbTest, ChangedAppliedMigrationIsRejected) {
  version_ = "9003";
  table_ = "p2p_test_checksum";
  dir_.write(version_ + "_create.sql", "CREATE TABLE " + table_ + " (id integer);");

  Migrator migrator{dsn_, dir_.path()};
  ASSERT_EQ(migrator.run(false), 1);

  dir_.write(version_ + "_create.sql", "CREATE TABLE " + table_ + " (id bigint);");

  EXPECT_THROW((void)migrator.run(false), std::runtime_error);
}
