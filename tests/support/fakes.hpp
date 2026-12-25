#pragma once

#include <algorithm>
#include <chrono>
#include <cstddef>
#include <cstdint>
#include <map>
#include <optional>
#include <set>
#include <stdexcept>
#include <string>
#include <string_view>
#include <unordered_map>
#include <unordered_set>
#include <utility>
#include <vector>

#include "p2p/app/ports.hpp"
#include "p2p/domain/blacklist.hpp"
#include "p2p/domain/ports.hpp"
#include "p2p/domain/ports/alert_repository.hpp"
#include "p2p/domain/ports/blacklist_repository.hpp"
#include "p2p/domain/ports/offer_repository.hpp"
#include "p2p/domain/ports/trade_repository.hpp"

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

  void add_user(domain::ExternalUserId external_id, std::int64_t internal_id,
                domain::UserRole role) {
    domain::User user;
    user.id = internal_id;
    user.external_id = external_id;
    user.role = role;
    user.status = domain::UserStatus::active;
    users[external_id] = std::move(user);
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
    ++find_calls;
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

  // Тестовый помощник: кладёт ставку в отдельный снимок и выставляет последний snapshot_id.
  void seed_offer(const domain::P2POffer& offer) {
    domain::ProviderSnapshot snapshot;
    snapshot.provider_code = offer.platform_code;
    snapshot.offers.push_back(offer);
    snapshots.push_back(std::move(snapshot));
    if (offer.snapshot_id > last_snapshot_id) last_snapshot_id = offer.snapshot_id;
  }

  std::vector<domain::ProviderSnapshot> snapshots;
  std::int64_t last_id{0};
  std::int64_t last_snapshot_id{0};
  bool assign_ids{true};
  int find_calls{0};
};

class FakeBlacklistRepository final : public domain::IBlacklistRepository {
 public:
  std::optional<std::int64_t> add(const domain::BlacklistEntry& entry) override {
    for (const auto& existing : entries_) {
      if (existing.type == entry.type && existing.value_hash == entry.value_hash &&
          existing.added_by == entry.added_by) {
        return std::nullopt;  // UNIQUE (type, value_hash, added_by)
      }
    }

    domain::BlacklistEntry copy = entry;
    copy.id = next_id_++;
    copy.status = domain::BlacklistStatus::pending;
    entries_.push_back(std::move(copy));
    return entries_.back().id;
  }

  domain::RemoveOutcome remove(std::int64_t entry_id, std::int64_t user_id) override {
    for (auto it = entries_.begin(); it != entries_.end(); ++it) {
      if (it->id != entry_id) continue;
      if (it->added_by != user_id) return domain::RemoveOutcome::not_owned;
      entries_.erase(it);
      return domain::RemoveOutcome::removed;
    }
    return domain::RemoveOutcome::not_found;
  }

  std::vector<domain::BlacklistEntry> list_by_user(std::int64_t user_id) override {
    std::vector<domain::BlacklistEntry> result;
    for (const auto& entry : entries_) {
      if (entry.added_by == user_id) result.push_back(entry);
    }
    return result;
  }

  std::vector<domain::BlacklistEntry> list_pending() override {
    std::vector<domain::BlacklistEntry> result;
    for (const auto& entry : entries_) {
      if (entry.status == domain::BlacklistStatus::pending) result.push_back(entry);
    }
    return result;
  }

  bool moderate(std::int64_t entry_id, std::int64_t moderator_id,
                domain::BlacklistStatus new_status) override {
    for (auto& entry : entries_) {
      if (entry.id != entry_id) continue;
      entry.status = new_status;
      entry.moderated_by = moderator_id;
      entry.moderated_at = std::chrono::system_clock::time_point{std::chrono::seconds{1}};
      return true;
    }
    return false;
  }

  bool is_approved(const std::string& value_hash) override {
    for (const auto& entry : entries_) {
      if (entry.value_hash == value_hash &&
          entry.status == domain::BlacklistStatus::approved) {
        return true;
      }
    }
    return false;
  }

  // Тестовый помощник: возвращает id записи.
  std::int64_t seed(domain::BlacklistEntry entry) {
    if (entry.id == 0) entry.id = next_id_++;
    const auto id = entry.id;
    entries_.push_back(std::move(entry));
    return id;
  }

 private:
  std::vector<domain::BlacklistEntry> entries_;
  std::int64_t next_id_{1};
};

// Хранит сделки в памяти: id по порядку, выборки — как в SQL-репозитории
// (created_at DESC, id DESC), created_at по умолчанию — момент добавления.
class FakeTradeRepository final : public domain::ITradeRepository {
 public:
  std::int64_t add(const domain::Trade& trade) override {
    ++add_calls;
    if (fail_add) throw std::runtime_error("database is down");

    domain::Trade copy = trade;
    copy.id = next_id_++;
    if (copy.created_at == std::chrono::system_clock::time_point{}) {
      copy.created_at = std::chrono::system_clock::now();
    }
    trades_.push_back(std::move(copy));
    return trades_.back().id;
  }

  [[nodiscard]] std::vector<domain::Trade> list_by_user(std::int64_t user_id,
                                                        std::size_t limit,
                                                        std::size_t offset) override {
    const auto all = list_by_user_since(user_id, std::chrono::system_clock::time_point{});
    if (offset >= all.size()) return {};
    const auto end = std::min(all.size(), offset + limit);
    return std::vector<domain::Trade>(
        all.begin() + static_cast<std::ptrdiff_t>(offset),
        all.begin() + static_cast<std::ptrdiff_t>(end));
  }

  [[nodiscard]] std::size_t count_by_user(std::int64_t user_id) override {
    std::size_t count = 0;
    for (const auto& trade : trades_) {
      if (trade.user_id == user_id) ++count;
    }
    return count;
  }

  [[nodiscard]] std::vector<domain::Trade> list_by_user_since(
      std::int64_t user_id, std::chrono::system_clock::time_point since) override {
    std::vector<domain::Trade> result;
    for (const auto& trade : trades_) {
      if (trade.user_id == user_id && trade.created_at >= since) result.push_back(trade);
    }
    std::sort(result.begin(), result.end(), [](const domain::Trade& lhs, const domain::Trade& rhs) {
      if (lhs.created_at != rhs.created_at) return lhs.created_at > rhs.created_at;
      return lhs.id > rhs.id;
    });
    return result;
  }

  std::vector<domain::Trade> trades_;
  int add_calls{0};
  bool fail_add{false};

 private:
  std::int64_t next_id_{1};
};

// Правила алертов в памяти: id по порядку; list_enabled эмулирует JOIN users
// (только активные пользователи из seed_user).
class FakeAlertRepository final : public domain::IAlertRepository {
 public:
  std::int64_t add(const domain::Alert& alert) override {
    domain::Alert copy = alert;
    copy.id = next_id_++;
    alerts_.push_back(std::move(copy));
    return alerts_.back().id;
  }

  [[nodiscard]] std::vector<domain::Alert> list_by_user(std::int64_t user_id) override {
    std::vector<domain::Alert> result;
    for (const auto& alert : alerts_) {
      if (alert.user_id == user_id) result.push_back(alert);
    }
    std::sort(result.begin(), result.end(),
              [](const domain::Alert& lhs, const domain::Alert& rhs) { return lhs.id > rhs.id; });
    return result;
  }

  [[nodiscard]] std::vector<domain::EnabledAlert> list_enabled() override {
    std::vector<domain::EnabledAlert> result;
    for (const auto& alert : alerts_) {
      if (!alert.enabled) continue;
      const auto tg = user_tg_id_.find(alert.user_id);
      if (tg == user_tg_id_.end()) continue;
      if (blocked_users_.count(alert.user_id) != 0) continue;
      result.push_back(domain::EnabledAlert{alert, tg->second});
    }
    std::sort(result.begin(), result.end(),
              [](const domain::EnabledAlert& lhs, const domain::EnabledAlert& rhs) {
                return lhs.alert.id < rhs.alert.id;
              });
    return result;
  }

  std::size_t disable(std::int64_t user_id, std::optional<std::int64_t> alert_id) override {
    std::size_t affected = 0;
    for (auto& alert : alerts_) {
      if (alert.user_id != user_id || !alert.enabled) continue;
      if (alert_id && alert.id != *alert_id) continue;
      alert.enabled = false;
      ++affected;
    }
    return affected;
  }

  bool remove(std::int64_t user_id, std::int64_t alert_id) override {
    for (auto it = alerts_.begin(); it != alerts_.end(); ++it) {
      if (it->user_id == user_id && it->id == alert_id) {
        alerts_.erase(it);
        return true;
      }
    }
    return false;
  }

  // Тестовый помощник: регистрирует пользователя для эмуляции JOIN в list_enabled.
  void seed_user(std::int64_t user_id, std::int64_t tg_user_id, bool active = true) {
    if (active) {
      user_tg_id_[user_id] = tg_user_id;
      blocked_users_.erase(user_id);
    } else {
      user_tg_id_.erase(user_id);
      blocked_users_.insert(user_id);
    }
  }

  std::vector<domain::Alert> alerts_;
  std::unordered_map<std::int64_t, std::int64_t> user_tg_id_;
  std::unordered_set<std::int64_t> blocked_users_;

 private:
  std::int64_t next_id_{1};
};

class FakeHasher final : public app::IHasher {
 public:
  std::string sha256(std::string_view input) override {
    return "sha256:" + std::string(input);
  }
};

}  // namespace p2p::test
