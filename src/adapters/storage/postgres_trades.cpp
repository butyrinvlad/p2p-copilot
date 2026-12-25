#include "p2p/adapters/storage/postgres_trades.hpp"

#include <chrono>
#include <cstddef>
#include <cstdint>
#include <memory>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

#include "p2p/adapters/storage/pqxx_abi_compat.hpp"

#include <pqxx/pqxx>

#include "p2p/adapters/storage/pg_pool.hpp"

namespace p2p::adapters::storage {
namespace {

using domain::DynamicMoney;
using domain::NumericError;
using domain::Percent;
using domain::Rounding;
using domain::Trade;
using domain::Wide;

DynamicMoney read_money(const pqxx::field& field, std::string_view currency) {
  return DynamicMoney::from_minor(domain::detail::parse_minor(field.as<std::string>()),
                                  std::string{currency});
}

// Percent хранится в micro-percent, в БД пишется как numeric(20,8):
// minor = micro * 100 (1% = 1'000'000 micro = 1.00000000).
std::string format_pct_minor(Percent pct) {
  return domain::detail::format_minor(static_cast<Wide>(pct.micro()) * 100, 8);
}

Percent read_pct(const pqxx::field& field) {
  const Wide pct_minor = domain::detail::parse_minor(field.as<std::string>());
  const Wide micro = domain::detail::div_round(pct_minor, 100, Rounding::half_even);
  if (micro < -Wide{Percent::kMaxMicro} || micro > Wide{Percent::kMaxMicro}) {
    throw NumericError("trades.net_profit_pct is out of range");
  }
  return Percent::from_micro(static_cast<std::int64_t>(micro));
}

// created_at отдаём epoch-микросекундами: в libpqxx 7.8.1 нет конвертера
// для std::chrono::system_clock::time_point.
constexpr std::string_view kTradeColumns =
    "id, user_id, platform_code, asset, fiat, buy_price, sell_price, volume, fees, "
    "net_profit, net_profit_pct, payment_method_code, notes, "
    "(EXTRACT(EPOCH FROM created_at) * 1000000)::bigint AS created_at_us ";

Trade to_trade(const pqxx::row& row) {
  Trade trade;
  trade.id = row["id"].as<std::int64_t>();
  trade.user_id = row["user_id"].as<std::int64_t>();
  trade.platform_code = row["platform_code"].as<std::string>();
  trade.asset = row["asset"].as<std::string>();
  trade.fiat = row["fiat"].as<std::string>();
  trade.buy_price = read_money(row["buy_price"], trade.fiat);
  trade.sell_price = read_money(row["sell_price"], trade.fiat);
  trade.volume = read_money(row["volume"], trade.asset);
  trade.fees = read_money(row["fees"], trade.fiat);
  trade.net_profit = read_money(row["net_profit"], trade.fiat);
  trade.net_profit_pct = read_pct(row["net_profit_pct"]);
  if (!row["payment_method_code"].is_null()) {
    trade.payment_method_code = row["payment_method_code"].as<std::string>();
  }
  if (!row["notes"].is_null()) trade.notes = row["notes"].as<std::string>();

  const auto created_at_us = row["created_at_us"].as<std::int64_t>();
  trade.created_at = std::chrono::system_clock::time_point{
      std::chrono::duration_cast<std::chrono::system_clock::duration>(
          std::chrono::microseconds{created_at_us})};
  return trade;
}

std::int64_t to_epoch_micros(std::chrono::system_clock::time_point tp) {
  return std::chrono::duration_cast<std::chrono::microseconds>(tp.time_since_epoch()).count();
}

}  // namespace

struct PostgresTradeRepository::Impl {
  Impl(std::string dsn, std::size_t pool_size) : pool(std::move(dsn), pool_size) {}

  PgPool pool;
};

PostgresTradeRepository::PostgresTradeRepository(std::string connection_string,
                                                 std::size_t pool_size)
    : impl_(std::make_unique<Impl>(std::move(connection_string), pool_size)) {}

PostgresTradeRepository::~PostgresTradeRepository() = default;

std::int64_t PostgresTradeRepository::add(const domain::Trade& trade) {
  return impl_->pool.run<std::int64_t>([&trade](pqxx::connection& connection) {
    pqxx::work tx{connection};

    // created_at выставляет БД (DEFAULT now()); nullable-поля передаём как
    // std::optional<std::string> — pqxx 7.8.1 кладёт nullopt в NULL.
    const auto rows = tx.exec_params(
        "INSERT INTO trades (user_id, platform_code, asset, fiat, buy_price, sell_price, "
        "volume, fees, net_profit, net_profit_pct, payment_method_code, notes) "
        "VALUES ($1, $2, $3, $4, $5::numeric, $6::numeric, $7::numeric, $8::numeric, "
        "        $9::numeric, $10::numeric, $11, $12) "
        "RETURNING id",
        pqxx::params{trade.user_id, trade.platform_code, trade.asset, trade.fiat,
                     trade.buy_price.to_string(8), trade.sell_price.to_string(8),
                     trade.volume.to_string(8), trade.fees.to_string(8),
                     trade.net_profit.to_string(8), format_pct_minor(trade.net_profit_pct),
                     trade.payment_method_code, trade.notes});
    tx.commit();
    return rows.at(0).at(0).as<std::int64_t>();
  });
}

std::vector<domain::Trade> PostgresTradeRepository::list_by_user(std::int64_t user_id,
                                                                 std::size_t limit,
                                                                 std::size_t offset) {
  return impl_->pool.run<std::vector<domain::Trade>>(
      [user_id, limit, offset](pqxx::connection& connection) {
        pqxx::work tx{connection};
        const auto rows = tx.exec_params(
            std::string{"SELECT "} + std::string{kTradeColumns} +
                "FROM trades WHERE user_id = $1 "
                "ORDER BY created_at DESC, id DESC LIMIT $2 OFFSET $3",
            pqxx::params{user_id, static_cast<std::int64_t>(limit),
                         static_cast<std::int64_t>(offset)});

        std::vector<domain::Trade> trades;
        trades.reserve(rows.size());
        for (const auto& row : rows) trades.push_back(to_trade(row));

        tx.commit();
        return trades;
      });
}

std::size_t PostgresTradeRepository::count_by_user(std::int64_t user_id) {
  return impl_->pool.run<std::size_t>([user_id](pqxx::connection& connection) {
    pqxx::work tx{connection};
    const auto rows =
        tx.exec_params("SELECT count(*) FROM trades WHERE user_id = $1", pqxx::params{user_id});
    tx.commit();

    const auto count = rows.at(0).at(0).as<std::int64_t>();
    return count > 0 ? static_cast<std::size_t>(count) : std::size_t{0};
  });
}

std::vector<domain::Trade> PostgresTradeRepository::list_by_user_since(
    std::int64_t user_id, std::chrono::system_clock::time_point since) {
  // Сравниваем epoch-микросекунды как bigint: не зависит от текстового формата
  // timestamptz и от конвертеров pqxx для chrono. Метка в БД хранится с точностью
  // до микросекунды, поэтому CAST в bigint точен.
  const auto since_us = to_epoch_micros(since);
  return impl_->pool.run<std::vector<domain::Trade>>(
      [user_id, since_us](pqxx::connection& connection) {
        pqxx::work tx{connection};
        const auto rows = tx.exec_params(
            std::string{"SELECT "} + std::string{kTradeColumns} +
                "FROM trades WHERE user_id = $1 "
                "AND (EXTRACT(EPOCH FROM created_at) * 1000000)::bigint >= $2::bigint "
                "ORDER BY created_at DESC, id DESC",
            pqxx::params{user_id, since_us});

        std::vector<domain::Trade> trades;
        trades.reserve(rows.size());
        for (const auto& row : rows) trades.push_back(to_trade(row));

        tx.commit();
        return trades;
      });
}

}  // namespace p2p::adapters::storage
