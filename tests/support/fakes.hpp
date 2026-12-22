#pragma once

#include <cstdint>
#include <map>
#include <optional>
#include <set>
#include <stdexcept>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

#include "p2p/app/ports.hpp"
#include "p2p/domain/ports.hpp"
#include "p2p/domain/ports/offer_repository.hpp"

namespace p2p::test {

class NullLogSink final : public app::ILogSink {
 public:
  void info(std::string_view) override {}
  void warn(std::string_view message) override { warnings.emplace_back(message); }

  std::vector<std::string> warnings;
};

class FakeUserRepository final : public domain::IUserRepository {
 public:
  std::optional<domain::User> find_by_external_id(domain::ExternalUserId external_id) override {
    ++find_calls;
    if (fail_find) throw std::runtime_error("database is down");

    const auto it = users.find(external_id);
    if (it == users.end()) return std::nullopt;
    return it->second;
  }

  std::map<domain::ExternalUserId, domain::User> users;
  int find_calls{0};
  bool fail_find{false};
};

// Эмулирует уникальный ключ (user_id, document, document_sha256) и ON CONFLICT DO NOTHING.
class FakeConsentRepository final : public domain::IConsentRepository {
 public:
  struct Record {
    domain::ExternalUserId user{0};
    domain::ConsentDocument document{domain::ConsentDocument::risk_disclaimer};
    domain::ConsentVersion version;
    std::optional<std::string> username;
  };

  [[nodiscard]] bool has_consent(domain::ExternalUserId external_id,
                                 domain::ConsentDocument document,
                                 std::string_view document_sha256) override {
    ++has_calls;
    if (fail_has) throw std::runtime_error("database is down");
    return find(external_id, document, document_sha256) != nullptr;
  }

  void grant(domain::ExternalUserId external_id, const std::optional<std::string>& username,
             domain::ConsentDocument document, const domain::ConsentVersion& consent_version) override {
    ++grant_calls;
    if (fail_grant) throw std::runtime_error("write failed");

    if (find(external_id, document, consent_version.sha256) != nullptr) return;  // DO NOTHING

    rows.push_back(Record{external_id, document, consent_version, username});
  }

  [[nodiscard]] const Record* find(domain::ExternalUserId external_id, domain::ConsentDocument document,
                                   std::string_view document_sha256) const {
    for (const auto& row : rows) {
      if (row.user == external_id && row.document == document &&
          row.version.sha256 == document_sha256) {
        return &row;
      }
    }
    return nullptr;
  }

  std::vector<Record> rows;
  int has_calls{0};
  int grant_calls{0};
  bool fail_has{false};
  bool fail_grant{false};
};

class FakeUpdateDedup final : public app::IUpdateDedup {
 public:
  [[nodiscard]] bool first_seen(std::int64_t update_id) override {
    return seen.insert(update_id).second;
  }

  std::set<std::int64_t> seen;
};

// Хранит снимки в памяти и раздаёт ставкам синтетические id.
class FakeOfferRepository final : public domain::IOfferRepository {
 public:
  void save_snapshot(domain::ProviderSnapshot& snapshot) override {
    if (assign_ids) {
      const std::int64_t snapshot_id = ++last_snapshot_id;
      for (auto& offer : snapshot.offers) {
        offer.id = ++last_id;
        offer.snapshot_id = snapshot_id;
      }
    }
    snapshots.push_back(snapshot);
  }

  [[nodiscard]] std::vector<domain::P2POffer> latest(std::string_view platform) override {
    if (snapshots.empty()) return {};
    if (!platform.empty() && snapshots.back().provider_code != platform) return {};
    return snapshots.back().offers;
  }

  [[nodiscard]] std::optional<domain::P2POffer> find_by_id(std::int64_t id) override {
    for (const auto& snapshot : snapshots) {
      for (const auto& offer : snapshot.offers) {
        if (offer.id == id) return offer;
      }
    }
    return std::nullopt;
  }

  [[nodiscard]] std::int64_t latest_snapshot_id(std::string_view platform) override {
    if (snapshots.empty()) return 0;
    if (!platform.empty() && snapshots.back().provider_code != platform) return 0;
    return last_snapshot_id;
  }

  std::vector<domain::ProviderSnapshot> snapshots;
  std::int64_t last_id{0};
  std::int64_t last_snapshot_id{0};
  bool assign_ids{true};
};

}  // namespace p2p::test
