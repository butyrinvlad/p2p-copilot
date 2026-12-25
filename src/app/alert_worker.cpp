#include "p2p/app/alert_worker.hpp"

#include <algorithm>
#include <chrono>
#include <initializer_list>
#include <string>
#include <string_view>
#include <unordered_map>
#include <utility>

#include "p2p/app/texts.hpp"
#include "p2p/domain/dynamic_money.hpp"
#include "p2p/domain/risk.hpp"

namespace p2p::app {
namespace {

using domain::Alert;
using domain::EnabledAlert;
using domain::P2POffer;

// Подстановка "{}" по порядку — как в update_router.cpp (ADR-008).
std::string format_text(std::string_view pattern, std::initializer_list<std::string> args) {
  std::string result;
  result.reserve(pattern.size() + 32);
  auto arg = args.begin();
  std::size_t pos = 0;
  while (pos < pattern.size()) {
    const auto placeholder = pattern.find("{}", pos);
    if (placeholder == std::string_view::npos || arg == args.end()) {
      result.append(pattern.substr(pos));
      break;
    }
    result.append(pattern.substr(pos, placeholder - pos));
    result.append(*arg);
    ++arg;
    pos = placeholder + 2;
  }
  return result;
}

// "HH:MM" -> минуты от полуночи (UTC); nullopt при ошибке формата.
std::optional<int> hhmm_to_minutes(std::string_view text) {
  if (text.size() != 5 || text[2] != ':') return std::nullopt;
  for (const std::size_t index : {std::size_t{0}, std::size_t{1}, std::size_t{3}, std::size_t{4}}) {
    if (text[index] < '0' || text[index] > '9') return std::nullopt;
  }
  const int hour = (text[0] - '0') * 10 + (text[1] - '0');
  const int minute = (text[3] - '0') * 10 + (text[4] - '0');
  if (hour < 0 || hour > 23 || minute < 0 || minute > 59) return std::nullopt;
  return hour * 60 + minute;
}

std::string route_platform(const P2POffer& buy, const P2POffer& sell) {
  if (buy.platform_code == sell.platform_code) return buy.platform_code;
  return buy.platform_code + "\xE2\x86\x92" + sell.platform_code;
}

bool contains(const std::vector<std::string>& values, std::string_view value) {
  return std::find(values.begin(), values.end(), value) != values.end();
}

std::string render_alert(const Alert& alert, const ScanCandidate& candidate, int risk_value) {
  const std::string route = route_platform(candidate.buy, candidate.sell);
  const std::string risk =
      risk_value < 0 ? std::string{"—"} : std::to_string(risk_value);
  return format_text(tr(TextKey::alert_notification),
                     {std::to_string(alert.id), route,
                      candidate.buy.price.to_string(2), candidate.sell.price.to_string(2),
                      candidate.profit.net_profit.to_string(2),
                      candidate.profit.net_profit_pct.to_string(2), risk});
}

}  // namespace

AlertWorker::AlertWorker(ScanService& scans, RiskService& risk,
                         domain::IAlertRepository& alerts, ILogSink& log, SendFn send,
                         std::chrono::seconds interval, NowFn now)
    : scans_(scans),
      risk_(risk),
      alerts_(alerts),
      log_(log),
      send_(std::move(send)),
      interval_(interval),
      now_(std::move(now)) {}

AlertWorker::~AlertWorker() { stop(); }

void AlertWorker::start() {
  if (interval_.count() <= 0) return;
  std::lock_guard<std::mutex> lock(mu_);
  if (started_) return;
  stop_.store(false);
  started_ = true;
  thread_ = std::thread([this] { loop(); });
}

void AlertWorker::stop() {
  std::thread to_join;
  {
    std::lock_guard<std::mutex> lock(mu_);
    if (!started_) return;
    stop_.store(true);
    to_join = std::move(thread_);
  }
  cv_.notify_all();
  if (to_join.joinable()) to_join.join();

  std::lock_guard<std::mutex> lock(mu_);
  started_ = false;
}

void AlertWorker::loop() {
  std::unique_lock<std::mutex> lock(mu_);
  while (!stop_.load()) {
    cv_.wait_for(lock, interval_, [this] { return stop_.load(); });
    if (stop_.load()) break;
    lock.unlock();
    try {
      (void)run_once();
    } catch (const std::exception& error) {
      log_.warn(std::string("AlertWorker: pass failed: ") + error.what());
    } catch (...) {
      log_.warn("AlertWorker: pass failed: unknown exception");
    }
    lock.lock();
  }
}

AlertWorkerRunResult AlertWorker::run_once() {
  AlertWorkerRunResult result;
  const auto now = now_();

  const auto enabled = alerts_.list_enabled();
  if (enabled.empty()) return result;

  cleanup_dedup(now);

  const auto scan_result = scans_.scan(domain::OfferQuery{}, ScanFilters{});
  if (scan_result.status != ScanStatus::ok) {
    log_.info("AlertWorker: scan returned non-ok status, pass skipped");
    return result;
  }

  // Risk считается один раз на кандидата за проход (а не на каждое правило).
  std::unordered_map<std::int64_t, domain::RiskResult> risk_cache;
  auto evaluate_risk = [&](const P2POffer& offer) -> const domain::RiskResult& {
    const auto found = risk_cache.find(offer.id);
    if (found != risk_cache.end()) return found->second;
    const auto inserted = risk_cache.emplace(offer.id, risk_.evaluate_for_offer(offer));
    return inserted.first->second;
  };

  for (const auto& enabled_alert : enabled) {
    ++result.rules_checked;
    const Alert& alert = enabled_alert.alert;

    for (const auto& candidate : scan_result.candidates) {
      // 1. assets/fiats: в MVP сканер работает только с парой USDT/RUB.
      if (!alert.assets.empty() && !contains(alert.assets, "USDT")) {
        ++result.skipped_filter;
        continue;
      }
      if (!alert.fiats.empty() && !contains(alert.fiats, "RUB")) {
        ++result.skipped_filter;
        continue;
      }

      // 2. payment_methods — обе ноги должны входить в список.
      if (!alert.payment_methods.empty()) {
        if (!contains(alert.payment_methods, candidate.buy.payment_method) ||
            !contains(alert.payment_methods, candidate.sell.payment_method)) {
          ++result.skipped_filter;
          continue;
        }
      }

      // 3. risk = max(buy, sell); обе ноги должны иметь ok-оценку.
      const auto& buy_risk = evaluate_risk(candidate.buy);
      const auto& sell_risk = evaluate_risk(candidate.sell);
      int risk_value = -1;
      if (buy_risk.status == domain::RiskStatus::ok &&
          sell_risk.status == domain::RiskStatus::ok && buy_risk.score && sell_risk.score) {
        risk_value = std::max(buy_risk.score->value, sell_risk.score->value);
      }
      if (alert.max_risk.has_value()) {
        if (risk_value < 0 || risk_value > *alert.max_risk) {
          ++result.skipped_risk;
          continue;
        }
      }

      // 4. min_net_profit: прибыль сканера всегда в RUB.
      if (alert.min_net_profit.has_value()) {
        if (alert.min_net_profit->currency() != "RUB") continue;  // правило не про RUB
        const auto net_profit =
            domain::DynamicMoney::from_minor(candidate.profit.net_profit.minor(), "RUB");
        if (net_profit.minor() < alert.min_net_profit->minor()) {
          ++result.skipped_threshold;
          continue;
        }
      }

      // 5. тихие часы: не отправляем и не копим.
      if (in_quiet_hours(alert.quiet_hours, now)) {
        ++result.skipped_quiet;
        continue;
      }

      // 6. дедуп по стабильным идентификаторам связки.
      const AlertKey key{alert.id, candidate.buy.platform_code, candidate.buy.external_id,
                         candidate.sell.platform_code, candidate.sell.external_id};
      if (!try_insert_dedup(key, now)) {
        ++result.skipped_dup;
        continue;
      }

      // 7. отправка.
      OutgoingMessage message;
      message.chat_id = enabled_alert.tg_user_id;
      message.text = render_alert(alert, candidate, risk_value);
      try {
        send_(message);
        ++result.alerts_sent;
      } catch (const std::exception& error) {
        log_.warn(std::string("AlertWorker: send failed: ") + error.what());
      }
    }
  }

  return result;
}

bool AlertWorker::in_quiet_hours(
    const std::optional<std::pair<std::string, std::string>>& quiet_hours,
    std::chrono::system_clock::time_point now) const {
  if (!quiet_hours) return false;
  const auto start = hhmm_to_minutes(quiet_hours->first);
  const auto end = hhmm_to_minutes(quiet_hours->second);
  if (!start || !end || *start == *end) return false;  // start == end -> нет тихих часов

  // Системные часы — UTC; берём минуты от полуночи UTC.
  const auto minutes_since_epoch =
      std::chrono::duration_cast<std::chrono::minutes>(now.time_since_epoch()).count();
  const int minute_of_day =
      static_cast<int>(((minutes_since_epoch % 1440) + 1440) % 1440);

  if (*start < *end) return minute_of_day >= *start && minute_of_day < *end;
  return minute_of_day >= *start || minute_of_day < *end;  // [start, 24:00) U [00:00, end)
}

void AlertWorker::cleanup_dedup(std::chrono::system_clock::time_point now) {
  std::lock_guard<std::mutex> lock(dedup_mu_);
  for (auto it = dedup_.begin(); it != dedup_.end();) {
    if (now - it->second > std::chrono::hours{1}) {
      it = dedup_.erase(it);
    } else {
      ++it;
    }
  }
}

bool AlertWorker::try_insert_dedup(const AlertKey& key,
                                   std::chrono::system_clock::time_point now) {
  std::lock_guard<std::mutex> lock(dedup_mu_);
  const auto found = dedup_.find(key);
  if (found != dedup_.end() && now - found->second <= std::chrono::hours{1}) return false;
  dedup_[key] = now;
  return true;
}

}  // namespace p2p::app
