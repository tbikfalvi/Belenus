-- -----------------------------------------------------------------------------------
-- Belenus Szoftver Rendszer (c) Bikfalvi Tamas
-- -----------------------------------------------------------------------------------
-- Filename    : db_update_2_3_5_0.sql
-- -----------------------------------------------------------------------------------

USE `belenus`;

-- -----------------------------------------------------------------------------------

UPDATE `settings` SET `value` = '2026-12-01 12:00:00' WHERE `identifier` = 'GLOBAL_DATA_UPDATED';
UPDATE `settings` SET `value` = '2026-12-01 12:00:00' WHERE `identifier` = 'LICENCE_LAST_VALIDATED';

DELETE FROM `settings` WHERE identifier='WEBSYNC_VERSION';

INSERT IGNORE INTO `settings` ( `settingId`, `identifier`, `value` ) VALUES ( NULL , 'SYNC_SyncAppFullName', 'c:/kiwisun/webapp/webapp.exe' );
INSERT IGNORE INTO `settings` ( `settingId`, `identifier`, `value` ) VALUES ( NULL , 'WEBAPP_VERSION', '2_3_5_0' );

-- -----------------------------------------------------------------------------------

UPDATE settings SET value='2_3_5_0' WHERE identifier='APPLICATION_VERSION';
UPDATE settings SET value='2_4_0_0' WHERE identifier='WEBAPP_VERSION';
UPDATE settings SET value='2_3_5_0' WHERE identifier='VIEWER_VERSION';
UPDATE settings SET value='2_3_5_0' WHERE identifier='BACKUP_VERSION';
UPDATE settings SET value='2_3_5_0' WHERE identifier='DATABASE_VERSION';
