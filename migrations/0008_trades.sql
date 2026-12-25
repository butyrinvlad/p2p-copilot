-- 0008: журнал сделок, этап 4(a).
--
-- Транзакцию здесь не открываем: Migrator выполняет файл внутри pqxx::work.
-- platform_code и payment_method_code — коды-строки без FK: площадка приходит
-- из сканера, способ оплаты — необязательная пометка пользователя (справочник
-- payment_methods в 0004 засеян только под mock-провайдера).
-- status/updated_at в MVP не нужны: сделка — неизменяемый снимок.

CREATE TABLE IF NOT EXISTS trades (
    id                  bigserial     PRIMARY KEY,
    user_id             bigint        NOT NULL REFERENCES users (id),
    platform_code       text          NOT NULL,
    asset               text          NOT NULL,
    fiat                text          NOT NULL,
    buy_price           numeric(20,8) NOT NULL,
    sell_price          numeric(20,8) NOT NULL,
    volume              numeric(20,8) NOT NULL,
    fees                numeric(20,8) NOT NULL DEFAULT 0,
    net_profit          numeric(20,8) NOT NULL,
    net_profit_pct      numeric(20,8) NOT NULL,
    payment_method_code text          NULL,
    notes               text          NULL,
    created_at          timestamptz   NOT NULL DEFAULT now(),
    CONSTRAINT trades_buy_price_chk CHECK (buy_price > 0),
    CONSTRAINT trades_sell_price_chk CHECK (sell_price > 0),
    CONSTRAINT trades_volume_chk CHECK (volume > 0),
    CONSTRAINT trades_fees_chk CHECK (fees >= 0)
);

COMMENT ON TABLE trades IS
    'Журнал сделок (этап 4): снимок цен, объёма, комиссии и посчитанного результата.';
COMMENT ON COLUMN trades.net_profit_pct IS
    'Процент результата в единицах процента (2.5 = 2.5%), записан из Percent micro-percent * 100.';

-- /journal list: свежие сверху, постранично.
CREATE INDEX IF NOT EXISTS ix_trades_user_created
    ON trades (user_id, created_at DESC);

-- /journal stats: разрез по площадкам.
CREATE INDEX IF NOT EXISTS ix_trades_user_platform
    ON trades (user_id, platform_code);
