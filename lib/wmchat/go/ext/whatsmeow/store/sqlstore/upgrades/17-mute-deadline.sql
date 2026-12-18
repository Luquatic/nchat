-- v17 (compatible with v17+): Preserve exact mute deadlines and mutation order
ALTER TABLE whatsmeow_chat_settings ADD COLUMN mute_updated_at BIGINT NOT NULL DEFAULT 0;
UPDATE whatsmeow_chat_settings SET muted_until = muted_until * 1000 WHERE muted_until > 0;
