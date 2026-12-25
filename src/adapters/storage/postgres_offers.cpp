#include "p2p/adapters/storage/postgres_offers.hpp"

#include <cstddef>
#include <cstdint>
#include <memory>
#include <stdexcept>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

#include "p2p/adapters/storage/pqxx_abi_compat.hpp"

#include <pqxx/pqxx>

#include "p2p/adapters/storage/pg_pool.hpp"

namespace p2p::adapters::storage {
namespace {

// table — только внутренние константы ("platforms"/"payment_methods"), не пользовательский ввод.
std::int64_t lookup_id(pqxx::work& tx, std::string_view table, std::string_view code) {
  const std::string query = "SELECT id FROM " + std::string{table} + " WHERE code = $1";
  const auto rows = tx.exec_params(query, pqxx::params{std::string{code}});

  if (rows.empty()) {
    throw std::runtime_error("unknown " + std::string{table} + " code: " + std::string{code});
  }
  return rows.at(0).at(0).as<std::int64_t>();
}

domain::P2POffer to_offer(const pqxx::row& row) {
  domain::P2POffer offer;
  offer.id = row["id"].as<std::int64_t>();
  offer.snapshot_id = row["snapshot_id"].as<std::int64_t>();
  offer.external_id = row["external_offer_id"].as<std::string>();
  offer.platform_code = row["platform_code"].as<std::string>();
  offer.side =
      domain::offer_side_from_string(row["side"].as<std::string>()).value_or(domain::OfferSide::buy);
  offer.price = domain::Rub::parse(row["price"].as<std::string>());
  offer.limits.min_amount = domain::Rub::parse(row["min_amount"].as<std::string>());
  offer.limits.max_amount = domain::Rub::parse(row["max_amount"].as<std::string>());
  offer.limits.available = domain::Usdt::parse(row["available_amount"].as<std::string>());
  offer.payment_method = row["payment_code"].as<std::string>();
  offer.counterparty_rating = row["counterparty_rating"].as<int>();
  offer.completed_orders = row["completed_orders"].as<int>();
  offer.account_age_days = row["account_age_days"].as<int>();
  // Вид способа оплаты берётся join'ом из payment_methods: в p2p_offers его нет.
  // pm.kind NOT NULL, join внутренний; незнакомая строка kind даст консервативный unknown.
  offer.payment_method_kind =
      domain::payment_method_kind_from_string(row["payment_method_kind"].as<std::string>());
  return offer;
}

constexpr std::string_view kOfferColumns =
    "o.id, o.snapshot_id, o.external_offer_id, p.code AS platform_code, o.side, o.price, "
    "o.min_amount, o.max_amount, o.available_amount, pm.code AS payment_code, "
    "pm.kind AS payment_method_kind, "
    "o.counterparty_rating, o.completed_orders, o.account_age_days ";

}  // namespace

struct PostgresOfferRepository::Impl {
  Impl(std::string dsn, std::size_t pool_size) : pool(std::move(dsn), pool_size) {}

  PgPool pool;
};

PostgresOfferRepository::PostgresOfferRepository(std::string connection_string, std::size_t pool_size)
    : impl_(std::make_unique<Impl>(std::move(connection_string), pool_size)) {}

PostgresOfferRepository::~PostgresOfferRepository() = default;

void PostgresOfferRepository::save_snapshot(domain::ProviderSnapshot& snapshot) {
  if (snapshot.offers.empty()) return;

  std::int64_t snapshot_id = 0;
  std::vector<std::pair<std::size_t, std::int64_t>> inserted;

  impl_->pool.run<bool>([&](pqxx::connection& connection) {
    pqxx::work tx{connection};

    const auto platform_id = lookup_id(tx, "platforms", snapshot.provider_code);

    // Снимок — отдельная строка: «последний» определяется по её id, а не по времени.
    snapshot_id = tx.exec_params(
                      "INSERT INTO offer_snapshots (platform_id, asset, fiat_currency) "
                      "VALUES ($1, $2, $3) RETURNING id",
                      pqxx::params{platform_id, snapshot.asset, snapshot.fiat})
                      .at(0)
                      .at(0)
                      .as<std::int64_t>();

    for (std::size_t index = 0; index < snapshot.offers.size(); ++index) {
      const auto& offer = snapshot.offers[index];
      if (offer.platform_code != snapshot.provider_code) {
        throw std::invalid_argument("offer platform_code does not match snapshot provider_code");
      }

      const auto payment_id = lookup_id(tx, "payment_methods", offer.payment_method);

      const auto rows = tx.exec_params(
          "INSERT INTO p2p_offers (platform_id, external_offer_id, side, asset, fiat_currency, "
          "price, min_amount, max_amount, available_amount, payment_method_id, "
          "counterparty_rating, completed_orders, account_age_days, snapshot_id, snapshot_at) "
          "VALUES ($1, $2, $3, $4, $5, $6::numeric, $7::numeric, $8::numeric, $9::numeric, $10, "
          "        $11, $12, $13, $14, now()) "
          "ON CONFLICT (platform_id, external_offer_id, snapshot_id) DO NOTHING "
          "RETURNING id",
          pqxx::params{platform_id, offer.external_id, std::string{domain::to_string(offer.side)},
                       snapshot.asset, snapshot.fiat, offer.price.to_string(8),
                       offer.limits.min_amount.to_string(8), offer.limits.max_amount.to_string(8),
                       offer.limits.available.to_string(8), payment_id, offer.counterparty_rating,
                       offer.completed_orders, offer.account_age_days, snapshot_id});

      if (!rows.empty()) {
        inserted.emplace_back(index, rows.at(0).at(0).as<std::int64_t>());
      }
    }

    tx.commit();
    return true;
  });

  // Идентификаторы заполняем только после коммита: при откате транзакции
  // в памяти не должно остаться id, которых нет в БД.
  for (const auto& [index, id] : inserted) {
    snapshot.offers[index].id = id;
    snapshot.offers[index].snapshot_id = snapshot_id;
  }
}

std::vector<domain::P2POffer> PostgresOfferRepository::latest(std::string_view platform_code) {
  return impl_->pool.run<std::vector<domain::P2POffer>>(
      [platform_code](pqxx::connection& connection) {
        pqxx::work tx{connection};
        const auto rows = tx.exec_params(
            std::string{"WITH last AS ("} +
                "SELECT max(s.id) AS id FROM offer_snapshots s "
                "JOIN platforms p ON p.id = s.platform_id WHERE p.code = $1) "
                "SELECT " + std::string{kOfferColumns} +
                "FROM p2p_offers o "
                "JOIN platforms p ON p.id = o.platform_id "
                "JOIN payment_methods pm ON pm.id = o.payment_method_id "
                "CROSS JOIN last "
                "WHERE p.code = $1 AND o.snapshot_id = last.id AND o.is_active "
                "ORDER BY o.side, o.price",
            pqxx::params{std::string{platform_code}});

        std::vector<domain::P2POffer> offers;
        offers.reserve(rows.size());
        for (const auto& row : rows) offers.push_back(to_offer(row));

        tx.commit();
        return offers;
      });
}

std::optional<domain::P2POffer> PostgresOfferRepository::find_by_id(std::int64_t id) {
  return impl_->pool.run<std::optional<domain::P2POffer>>([id](pqxx::connection& connection) {
    pqxx::work tx{connection};
    const auto rows = tx.exec_params(std::string{"SELECT "} + std::string{kOfferColumns} +
                                  "FROM p2p_offers o "
                                  "JOIN platforms p ON p.id = o.platform_id "
                                  "JOIN payment_methods pm ON pm.id = o.payment_method_id "
                                  "WHERE o.id = $1",
                              pqxx::params{id});
    tx.commit();

    if (rows.empty()) return std::optional<domain::P2POffer>{};
    return std::optional<domain::P2POffer>{to_offer(rows.front())};
  });
}

std::int64_t PostgresOfferRepository::latest_snapshot_id(std::string_view platform_code) {
  return impl_->pool.run<std::int64_t>([platform_code](pqxx::connection& connection) {
    pqxx::work tx{connection};
    const auto rows = tx.exec_params(
        "SELECT max(s.id) FROM offer_snapshots s "
        "JOIN platforms p ON p.id = s.platform_id "
        "WHERE p.code = $1",
        pqxx::params{std::string{platform_code}});
    tx.commit();

    if (rows.empty() || rows.at(0).at(0).is_null()) return std::int64_t{0};
    return rows.at(0).at(0).as<std::int64_t>();
  });
}

}  // namespace p2p::adapters::storage
