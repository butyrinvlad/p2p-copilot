-- 0001_init: базовые таблицы ядра (пользователи и согласия).
-- Таблица schema_migrations создаётся мигратором до применения этой миграции.

CREATE TABLE users (
    id              bigserial PRIMARY KEY,
    tg_user_id      bigint      NOT NULL UNIQUE,
    tg_username     text,
    locale          text        NOT NULL DEFAULT 'ru',
    timezone        text        NOT NULL DEFAULT 'Europe/Moscow',
    role            text        NOT NULL DEFAULT 'user',
    status          text        NOT NULL DEFAULT 'pending_consent',
    consent_version text,
    consent_at      timestamptz,
    created_at      timestamptz NOT NULL DEFAULT now(),
    updated_at      timestamptz NOT NULL DEFAULT now(),
    last_seen_at    timestamptz,
    deleted_at      timestamptz,
    CONSTRAINT users_role_chk CHECK (role IN ('user', 'moderator', 'admin')),
    CONSTRAINT users_status_chk CHECK (status IN ('pending_consent', 'active', 'blocked', 'gone')),
    CONSTRAINT users_locale_chk CHECK (locale ~ '^[a-z]{2}(-[A-Z]{2})?$')
);

COMMENT ON TABLE users IS 'Пользователи бота. PII минимизирован: только Telegram ID и опциональный username.';
COMMENT ON COLUMN users.tg_username IS 'PII: удаляется по запросу пользователя (обнуление при data.delete).';
COMMENT ON COLUMN users.consent_version IS 'Денормализованная текущая версия принятого дисклеймера; история — в user_consents.';

CREATE INDEX users_status_idx ON users (status);
CREATE INDEX users_last_seen_idx ON users (last_seen_at DESC NULLS LAST);

CREATE TABLE user_consents (
    id          bigserial PRIMARY KEY,
    user_id     bigint      NOT NULL REFERENCES users (id) ON DELETE CASCADE,
    document    text        NOT NULL,
    version     text        NOT NULL,
    accepted_at timestamptz NOT NULL DEFAULT now(),
    source      text        NOT NULL DEFAULT 'bot',
    CONSTRAINT user_consents_document_chk CHECK (document IN ('terms', 'privacy', 'risk_disclaimer')),
    CONSTRAINT user_consents_unique UNIQUE (user_id, document, version)
);

COMMENT ON TABLE user_consents IS 'История принятия документов: фиксируем, с какой редакцией согласился пользователь.';

CREATE INDEX user_consents_user_idx ON user_consents (user_id, accepted_at DESC);

-- updated_at обновляется на уровне БД, чтобы не зависеть от аккуратности кода.
CREATE OR REPLACE FUNCTION set_updated_at() RETURNS trigger AS $$
BEGIN
    NEW.updated_at = now();
    RETURN NEW;
END;
$$ LANGUAGE plpgsql;

CREATE TRIGGER users_set_updated_at
    BEFORE UPDATE ON users
    FOR EACH ROW
    EXECUTE FUNCTION set_updated_at();
