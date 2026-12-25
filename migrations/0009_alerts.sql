-- 0009: алерты, этап 5(a) (ADR-016).
--
-- Транзакцию здесь не открываем: Migrator выполняет файл внутри pqxx::work.
-- min_net_profit и валюта порога — пара (оба NULL или оба NOT NULL).
-- assets/fiats/payment_methods — TEXT[]; пустой массив = нет фильтра.
-- quiet_hours_start/end — TIME в UTC, пара (оба NULL или оба NOT NULL), start <> end.
-- enabled — включённость правила; created_at — момент создания.

CREATE TABLE IF NOT EXISTS alerts (
    id                      bigserial     PRIMARY KEY,
    user_id                 bigint        NOT NULL REFERENCES users (id),
    min_net_profit          numeric(20,8) NULL,
    min_net_profit_currency text          NULL,
    max_risk                integer       NULL,
    assets                  text[]        NOT NULL DEFAULT '{}',
    fiats                   text[]        NOT NULL DEFAULT '{}',
    payment_methods         text[]        NOT NULL DEFAULT '{}',
    quiet_hours_start       time          NULL,
    quiet_hours_end         time          NULL,
    enabled                 boolean       NOT NULL DEFAULT true,
    created_at              timestamptz   NOT NULL DEFAULT now(),
    CONSTRAINT chk_alert_min_profit_currency
        CHECK ((min_net_profit IS NULL) = (min_net_profit_currency IS NULL)),
    CONSTRAINT chk_alert_max_risk CHECK (max_risk IS NULL OR max_risk BETWEEN 0 AND 100),
    CONSTRAINT chk_alert_quiet_hours
        CHECK ((quiet_hours_start IS NULL) = (quiet_hours_end IS NULL)),
    CONSTRAINT chk_alert_quiet_hours_not_equal
        CHECK (quiet_hours_start IS NULL OR quiet_hours_start <> quiet_hours_end)
);

COMMENT ON TABLE alerts IS
    'Правила алертов (ADR-016): пороги прибыли/риска, фильтры, тихие часы UTC.';

-- /alerts list: правила пользователя.
CREATE INDEX IF NOT EXISTS ix_alerts_user
    ON alerts (user_id);

-- Фоновый воркер: включённые правила.
CREATE INDEX IF NOT EXISTS ix_alerts_enabled
    ON alerts (enabled) WHERE enabled = true;
