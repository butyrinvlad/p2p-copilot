-- 0004: площадки, способы оплаты, ставки и спреды.
-- Индексы соответствуют ADR-007: история ставок партиционируется позже, но индекс
-- под выборку последнего снимка закладываем сразу.

CREATE TABLE platforms (
    id                 bigserial PRIMARY KEY,
    code               text        NOT NULL UNIQUE,
    name               text        NOT NULL,
    kind               text        NOT NULL DEFAULT 'mock',
    data_source        text        NOT NULL DEFAULT 'mock',
    is_enabled         boolean     NOT NULL DEFAULT false,
    rate_limit_per_min integer     NOT NULL DEFAULT 60,
    created_at         timestamptz NOT NULL DEFAULT now(),
    CONSTRAINT platforms_kind_chk CHECK (kind IN ('exchange', 'marketplace', 'mock')),
    CONSTRAINT platforms_source_chk CHECK (data_source IN ('mock', 'official_api'))
);

COMMENT ON TABLE platforms IS 'Справочник площадок. Реальные API включаются только через gate ADR-006.';

CREATE TABLE payment_methods (
    id         bigserial PRIMARY KEY,
    code       text    NOT NULL UNIQUE,
    name       text    NOT NULL,
    kind       text    NOT NULL DEFAULT 'bank',
    is_enabled boolean NOT NULL DEFAULT true,
    CONSTRAINT payment_methods_kind_chk CHECK (kind IN ('bank', 'psp', 'cash', 'crypto'))
);

CREATE TABLE p2p_offers (
    id                  bigserial PRIMARY KEY,
    platform_id         bigint        NOT NULL REFERENCES platforms (id),
    external_offer_id   text          NOT NULL,
    side                text          NOT NULL,
    asset               text          NOT NULL,
    fiat_currency       text          NOT NULL,
    price               numeric(20,8) NOT NULL,
    min_amount          numeric(20,8) NOT NULL,
    max_amount          numeric(20,8) NOT NULL,
    available_amount    numeric(20,8) NOT NULL,
    payment_method_id   bigint        NOT NULL REFERENCES payment_methods (id),
    counterparty_rating smallint      NOT NULL DEFAULT 0,
    completed_orders    integer       NOT NULL DEFAULT 0,
    account_age_days    integer       NOT NULL DEFAULT 0,
    is_active           boolean       NOT NULL DEFAULT true,
    snapshot_at         timestamptz   NOT NULL,
    CONSTRAINT p2p_offers_side_chk CHECK (side IN ('buy', 'sell')),
    CONSTRAINT p2p_offers_price_chk CHECK (price > 0),
    CONSTRAINT p2p_offers_limits_chk CHECK (
        min_amount >= 0 AND max_amount >= min_amount AND available_amount >= 0),
    CONSTRAINT p2p_offers_rating_chk CHECK (counterparty_rating BETWEEN 0 AND 100),
    CONSTRAINT p2p_offers_unique UNIQUE (platform_id, external_offer_id, snapshot_at)
);

COMMENT ON TABLE p2p_offers IS 'История ставок: каждый скан — новый snapshot_at. Retention — этап 5.';

CREATE INDEX p2p_offers_lookup_idx
    ON p2p_offers (platform_id, asset, fiat_currency, snapshot_at DESC);
CREATE INDEX p2p_offers_pair_idx
    ON p2p_offers (asset, fiat_currency, side, snapshot_at DESC);

CREATE TABLE spreads (
    id                bigserial PRIMARY KEY,
    strategy          text          NOT NULL,
    buy_platform_id   bigint        NOT NULL REFERENCES platforms (id),
    sell_platform_id  bigint        NOT NULL REFERENCES platforms (id),
    asset             text          NOT NULL,
    fiat_currency     text          NOT NULL,
    payment_method_id bigint        REFERENCES payment_methods (id),
    buy_price         numeric(20,8) NOT NULL,
    sell_price        numeric(20,8) NOT NULL,
    gross_spread_pct  numeric(20,8) NOT NULL,
    net_spread_pct    numeric(20,8) NOT NULL,
    fees              jsonb         NOT NULL DEFAULT '{}'::jsonb,
    is_viable         boolean       NOT NULL DEFAULT true,
    ttl_seconds       integer       NOT NULL DEFAULT 60,
    computed_at       timestamptz   NOT NULL DEFAULT now(),
    CONSTRAINT spreads_strategy_chk CHECK (strategy IN ('intra_platform', 'cross_platform'))
);

CREATE INDEX spreads_lookup_idx ON spreads (asset, fiat_currency, computed_at DESC);

-- Mock-площадка выключена по умолчанию (ADR-006): включается фичефлагом окружения.
INSERT INTO platforms (code, name, kind, data_source, is_enabled)
VALUES ('mock', 'Mock P2P (демо-данные)', 'mock', 'mock', false)
ON CONFLICT (code) DO NOTHING;

INSERT INTO payment_methods (code, name, kind) VALUES
    ('sber', 'Сбербанк', 'bank'),
    ('tinkoff', 'Т-Банк', 'bank'),
    ('sbp', 'СБП', 'psp'),
    ('cash', 'Наличные', 'cash')
ON CONFLICT (code) DO NOTHING;
