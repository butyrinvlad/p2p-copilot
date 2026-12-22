#include <gtest/gtest.h>

#include <string>
#include <string_view>
#include <type_traits>

#include "p2p/infra/config.hpp"
#include "p2p/infra/redaction.hpp"

namespace {

using p2p::infra::extract_url_password;
using p2p::infra::RedactionRegistry;

constexpr std::string_view kDsn = "postgresql://p2p:s3cret@db:5432/p2p";

}  // namespace

TEST(Redaction, MasksRegisteredSecret) {
  RedactionRegistry registry;
  registry.add(std::string{kDsn});

  const auto text = registry.redact("connect failed: " + std::string{kDsn} + " (timeout)");

  EXPECT_EQ(text.find(kDsn), std::string::npos);
  EXPECT_NE(text.find(RedactionRegistry::kMask), std::string::npos);
  EXPECT_NE(text.find("(timeout)"), std::string::npos);
}

TEST(Redaction, MasksSecretInsideJson) {
  RedactionRegistry registry;
  registry.add("s3cret");

  const auto text = registry.redact(R"({"dsn":"postgresql://p2p:s3cret@db:5432/p2p"})");

  EXPECT_EQ(text.find("s3cret"), std::string::npos);
  EXPECT_NE(text.find("\"dsn\""), std::string::npos);
}

TEST(Redaction, ExtractsPasswordFromUrl) {
  EXPECT_EQ(extract_url_password(kDsn), "s3cret");
  EXPECT_EQ(extract_url_password("redis://:p@ss@redis:6379/0"), "p@ss");
  EXPECT_EQ(extract_url_password("postgresql://p2p@db:5432/p2p"), "");
  EXPECT_EQ(extract_url_password("not-a-url"), "");
}

TEST(Redaction, IgnoresTooShortSecrets) {
  RedactionRegistry registry;
  registry.add("abc");

  EXPECT_EQ(registry.size(), 0u);
  EXPECT_EQ(registry.redact("abc"), "abc");
}

TEST(Redaction, PrefersLongestSecret) {
  RedactionRegistry registry;
  registry.add("abcdef");
  registry.add("abcdefghij");

  const auto text = registry.redact("value=abcdefghij");

  EXPECT_EQ(text, "value=***");
}

TEST(Redaction, EmptyRegistryPassesTextThrough) {
  RedactionRegistry registry;

  EXPECT_EQ(registry.redact("plain text"), "plain text");
}

TEST(Redaction, DeduplicatesSameSecret) {
  RedactionRegistry registry;
  registry.add("s3cret");
  registry.add("s3cret");

  EXPECT_EQ(registry.size(), 1u);
}

TEST(SecretType, IsNotImplicitlyConvertibleToString) {
  // Компиляционная гарантия: Secret нельзя случайно передать в fmt/ostream.
  static_assert(!std::is_convertible_v<p2p::infra::Secret, std::string>);
  static_assert(!std::is_convertible_v<p2p::infra::Secret, std::string_view>);
}
