# Архитектурные решения (ADR)

Один файл — одно решение. Нумерация совпадает с таблицей решений в ТЗ этапа 0.

| # | Решение | Файл |
|---|---|---|
| 001 | Модульный монолит и направление зависимостей | [0001-modular-monolith.md](0001-modular-monolith.md) |
| 002 | cpp-httplib для /healthz и /readyz, внутренний бинд | [0002-cpp-httplib-health.md](0002-cpp-httplib-health.md) |
| 003 | Единый Boost.Asio-рантайм | [0003-single-asio-runtime.md](0003-single-asio-runtime.md) |
| 004 | Подписки: личная и командная в одной таблице | [0004-subscriptions-user-and-team.md](0004-subscriptions-user-and-team.md) |
| 005 | Биллинг MVP — ручная выдача админом | [0005-manual-billing.md](0005-manual-billing.md) |
| 006 | Провайдеры: mock-first, допуск через gate | [0006-mock-first-providers.md](0006-mock-first-providers.md) |
| 007 | Партиционирование p2p_offers отложено | [0007-offers-partitioning-later.md](0007-offers-partitioning-later.md) |
| 008 | i18n через tr() и users.locale | [0008-i18n-tr-and-locale.md](0008-i18n-tr-and-locale.md) |
| 009 | Деньги — fixed-point | [0009-fixed-point-money.md](0009-fixed-point-money.md) |
| 010 | Миграции — SQL-файлы и мигратор с checksum | [0010-sql-migrations.md](0010-sql-migrations.md) |
| 011 | Состояние согласия, дедупликация апдейтов, семантика ошибок БД | [0011-consent-state-and-idempotency.md](0011-consent-state-and-idempotency.md) |
| 012 | Деньги, проценты и политика прибыли | [0012-money-and-profit-policy.md](0012-money-and-profit-policy.md) |
| 013 | Формат `callback_data` и drill-down `/spread` | [0013-callback-data-and-spread.md](0013-callback-data-and-spread.md) |
| 014 | Риск-модель и риск-скор контрагента | [0014-risk-model.md](0014-risk-model.md) |
| 016 | Алерты: модель, дедупликация, тихие часы, воркер | [0016-alerts.md](0016-alerts.md) |

## Как менять решение
Новое решение не редактирует старое: старый ADR получает статус `Superseded by ADR-XXXX`,
новый файл описывает контекст изменения.
