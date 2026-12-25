#include "p2p/app/journal_fsm.hpp"

#include <utility>

namespace p2p::app {

JournalFsm::JournalFsm(std::chrono::minutes ttl, NowFn now)
    : ttl_(ttl), now_(std::move(now)) {}

bool JournalFsm::expired(const JournalDraft& draft) const {
  return draft.step != JournalStep::idle && (now_() - draft.started_at) > ttl_;
}

std::optional<JournalDraft> JournalFsm::get(const domain::ExternalUserId& actor) {
  std::lock_guard<std::mutex> lock(mu_);
  const auto it = drafts_.find(actor);
  if (it == drafts_.end()) return std::nullopt;
  if (expired(it->second)) {
    drafts_.erase(it);
    return std::nullopt;
  }
  return it->second;
}

JournalDraft JournalFsm::start(const domain::ExternalUserId& actor) {
  JournalDraft draft;
  draft.step = JournalStep::platform;
  draft.started_at = now_();

  std::lock_guard<std::mutex> lock(mu_);
  drafts_[actor] = draft;
  return draft;
}

JournalDraft JournalFsm::start_from_spread(const domain::ExternalUserId& actor,
                                           std::int64_t buy_offer_id,
                                           std::int64_t sell_offer_id,
                                           const JournalDraft& prefilled) {
  JournalDraft draft = prefilled;
  draft.step = JournalStep::volume;
  draft.started_at = now_();
  draft.buy_offer_id = buy_offer_id;
  draft.sell_offer_id = sell_offer_id;

  std::lock_guard<std::mutex> lock(mu_);
  drafts_[actor] = draft;
  return draft;
}

std::optional<JournalDraft> JournalFsm::put(const domain::ExternalUserId& actor,
                                            JournalDraft draft) {
  std::lock_guard<std::mutex> lock(mu_);
  const auto it = drafts_.find(actor);
  if (it == drafts_.end()) return std::nullopt;
  if (expired(it->second)) {
    drafts_.erase(it);
    return std::nullopt;
  }

  // Момент старта не продлевается шагами: TTL считается от начала черновика.
  draft.started_at = it->second.started_at;
  drafts_[actor] = draft;
  return draft;
}

void JournalFsm::clear(const domain::ExternalUserId& actor) {
  std::lock_guard<std::mutex> lock(mu_);
  drafts_.erase(actor);
}

}  // namespace p2p::app
