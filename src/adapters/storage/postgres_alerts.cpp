#include "p2p/adapters/storage/postgres_alerts.hpp"

#include <chrono>
#include <cstdint>
#include <memory>
#include <optional>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

#include "p2p/adapters/storage/pqxx_abi_compat.hpp"

#include <pqxx/pqxx>

#include "p2p/adapters/storage/pg_pool.hpp"

namespace p2p::adapters::storage {
namespace {

using domain::Alert;
using domain::DynamicMoney;
using domain::EnabledAlert;

// pqxx 7.8.1 не умеет читать массивы через from_string (converts_from_string = false),
// поэтому TEXT[] разбираем через array_parser. Запись std::vector<std::string> в params
// работает (array_string_traits::into_buf).
std::vector<std::string> read_text_array(const pqxx::field& field) {
  std::vector<std::string> values;
  if (field.is_null()) return values;

  pqxx::array_parser parser = field.as_array();
  for (;;) {
    auto [juncture, value] = parser.get_next();
    using Juncture = pqxx::array_parser::juncture;
    if (juncture == Juncture::done) break;
    if (juncture == Juncture::string_value) {
      values.push_back(std::move(value));
    }
    // null_value и границы вложенных строк в MVP не используются.
  }
  return values;
}

std::optional<std::pair<std::string, std::string>> read_quiet_hours(const pqxx::row& row) {
  if (row["quiet_hours_start"].is_null() || row["quiet_hours_end"].is_null()) {
    return std::nullopt;
  }
  return std::make_pair(row["quiet_hours_start"].as<std::string>(),
                        row["quiet_hours_end"].as<std::string>());
}

std::optional<DynamicMoney> read_min_net_profit(const pqxx::row& row) {
  if (row["min_net_profit"].is_null() || row["min_net_profit_currency"].is_null()) {
    return std::nullopt;
  }
  const auto minor =
      domain::detail::parse_minor(row["min_net_profit"].as<std::string>());
  return DynamicMoney::from_minor(minor, row["min_net_profit_currency"].as<std::string>());
}

Alert row_to_alert(const pqxx::row& row) {
  Alert alert;
  alert.id = row["id"].as<std::int64_t>();
  alert.user_id = row["user_id"].as<std::int64_t>();
  alert.min_net_profit = read_min_net_profit(row);
  if (!row["max_risk"].is_null()) alert.max_risk = row["max_risk"].as<int>();
  alert.assets = read_text_array(row["assets"]);
  alert.fiats = read_text_array(row["fiats"]);
  alert.payment_methods = read_text_array(row["payment_methods"]);
  alert.quiet_hours = read_quiet_hours(row);
  alert.enabled = row["enabled"].as<bool>();

  const auto created_at_us = row["created_at_us"].as<std::int64_t>();
  alert.created_at = std::chrono::system_clock::time_point{
      std::chrono::duration_cast<std::chrono::system_clock::duration>(
          std::chrono::microseconds{created_at_us})};
  return alert;
}

// quiet_hours читаем через to_char: TIME в pqxx не имеет chrono-конвертера,
// а строки "HH:MM" совпадают с доменным форматом.
constexpr std::string_view kAlertColumns =
    "a.id, a.user_id, a.min_net_profit, a.min_net_profit_currency, a.max_risk, "
    "a.assets, a.fiats, a.payment_methods, "
    "to_char(a.quiet_hours_start, 'HH24:MI') AS quiet_hours_start, "
    "to_char(a.quiet_hours_end, 'HH24:MI') AS quiet_hours_end, "
    "a.enabled, (EXTRACT(EPOCH FROM a.created_at) * 1000000)::bigint AS created_at_us ";

}  // namespace

struct PostgresAlertRepository::Impl {
  Impl(std::string dsn, std::size_t pool_size) : pool(std::move(dsn), pool_size) {}

  PgPool pool;
};

PostgresAlertRepository::PostgresAlertRepository(std::string connection_string,
                                                 std::size_t pool_size)
    : impl_(std::make_unique<Impl>(std::move(connection_string), pool_size)) {}

PostgresAlertRepository::~PostgresAlertRepository() = default;

std::int64_t PostgresAlertRepository::add(const domain::Alert& alert) {
  return impl_->pool.run<std::int64_t>([&alert](pqxx::connection& connection) {
    pqxx::work tx{connection};

    std::optional<std::string> min_profit;
    std::optional<std::string> min_currency;
    if (alert.min_net_profit) {
      min_profit = alert.min_net_profit->to_string(8);
      min_currency = alert.min_net_profit->currency();
    }

    std::optional<std::string> quiet_start;
    std::optional<std::string> quiet_end;
    if (alert.quiet_hours) {
      quiet_start = alert.quiet_hours->first;
      quiet_end = alert.quiet_hours->second;
    }

    const auto rows = tx.exec_params(
        "INSERT INTO alerts (user_id, min_net_profit, min_net_profit_currency, max_risk, "
        "assets, fiats, payment_methods, quiet_hours_start, quiet_hours_end, enabled) "
        "VALUES ($1, $2::numeric, $3, $4, $5, $6, $7, $8::time, $9::time, $10) "
        "RETURNING id",
        pqxx::params{alert.user_id,
                     min_profit,
                     min_currency,
                     alert.max_risk,
                     alert.assets,
                     alert.fiats,
                     alert.payment_methods,
                     quiet_start,
                     quiet_end,
                     alert.enabled});
    tx.commit();
    return rows.at(0).at(0).as<std::int64_t>();
  });
}

std::vector<domain::Alert> PostgresAlertRepository::list_by_user(std::int64_t user_id) {
  return impl_->pool.run<std::vector<domain::Alert>>(
      [user_id](pqxx::connection& connection) {
        pqxx::work tx{connection};
        const auto rows = tx.exec_params(
            std::string{"SELECT "} + std::string{kAlertColumns} +
                "FROM alerts a WHERE a.user_id = $1 ORDER BY a.created_at DESC, a.id DESC",
            pqxx::params{user_id});

        std::vector<domain::Alert> alerts;
        alerts.reserve(rows.size());
        for (const auto& row : rows) alerts.push_back(row_to_alert(row));

        tx.commit();
        return alerts;
      });
}

std::vector<domain::EnabledAlert> PostgresAlertRepository::list_enabled() {
  return impl_->pool.run<std::vector<domain::EnabledAlert>>(
      [](pqxx::connection& connection) {
        pqxx::work tx{connection};
        const auto rows = tx.exec(
            std::string{"SELECT "} + std::string{kAlertColumns} +
            ", u.tg_user_id AS tg_user_id "
            "FROM alerts a JOIN users u ON u.id = a.user_id "
            "WHERE a.enabled = true AND u.status = 'active' AND u.deleted_at IS NULL "
            "ORDER BY a.id");

        std::vector<domain::EnabledAlert> alerts;
        alerts.reserve(rows.size());
        for (const auto& row : rows) {
          alerts.push_back(EnabledAlert{row_to_alert(row), row["tg_user_id"].as<std::int64_t>()});
        }

        tx.commit();
        return alerts;
      });
}

std::size_t PostgresAlertRepository::disable(std::int64_t user_id,
                                             std::optional<std::int64_t> alert_id) {
  return impl_->pool.run<std::size_t>(
      [user_id, alert_id](pqxx::connection& connection) {
        pqxx::work tx{connection};
        if (alert_id) {
          const auto rows = tx.exec_params(
              "UPDATE alerts SET enabled = false "
              "WHERE user_id = $1 AND id = $2 AND enabled = true RETURNING id",
              pqxx::params{user_id, *alert_id});
          tx.commit();
          return rows.size();
        }

        const auto rows = tx.exec_params(
            "UPDATE alerts SET enabled = false "
            "WHERE user_id = $1 AND enabled = true RETURNING id",
            pqxx::params{user_id});
        tx.commit();
        return rows.size();
      });
}

bool PostgresAlertRepository::remove(std::int64_t user_id, std::int64_t alert_id) {
  return impl_->pool.run<bool>([user_id, alert_id](pqxx::connection& connection) {
    pqxx::work tx{connection};
    const auto rows = tx.exec_params(
        "DELETE FROM alerts WHERE user_id = $1 AND id = $2 RETURNING id",
        pqxx::params{user_id, alert_id});
    tx.commit();
    return !rows.empty();
  });
}

}  // namespace p2p::adapters::storage
