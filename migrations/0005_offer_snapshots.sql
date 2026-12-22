-- 0005: идентичность снимка и индексы спредов.
--
-- snapshot_at зависит от разрешения часов: два снимка в одну микросекунду
-- слились бы в один. Снимок получает собственную строку в offer_snapshots,
-- поэтому "последний снимок" детерминирован — max(snapshot_id).
--
-- Вариант с nextval внутри CTE отвергнут: не проверяется локально без PostgreSQL,
-- а INSERT ... RETURNING id — обычный и предсказуемый путь.

CREATE TABLE IF NOT EXISTS offer_snapshots (
    id            bigserial PRIMARY KEY,
    platform_id   bigint      NOT NULL REFERENCES platforms (id),
    asset         text        NOT NULL,
    fiat_currency text        NOT NULL,
    created_at    timestamptz NOT NULL DEFAULT now()
);

ALTER TABLE p2p_offers ADD COLUMN IF NOT EXISTS snapshot_id bigint;

-- Бэкфилл для уже сохранённых ставок: по одной строке снимка на (площадка, время).
INSERT INTO offer_snapshots (platform_id, asset, fiat_currency, created_at)
SELECT platform_id, min(asset), min(fiat_currency), snapshot_at
FROM p2p_offers
GROUP BY platform_id, snapshot_at;

UPDATE p2p_offers o
SET snapshot_id = s.id
FROM offer_snapshots s
WHERE s.platform_id = o.platform_id
  AND s.created_at = o.snapshot_at;

ALTER TABLE p2p_offers ALTER COLUMN snapshot_id SET NOT NULL;

ALTER TABLE p2p_offers
    ADD CONSTRAINT p2p_offers_snapshot_fk FOREIGN KEY (snapshot_id) REFERENCES offer_snapshots (id);

ALTER TABLE p2p_offers DROP CONSTRAINT IF EXISTS p2p_offers_unique;
ALTER TABLE p2p_offers
    ADD CONSTRAINT p2p_offers_snapshot_unique UNIQUE (platform_id, external_offer_id, snapshot_id);

DROP INDEX IF EXISTS p2p_offers_lookup_idx;
CREATE INDEX p2p_offers_lookup_idx
    ON p2p_offers (platform_id, asset, fiat_currency, snapshot_id DESC);

DROP INDEX IF EXISTS p2p_offers_pair_idx;
CREATE INDEX p2p_offers_pair_idx
    ON p2p_offers (asset, fiat_currency, side, snapshot_id DESC);

COMMENT ON TABLE offer_snapshots IS
    'Снимок рынка: одна строка на сохранение. По id выбирается последний снимок.';
COMMENT ON COLUMN p2p_offers.snapshot_at IS 'Время сохранения, справочно (retention).';

-- Индексы для /scan и /spread: свежие связки и лучшие по доходности.
CREATE INDEX IF NOT EXISTS spreads_recent_idx ON spreads (computed_at DESC);
CREATE INDEX IF NOT EXISTS spreads_best_idx ON spreads (asset, fiat_currency, net_spread_pct DESC);

-- Код способа оплаты уходит в callback_data: жёстко ограничиваем длину.
ALTER TABLE payment_methods
    ADD CONSTRAINT payment_methods_code_length_chk CHECK (char_length(code) BETWEEN 1 AND 16);
ALTER TABLE payment_methods
    ADD CONSTRAINT payment_methods_code_charset_chk CHECK (code ~ '^[a-z0-9_]+$');
