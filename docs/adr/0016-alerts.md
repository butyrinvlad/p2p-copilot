# ADR-016: Алерты — модель, дедупликация, тихие часы и воркер

**Статус:** Accepted
**Дата:** 2026-12-25

## Контекст
Пользователю нужны уведомления о связках, которые проходят его пороги по прибыли и риску.
Сканер не хранит связки (ADR-013): `spreads` удалены, `/spread` пересчитывает пару из
`p2p_offers`. Значит, алерт — это правило пользователя плюс периодический проход воркера
по свежему снимку рынка. Нужно зафиксировать модель правил, правила срабатывания,
дедупликацию повторных отправок, тихие часы и запуск воркера до кода этапа 5.

## Решение

### 1. Модель `alerts` (миграция `0009`)
- `id BIGSERIAL`, `user_id BIGINT NOT NULL REFERENCES users(id)`.
- `min_net_profit NUMERIC(20,8) NULL` + `min_net_profit_currency TEXT NULL` — пара:
  CHECK «оба NULL или оба NOT NULL». Порог `>= 0` (0 = любая прибыль). Сравнение только
  со связками, у которых валюта прибыли совпадает с валютой порога. Сканер в MVP считает
  прибыль только в RUB (`P2POffer::price` — `Rub`), поэтому FSM фиксирует RUB, но колонка
  валюты явная.
- `max_risk INTEGER NULL` — CHECK `0..100`.
- `assets TEXT[] NOT NULL DEFAULT '{}'`, `fiats TEXT[]`, `payment_methods TEXT[]` — пустой
  массив = нет фильтра. Массивы читаются через `pqxx::array_parser`
  (`pqxx 7.8.1`: `converts_from_string = false` для массивов), пишутся `std::vector<std::string>`
  в `pqxx::params`.
- `quiet_hours_start TIME NULL`, `quiet_hours_end TIME NULL` — UTC, пара (оба NULL или оба
  NOT NULL), `start <> end`. В домене — строки `"HH:MM"`; в SQL читаются через
  `to_char(..., 'HH24:MI')`, пишутся с кастом `::time`.
- `enabled BOOLEAN NOT NULL DEFAULT true`, `created_at TIMESTAMPTZ NOT NULL DEFAULT now()`.
- Индексы: `ix_alerts_user (user_id)` и частичный `ix_alerts_enabled (enabled) WHERE enabled`.

### 2. Правила срабатывания
Воркер получает `ScanResult` (`candidates`: `buy`/`sell` — `P2POffer`, `volume`, `profit`) и
для каждого включённого правила активного пользователя проверяет связку:
- `net_profit >= min_net_profit` при совпадении валюты (если порог задан);
- `risk_score = max(buy, sell)` по `RiskService::evaluate_for_offer` для обеих ног;
  если задан `max_risk` и хотя бы одна нога не дала `RiskStatus::ok`/score — правило не проходит;
- `assets`/`fiats` — если список не пуст, содержит значение связки (в MVP это всегда
  `USDT`/`RUB`); `payment_methods` — если список не пуст, **обе** ноги (buy и sell) входят в него
  (как фильтр `/scan`, применяемый к каждой ставке до подбора пары).

### 3. Дедупликация
In-memory множество с TTL 1 час; ключ — стабильные идентификаторы связки:
`(alert_id, buy.platform_code, buy.external_id, sell.platform_code, sell.external_id)`.
`offer_id`/`snapshot_id` не подходят: каждый проход `ScanService::scan()` сохраняет новый
снимок и выдаёт ставкам новые id. Очистка ленивая при вставке. Дубли после рестарта процесса
допустимы для MVP.

### 4. Тихие часы
UTC, интервал `quiet_hours_start`–`quiet_hours_end` с поддержкой перехода через полночь.
Если `now` попадает в интервал, уведомление не отправляется и не ставится в очередь: после
окончания тихих часов следующий проход отправит его, только если связка ещё актуальна.
`start == end` запрещён CHECK и валидацией.

### 5. Воркер
- `AlertWorker` живёт в `app` (логика проверки правил) и не зависит от адаптеров:
  отправка инжектируется как `std::function<void(const OutgoingMessage&)>`.
- Boost.Asio в проекте нет (фактическое состояние: `ThreadPool` на `std::thread` +
  `mutex`/`condition_variable`), поэтому воркер — отдельный `std::thread` +
  `condition_variable` + stop-флаг; `start()`/`stop()` (идемпотентный, `stop` будит cv и
  выполняет `join`), для тестов — детерминированный `run_once()`.
- Интервал — `P2P_ALERTS_INTERVAL_SECONDS` (default 300, 0 — воркер выключен).
- Ошибки прохода (`provider_disabled`, `no_data`, исключения БД) логируются и не роняют
  процесс; `TelegramBot::send` сам ловит исключения.
- В `main.cpp`: `worker.start()` после создания бота, `worker.stop()` до `bot.stop()`.
- Побочный эффект MVP: каждый проход `ScanService::scan()` сохраняет новый снимок
  `p2p_offers`, поэтому старые кнопки `/spread` становятся `stale`, а таблица снимков растёт
  (порядка сотен строк в сутки при интервале 5 минут). Это осознанная плата за простоту;
  `scan_preview()` без сохранения — пост-MVP.

### 6. CRUD и доступ
- `AlertService`: `add` (write, consent-гейт ADR-011), `list` (read по `user_id`),
  `off` (write, consent; без id — все правила, `ok affected=0` при отсутствии правил),
  `remove` (write, consent; чужое/не найдено — `not_found`).
- Валидация: `min_net_profit` — валюта `[A-Z0-9]{2,16}`, minor `>= 0`; `max_risk` 0..100;
  `assets`/`fiats` — `[A-Z0-9]{2,16}` после upper; `payment_methods` — `[a-z0-9_]{1,16}`;
  `quiet_hours` — строго `"HH:MM"` и `start != end`.

## Следствия
- Отдельной таблицы отправленных алертов нет: дедуп теряется при рестарте (осознанно для MVP).
- Правила не привязаны к каталогу площадок; фильтры — свободные коды, нормализуемые в `app`.
- FSM `/alerts set`, команды `list|off|remove` и проводка воркера в `main.cpp` — этап 5(b);
  настоящий ADR фиксирует модель и правила до кода воркера.

## Когда пересматриваем
При появлении платных тарифов и лимитов (этап 6), при нескольких валютах прибыли у сканера
или при необходимости гарантированной доставки/антидублей после рестарта (таблица
`alert_deliveries`).
