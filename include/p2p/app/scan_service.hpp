#pragma once

#include <cstddef>
#include <cstdint>
#include <string>
#include <vector>

#include "p2p/domain/ports/offer_repository.hpp"
#include "p2p/domain/ports/provider.hpp"
#include "p2p/domain/profit.hpp"
#include "p2p/domain/volume.hpp"

namespace p2p::app {

// Дефолтные издержки MVP для /scan и /spread. Значения — продуктовое решение,
// вынесены в одну функцию, а не размазаны по коду; на этапе 3 станут настройками.
[[nodiscard]] domain::ProfitParams default_scan_profit_params();

struct ScanSettings {
  domain::Usdt desired_volume{domain::Usdt::from_units(1000)};
  domain::ProfitParams params{default_scan_profit_params()};
  std::size_t limit{3};
};

struct ScanFilters {
  std::string payment_method;  // пусто — все способы
};

struct ScanCandidate {
  domain::P2POffer buy;   // ставка, по которой покупаем актив
  domain::P2POffer sell;  // ставка, по которой продаём
  domain::Usdt volume;    // сколько влезает в лимиты обеих ставок
  domain::ProfitResult profit;
};

enum class ScanStatus { ok, provider_disabled, no_data };

struct ScanResult {
  ScanStatus status{ScanStatus::no_data};
  std::vector<ScanCandidate> candidates;
  // Способы оплаты из всего снимка (до фильтра): по убыванию частоты, затем по коду.
  // Нужны для кнопок фильтров под /scan (ADR-013).
  std::vector<std::string> payment_methods;
};

// Итог drill-down по кнопке из /scan.
enum class SpreadStatus {
  ok,
  provider_disabled,  // источник данных выключен администратором
  invalid,            // id не образуют пару «покупка → продажа» (подделанная кнопка)
  not_found,          // ставки уже нет в БД
  stale,              // ставка не из последнего снимка
  no_volume,          // лимиты ставок не пересекаются
};

struct SpreadResult {
  SpreadStatus status{SpreadStatus::not_found};
  domain::P2POffer buy;
  domain::P2POffer sell;
  domain::Usdt volume;
  domain::ProfitResult profit;
  domain::ProfitParams params{default_scan_profit_params()};
};

// Считает связки «купить здесь — продать там» на лету.
// Снимок сохраняется в историю (нужен для /spread: ставки адресуются по id),
// сами связки не персистятся — в MVP они производные от снимка.
//
// Сервис владеет ссылками на провайдера и репозиторий: копировать его нельзя,
// иначе копия жила бы дольше объектов, на которые ссылается.
class ScanService {
 public:
  ScanService(domain::IProvider& provider, domain::IOfferRepository& offers, bool provider_enabled,
              ScanSettings settings);

  ScanService(const ScanService&) = delete;
  ScanService& operator=(const ScanService&) = delete;

  [[nodiscard]] ScanResult scan(const domain::OfferQuery& query, const ScanFilters& filters);

  // Пересчёт связки по двум сохранённым ставкам. Если снимок уже не последний —
  // статус stale: честнее отказать, чем показать цену, которой на рынке нет.
  [[nodiscard]] SpreadResult spread(std::int64_t buy_id, std::int64_t sell_id);

 private:
  domain::IProvider& provider_;
  domain::IOfferRepository& offers_;
  bool provider_enabled_;
  ScanSettings settings_;
};

}  // namespace p2p::app
