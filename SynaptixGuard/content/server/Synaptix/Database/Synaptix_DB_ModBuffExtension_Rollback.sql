USE [RF_WORLD]
GO

-- ============================================================================
-- Author:       Synaptix
-- Create Date:  2026-12-17
-- Script:       Synaptix_DB_ModBuffExtension_Rollback.sql
-- Description:  Idempotent rollback script removing BuffExtension stored
--               procedures, triggers, and table from RF_WORLD.
-- Target DB:    RF_WORLD
-- Version:      v1.0
-- ============================================================================

SET NOCOUNT ON;
SET XACT_ABORT ON;

BEGIN TRY
    BEGIN TRANSACTION;

    IF OBJECT_ID(N'[dbo].[sp_Synaptix_DB_ModBuffExtension_Upsert]', N'P') IS NOT NULL
        DROP PROCEDURE [dbo].[sp_Synaptix_DB_ModBuffExtension_Upsert];

    IF OBJECT_ID(N'[dbo].[sp_Synaptix_DB_ModBuffExtension_Clear]', N'P') IS NOT NULL
        DROP PROCEDURE [dbo].[sp_Synaptix_DB_ModBuffExtension_Clear];

    IF OBJECT_ID(N'[dbo].[sp_Synaptix_DB_ModBuffExtension_Load]', N'P') IS NOT NULL
        DROP PROCEDURE [dbo].[sp_Synaptix_DB_ModBuffExtension_Load];

    IF OBJECT_ID(N'[dbo].[trg_Synaptix_DB_ModBuffExtension_CharacterSoftDelete]', N'TR') IS NOT NULL
        DROP TRIGGER [dbo].[trg_Synaptix_DB_ModBuffExtension_CharacterSoftDelete];

    IF OBJECT_ID(N'[dbo].[trg_Synaptix_DB_ModBuffExtension_CharacterDelete]', N'TR') IS NOT NULL
        DROP TRIGGER [dbo].[trg_Synaptix_DB_ModBuffExtension_CharacterDelete];

    IF OBJECT_ID(N'[dbo].[tbl_Synaptix_DB_ModBuffExtension]', N'U') IS NOT NULL
    BEGIN
        DROP TABLE [dbo].[tbl_Synaptix_DB_ModBuffExtension];
        PRINT '[Synaptix] Dropped tbl_Synaptix_DB_ModBuffExtension and associated objects.';
    END
    ELSE
    BEGIN
        PRINT '[Synaptix] tbl_Synaptix_DB_ModBuffExtension does not exist; nothing to drop.';
    END;

    COMMIT TRANSACTION;
END TRY
BEGIN CATCH
    IF @@TRANCOUNT > 0
        ROLLBACK TRANSACTION;

    DECLARE @ErrorMessage NVARCHAR(4000) = ERROR_MESSAGE();
    DECLARE @ErrorSeverity INT = ERROR_SEVERITY();
    DECLARE @ErrorState INT = ERROR_STATE();

    RAISERROR (@ErrorMessage, @ErrorSeverity, @ErrorState);
END CATCH;
GO
