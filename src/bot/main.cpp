#include <atomic>
#include <chrono>
#include <csignal>
#include <cstdio>
#include <exception>
#include <memory>
#include <string>
#include <thread>
#include <utility>
#include <vector>

#include "p2p/adapters/http/health_server.hpp"
#include "p2p/adapters/scanners/mock_provider.hpp"
#include "p2p/adapters/storage/db_probe.hpp"
#include "p2p/adapters/storage/postgres_alerts.hpp"
#include "p2p/adapters/storage/postgres_blacklist.hpp"
#include "p2p/adapters/storage/postgres_offers.hpp"
#include "p2p/adapters/storage/postgres_store.hpp"
#include "p2p/adapters/storage/postgres_trades.hpp"
#include "p2p/adapters/telegram/tg_bot.hpp"
#include "p2p/app/alert_fsm.hpp"
#include "p2p/app/alert_service.hpp"
#include "p2p/app/alert_worker.hpp"
#include "p2p/app/blacklist_service.hpp"
#include "p2p/app/disclaimer.hpp"
#include "p2p/app/journal_fsm.hpp"
#include "p2p/app/risk_service.hpp"
#include "p2p/app/scan_service.hpp"
#include "p2p/app/trade_service.hpp"
#include "p2p/app/update_router.hpp"
#include "p2p/infra/app_services.hpp"
#include "p2p/infra/build_info.hpp"
#include "p2p/infra/config.hpp"
#include "p2p/infra/logging.hpp"
#include "p2p/infra/redaction.hpp"
#include "p2p/infra/thread_pool.hpp"

namespace {

std::atomic<bool> g_stop{false};

extern "C" void handle_signal(int) { g_stop.store(true); }

void wait_for_shutdown() {
  while (!g_stop.load()) {
    std::this_thread::sleep_for(std::chrono::milliseconds(100));
  }
}

}  // namespace

int main() {
  using namespace p2p;

  try {
    const auto config = infra::Config::from_env(infra::RunMode::App);

    auto redactions = std::make_shared<infra::RedactionRegistry>();
    for (const auto& secret : config.secrets()) redactions->add(secret);

    infra::init_logging(config.log_level, config.app_env, std::move(redactions));

    const auto info = infra::build_info();
    LOG_INFO("p2p-copilot starting: version={} commit={} env={}", info.version, info.commit,
             config.app_env);

    // Порядок важен: адаптеры живут дольше сервисов, сервисы — дольше роутера.
    adapters::storage::PostgresStore store{config.database_url.get(), config.db_pool_size};
    adapters::storage::PostgresOfferRepository offers{config.database_url.get(),
                                                      config.db_pool_size};
    adapters::storage::PostgresBlacklistRepository blacklist_repo{config.database_url.get(),
                                                                  config.db_pool_size};
    adapters::storage::PostgresTradeRepository trade_repo{config.database_url.get(),
                                                          config.db_pool_size};
    adapters::storage::PostgresAlertRepository alert_repo{config.database_url.get(),
                                                          config.db_pool_size};
    adapters::scanners::MockProvider provider{
        adapters::scanners::MockProviderOptions{"mock", config.mock_provider_seed}};
    infra::MemoryUpdateDedup dedup;
    infra::Sha256Hasher hasher;
    infra::SpdlogLogSink log_sink;

    // Хэш того же дисклеймера и тем же hasher, что роутер пишет при согласии (/start):
    // BlacklistService сверяет с ним consent для write-команд.
    const std::string disclaimer_sha256 = hasher.sha256(app::current_disclaimer().text);
    app::BlacklistService blacklist_service{blacklist_repo, store, store, hasher,
                                            disclaimer_sha256};
    app::RiskService risk_service{offers, blacklist_repo, hasher};
    app::TradeService trade_service{trade_repo, store, store, hasher, disclaimer_sha256};
    app::AlertService alert_service{alert_repo, store, store, hasher, disclaimer_sha256};
    app::JournalFsm journal_fsm;
    app::AlertFsm alert_fsm;
    app::ScanService scans{provider, offers, config.mock_provider_enabled, app::ScanSettings{}};
    app::UpdateRouter router{store, store, dedup, hasher, log_sink, &scans, &risk_service,
                             &blacklist_service, &trade_service, &journal_fsm, &offers,
                             &alert_service, &alert_fsm};
    infra::ThreadPool workers{config.worker_threads};

    std::vector<adapters::http::HealthProbe> probes;
    probes.push_back(adapters::http::HealthProbe{
        "postgres", adapters::storage::make_postgres_probe(config.database_url.get(),
                                                           config.db_connect_timeout_s)});

    adapters::http::HealthServer health{config.http_host, config.http_port, std::move(probes)};
    health.start();
    LOG_INFO("health endpoints: GET http://{}:{}/healthz, /readyz", config.http_host,
             config.http_port);

    adapters::telegram::TelegramBot bot{
        adapters::telegram::BotOptions{config.telegram_token.get(), 10, 100}, router, workers};
    app::AlertWorker alert_worker{
        scans, risk_service, alert_repo, log_sink,
        [&bot](const app::OutgoingMessage& message) { bot.send(message); },
        std::chrono::seconds{config.alerts_interval_seconds}};
    bot.start();
    alert_worker.start();

    std::signal(SIGINT, handle_signal);
    std::signal(SIGTERM, handle_signal);

    wait_for_shutdown();

    LOG_INFO("shutdown requested: stopping alert worker, telegram, draining workers, stopping http");
    alert_worker.stop();
    bot.stop();
    workers.shutdown();
    health.stop();

    infra::shutdown_logging();
    return 0;
  } catch (const infra::ConfigError& error) {
    std::fprintf(stderr, "configuration error: %s\n", error.what());
    return 2;
  } catch (const std::exception& error) {
    std::fprintf(stderr, "fatal: %s\n", error.what());
    return 1;
  }
}
