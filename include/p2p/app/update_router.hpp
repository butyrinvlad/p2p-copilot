#pragma once

#include <cstddef>
#include <cstdint>
#include <string>
#include <vector>

#include "p2p/app/disclaimer.hpp"
#include "p2p/app/journal_period.hpp"
#include "p2p/app/messages.hpp"
#include "p2p/app/ports.hpp"
#include "p2p/domain/consent.hpp"
#include "p2p/domain/ports.hpp"
#include "p2p/domain/ports/offer_repository.hpp"

namespace p2p::app {

class ScanService;
class RiskService;
class BlacklistService;
class TradeService;
class JournalFsm;
class AlertService;
class AlertFsm;
struct JournalDraft;
struct AlertDraft;
struct ScanFilters;

// Единственное место, где принимаются решения по входящему апдейту.
// Ничего не отправляет: возвращает ответы, отправка — забота адаптера.
class UpdateRouter {
 public:
  UpdateRouter(domain::IUserRepository& users, domain::IConsentRepository& consents,
               IUpdateDedup& dedup, IHasher& hasher, ILogSink& log, ScanService* scans = nullptr,
               RiskService* risk_service = nullptr, BlacklistService* blacklist_service = nullptr,
               TradeService* trade_service = nullptr, JournalFsm* journal_fsm = nullptr,
               domain::IOfferRepository* offers = nullptr, AlertService* alert_service = nullptr,
               AlertFsm* alert_fsm = nullptr);

  // Для тестов: подменяем документ, чтобы проверить сценарий «текст изменили».
  UpdateRouter(domain::IUserRepository& users, domain::IConsentRepository& consents,
               IUpdateDedup& dedup, IHasher& hasher, ILogSink& log, DisclaimerDocument disclaimer,
               ScanService* scans = nullptr, RiskService* risk_service = nullptr,
               BlacklistService* blacklist_service = nullptr, TradeService* trade_service = nullptr,
               JournalFsm* journal_fsm = nullptr, domain::IOfferRepository* offers = nullptr,
               AlertService* alert_service = nullptr, AlertFsm* alert_fsm = nullptr);

  [[nodiscard]] std::vector<OutgoingMessage> handle(const IncomingUpdate& update);

 private:
  [[nodiscard]] std::vector<OutgoingMessage> handle_command(const IncomingUpdate& update);
  [[nodiscard]] std::vector<OutgoingMessage> handle_callback(const IncomingUpdate& update);
  [[nodiscard]] std::vector<OutgoingMessage> handle_start(const IncomingUpdate& update);
  [[nodiscard]] std::vector<OutgoingMessage> handle_scan(const IncomingUpdate& update);
  [[nodiscard]] std::vector<OutgoingMessage> handle_scan_callback(const IncomingUpdate& update);
  [[nodiscard]] std::vector<OutgoingMessage> handle_spread(const IncomingUpdate& update);
  [[nodiscard]] std::vector<OutgoingMessage> handle_risk(const IncomingUpdate& update);
  [[nodiscard]] std::vector<OutgoingMessage> handle_blacklist(const IncomingUpdate& update);
  [[nodiscard]] std::vector<OutgoingMessage> handle_admin(const IncomingUpdate& update);

  // /journal: add (FSM), list, stats, export.
  [[nodiscard]] std::vector<OutgoingMessage> handle_journal(const IncomingUpdate& update);
  [[nodiscard]] OutgoingMessage handle_journal_fsm_input(const IncomingUpdate& update,
                                                         const JournalDraft& draft);
  [[nodiscard]] std::vector<OutgoingMessage> handle_journal_callback(const IncomingUpdate& update);
  [[nodiscard]] OutgoingMessage render_journal_list(const IncomingUpdate& update, Period period,
                                                    std::size_t page);
  [[nodiscard]] OutgoingMessage render_journal_stats(const IncomingUpdate& update, Period period);
  [[nodiscard]] OutgoingMessage render_journal_export(const IncomingUpdate& update);

  // /alerts: set (FSM), list, off, remove + alert:* callbacks.
  [[nodiscard]] std::vector<OutgoingMessage> handle_alerts(const IncomingUpdate& update);
  [[nodiscard]] OutgoingMessage handle_alert_fsm_input(const IncomingUpdate& update,
                                                       const AlertDraft& draft);
  [[nodiscard]] std::vector<OutgoingMessage> handle_alert_callback(const IncomingUpdate& update);

  // Общий путь для /scan и callback-фильтров scan:*: запрос снимка и отрисовка.
  [[nodiscard]] std::vector<OutgoingMessage> scan_reply(std::int64_t chat_id,
                                                       const ScanFilters& filters);

  [[nodiscard]] OutgoingMessage disclaimer_prompt(std::int64_t chat_id) const;

  // Токен кнопки — префикс sha256 текста: смена текста делает старые кнопки недействительными
  // даже если номер версии не подняли.
  [[nodiscard]] std::string consent_token() const;

  domain::IUserRepository& users_;
  domain::IConsentRepository& consents_;
  IUpdateDedup& dedup_;
  ILogSink& log_;

  DisclaimerDocument disclaimer_;
  domain::ConsentVersion consent_version_;

  ScanService* scans_{nullptr};
  RiskService* risk_service_{nullptr};
  BlacklistService* blacklist_service_{nullptr};
  TradeService* trade_service_{nullptr};
  JournalFsm* journal_fsm_{nullptr};
  domain::IOfferRepository* offers_{nullptr};
  AlertService* alert_service_{nullptr};
  AlertFsm* alert_fsm_{nullptr};
};

}  // namespace p2p::app
