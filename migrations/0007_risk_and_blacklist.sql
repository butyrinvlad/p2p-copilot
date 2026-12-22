-- 0007: риск-модуль, этап 3(b)-infra (ADR-014 §3, §5).
--
-- Транзакцию здесь не открываем: Migrator выполняет файл внутри pqxx::work.
-- p2p_offers не меняется: completed_orders, account_age_days уже в 0004,
-- payment_method_kind в БД не хранится и восстанавливается join'ом с payment_methods.
-- Коды sber/tinkoff/sbp/cash уже засеяны в 0004 с нужными kind (bank/bank/psp/cash),
-- поэтому досев в 0007 не нужен.
-- disputes_count и counterparty_id в MVP не добавляются (ADR-014 §3).

CREATE TABLE IF NOT EXISTS blacklist_entries (
    id            bigserial   PRIMARY KEY,
    type          text        NOT NULL,
    value_hash    text        NOT NULL,
    reason        text        NULL,
    status        text        NOT NULL DEFAULT 'pending',
    added_by      bigint      NOT NULL REFERENCES users (id),
    moderated_by  bigint      NULL REFERENCES users (id),
    created_at    timestamptz NOT NULL DEFAULT now(),
    moderated_at  timestamptz NULL,
    CONSTRAINT blacklist_entries_type_chk CHECK (type IN ('payment_method', 'counterparty')),
    CONSTRAINT blacklist_entries_status_chk CHECK (status IN ('pending', 'approved', 'rejected')),
    CONSTRAINT blacklist_entries_unique UNIQUE (type, value_hash, added_by)
);

COMMENT ON TABLE blacklist_entries IS
    'Чёрный список (ADR-014 §5): в MVP пишется только payment_method; approved-запись глобальна.';
COMMENT ON COLUMN blacklist_entries.value_hash IS
    'sha256 от нормализованного значения (кода способа оплаты); сам код не храним.';
COMMENT ON COLUMN blacklist_entries.reason IS
    'Причина от автора записи (необязательна, пользовательский текст).';

-- Очередь модерации: /admin blacklist pending.
CREATE INDEX IF NOT EXISTS blacklist_entries_pending_idx
    ON blacklist_entries (created_at)
    WHERE status = 'pending';

-- RiskService::evaluate -> is_approved(value_hash).
CREATE INDEX IF NOT EXISTS blacklist_entries_approved_idx
    ON blacklist_entries (value_hash)
    WHERE status = 'approved';

-- /blacklist list: записи пользователя, свежие сверху.
CREATE INDEX IF NOT EXISTS blacklist_entries_added_by_idx
    ON blacklist_entries (added_by, created_at DESC);
