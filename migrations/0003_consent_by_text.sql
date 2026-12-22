-- 0003: согласие привязываем к тексту документа, а не к номеру версии.
--
-- Причина: при неизменном version и изменённом тексте старый уникальный ключ
-- (user_id, document, version) проглатывал новое согласие (ON CONFLICT DO NOTHING),
-- а проверка has_consent(version) возвращала true на текст, которого пользователь не видел.
--
-- Новый ключ: (user_id, document, document_sha256). version остаётся метаданными
-- для админки и аналитики, в ключ не входит.
--
-- Строки, созданные до миграции 0002, имеют document_sha256 = NULL: они не попадают
-- в частичный уникальный индекс и не считаются согласием на текущий текст —
-- такие пользователи один раз увидят дисклеймер заново.

ALTER TABLE user_consents
    DROP CONSTRAINT IF EXISTS user_consents_unique;

CREATE UNIQUE INDEX IF NOT EXISTS user_consents_user_document_sha_uniq
    ON user_consents (user_id, document, document_sha256)
    WHERE document_sha256 IS NOT NULL;

COMMENT ON INDEX user_consents_user_document_sha_uniq IS
    'Одно согласие на пользователя и конкретный текст документа (sha256).';

COMMENT ON COLUMN user_consents.version IS
    'Человекочитаемый номер версии для админки и аналитики. В уникальном ключе не участвует.';
