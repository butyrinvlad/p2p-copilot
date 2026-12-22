#include "p2p/app/scan_service.hpp"

#include <algorithm>
#include <map>
#include <utility>

namespace p2p::app {
namespace {

bool matches_filter(const domain::P2POffer& offer, const ScanFilters& filters) {
  return filters.payment_method.empty() || offer.payment_method == filters.payment_method;
}

}  // namespace

domain::ProfitParams default_scan_profit_params() {
  domain::ProfitParams params;
  params.exchange_fee_buy = domain::Percent::from_percent("0.1");
  params.exchange_fee_sell = domain::Percent::from_percent("0.1");
  params.payment_fee_buy = domain::Percent::from_percent("0.5");
  params.payment_fee_sell = domain::Percent::from_percent("0.5");
  params.slippage_buy = domain::Percent::from_percent("0.05");
  params.slippage_sell = domain::Percent::from_percent("0.05");
  return params;
}

ScanService::ScanService(domain::IProvider& provider, domain::IOfferRepository& offers,
                         bool provider_enabled, ScanSettings settings)
    : provider_(provider),
      offers_(offers),
      provider_enabled_(provider_enabled),
      settings_(std::move(settings)) {}

ScanResult ScanService::scan(const domain::OfferQuery& query, const ScanFilters& filters) {
  ScanResult result;

  // Выключенный провайдер — не «пустой рынок», а явный статус для сообщения.
  if (!provider_enabled_) {
    result.status = ScanStatus::provider_disabled;
    return result;
  }

  auto snapshot = provider_.fetch(query);
  if (snapshot.offers.empty()) {
    result.status = ScanStatus::no_data;
    return result;
  }

  // История: /spread будет ссылаться на ставки по id. Репозиторий заполняет
  // id и snapshot_id прямо в снимке (контракт IOfferRepository).
  offers_.save_snapshot(snapshot);

  // Кнопки фильтров строятся по всему снимку, а не по отфильтрованной выдаче.
  {
    std::map<std::string, std::size_t> counts;
    for (const auto& offer : snapshot.offers) ++counts[offer.payment_method];

    result.payment_methods.reserve(counts.size());
    for (const auto& entry : counts) result.payment_methods.push_back(entry.first);

    std::sort(result.payment_methods.begin(), result.payment_methods.end(),
              [&counts](const std::string& lhs, const std::string& rhs) {
                // Полный ключ (частота по убыванию, код по возрастанию): разные коды
                // не равны, поэтому результат не зависит от устойчивости сортировки.
                const auto lhs_count = counts.at(lhs);
                const auto rhs_count = counts.at(rhs);
                if (lhs_count != rhs_count) return lhs_count > rhs_count;
                return lhs < rhs;
              });
  }

  std::vector<domain::P2POffer> buys;
  std::vector<domain::P2POffer> sells;

  for (auto& offer : snapshot.offers) {
    if (!matches_filter(offer, filters)) continue;
    if (offer.side == domain::OfferSide::buy) {
      buys.push_back(std::move(offer));
    } else {
      sells.push_back(std::move(offer));
    }
  }

  for (const auto& buy : buys) {
    for (const auto& sell : sells) {
      const auto volume = domain::feasible_volume(buy, sell, settings_.desired_volume);
      if (volume.is_zero()) continue;

      const domain::ProfitInput input{buy.price, sell.price, volume};
      result.candidates.push_back(
          ScanCandidate{buy, sell, volume, domain::calculate_profit(input, settings_.params)});
    }
  }

  std::sort(result.candidates.begin(), result.candidates.end(),
            [](const ScanCandidate& lhs, const ScanCandidate& rhs) {
              return lhs.profit.net_profit > rhs.profit.net_profit;
            });

  if (result.candidates.size() > settings_.limit) {
    result.candidates.resize(settings_.limit);
  }

  result.status = result.candidates.empty() ? ScanStatus::no_data : ScanStatus::ok;
  return result;
}

SpreadResult ScanService::spread(std::int64_t buy_id, std::int64_t sell_id) {
  SpreadResult result;
  result.params = settings_.params;

  if (!provider_enabled_) {
    result.status = SpreadStatus::provider_disabled;
    return result;
  }

  auto buy = offers_.find_by_id(buy_id);
  auto sell = offers_.find_by_id(sell_id);
  if (!buy || !sell) {
    result.status = SpreadStatus::not_found;
    return result;
  }

  // Кнопку можно подделать: слева всегда покупка, справа всегда продажа.
  if (buy->side != domain::OfferSide::buy || sell->side != domain::OfferSide::sell) {
    result.status = SpreadStatus::invalid;
    return result;
  }

  // Актуальность — по id снимка, а не по времени: часы и часовой пояс не участвуют.
  const auto buy_latest = offers_.latest_snapshot_id(buy->platform_code);
  const auto sell_latest = offers_.latest_snapshot_id(sell->platform_code);
  if (buy->snapshot_id != buy_latest || sell->snapshot_id != sell_latest) {
    result.status = SpreadStatus::stale;
    return result;
  }

  const auto volume = domain::feasible_volume(*buy, *sell, settings_.desired_volume);
  if (volume.is_zero()) {
    result.status = SpreadStatus::no_volume;
    return result;
  }

  result.buy = std::move(*buy);
  result.sell = std::move(*sell);
  result.volume = volume;

  const domain::ProfitInput input{result.buy.price, result.sell.price, result.volume};
  result.profit = domain::calculate_profit(input, settings_.params);
  result.status = SpreadStatus::ok;
  return result;
}

}  // namespace p2p::app
