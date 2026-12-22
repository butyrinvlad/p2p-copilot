#include "p2p/adapters/http/health_server.hpp"

#include <stdexcept>
#include <thread>
#include <utility>

#include <httplib.h>

#include "p2p/infra/build_info.hpp"
#include "p2p/infra/logging.hpp"

namespace p2p::adapters::http {

struct HealthServer::Impl {
  Impl(std::string bind_host, std::uint16_t bind_port)
      : host(std::move(bind_host)), port(bind_port) {}

  std::string host;
  std::uint16_t port;
  httplib::Server server;
  std::thread thread;
};

HealthServer::HealthServer(std::string host, std::uint16_t port, std::vector<HealthProbe> probes)
    : probes_(std::move(probes)), impl_(std::make_unique<Impl>(std::move(host), port)) {
  auto* server = &impl_->server;

  server->Get("/healthz", [](const httplib::Request&, httplib::Response& response) {
    // Liveness: процесс жив и event loop отвечает. Состояние БД здесь не проверяется.
    response.status = 200;
    response.set_content(std::string{R"({"status":"ok","commit":")"} +
                             std::string{infra::build_info().commit} + R"("})",
                         "application/json");
  });

  server->Get("/readyz", [this](const httplib::Request&, httplib::Response& response) {
    bool ready = true;
    std::string checks;

    for (const auto& probe : probes_) {
      bool ok = false;
      try {
        ok = probe.check && probe.check();
      } catch (const std::exception& error) {
        LOG_WARN("readiness probe '{}' threw: {}", probe.name, error.what());
        ok = false;
      }
      ready = ready && ok;

      if (!checks.empty()) checks.push_back(',');
      checks += "\"" + probe.name + "\":\"" + (ok ? "ok" : "fail") + "\"";
    }

    response.status = ready ? 200 : 503;
    response.set_content(std::string{R"({"status":")"} + (ready ? "ready" : "degraded") +
                             R"(","checks":{)" + checks + "}}",
                         "application/json");
  });
}

HealthServer::~HealthServer() { stop(); }

void HealthServer::start() {
  if (impl_->thread.joinable()) {
    throw std::logic_error("health server is already running");
  }

  if (!impl_->server.bind_to_port(impl_->host, impl_->port)) {
    throw std::runtime_error("cannot bind health server to " + impl_->host + ":" +
                             std::to_string(impl_->port));
  }

  impl_->thread = std::thread([server = &impl_->server] { server->listen_after_bind(); });
}

void HealthServer::stop() noexcept {
  if (!impl_) return;
  try {
    impl_->server.stop();
  } catch (...) {
  }
  if (impl_->thread.joinable()) impl_->thread.join();
}

}  // namespace p2p::adapters::http
