#include "p2p/app/alert_fsm.hpp"

#include <utility>

namespace p2p::app {

AlertFsm::AlertFsm(std::chrono::minutes ttl, NowFn now) : ttl_(ttl), now_(std::move(now)) {}

bool AlertFsm::expired(const AlertDraft& draft) const {
  return draft.step != AlertStep::idle && (now_() - draft.started_at) > ttl_;
}

std::optional<AlertDraft> AlertFsm::get(const domain::ExternalUserId& actor) {
  std::lock_guard<std::mutex> lock(mu_);
  const auto it = drafts_.find(actor);
  if (it == drafts_.end()) return std::nullopt;
  if (expired(it->second)) {
    drafts_.erase(it);
    return std::nullopt;
  }
  return it->second;
}

AlertDraft AlertFsm::start(const domain::ExternalUserId& actor) {
  AlertDraft draft;
  draft.step = AlertStep::min_net_profit;
  draft.started_at = now_();

  std::lock_guard<std::mutex> lock(mu_);
  drafts_[actor] = draft;
  return draft;
}

std::optional<AlertDraft> AlertFsm::put(const domain::ExternalUserId& actor, AlertDraft draft) {
  std::lock_guard<std::mutex> lock(mu_);
  const auto it = drafts_.find(actor);
  if (it == drafts_.end()) return std::nullopt;
  if (expired(it->second)) {
    drafts_.erase(it);
    return std::nullopt;
  }

  draft.started_at = it->second.started_at;  // TTL не продлевается шагами
  drafts_[actor] = draft;
  return draft;
}

void AlertFsm::clear(const domain::ExternalUserId& actor) {
  std::lock_guard<std::mutex> lock(mu_);
  drafts_.erase(actor);
}

}  // namespace p2p::app
