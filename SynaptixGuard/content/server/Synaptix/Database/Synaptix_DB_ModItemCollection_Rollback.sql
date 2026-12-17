USE [RF_WORLD]
GO

-- ============================================================================
-- Author:       Synaptix
-- Create Date:  2026-12-17
-- Script:       Synaptix_DB_ModItemCollection_Rollback.sql
-- Description:  Clean rollback for Item Collection DB objects in RF_WORLD.
--               Drops stored procedures, triggers, and tables created by
--               Synaptix_DB_ModItemCollection.sql.
-- Target DB:    RF_WORLD
-- Version:      v1.0
-- ============================================================================

SET NOCOUNT ON;
SET XACT_ABORT ON;

BEGIN TRY
    BEGIN TRANSACTION;

    IF OBJECT_ID(N'[dbo].[sp_Synaptix_DB_ModItemCollection_Reset]', N'P') IS NOT NULL
        DROP PROCEDURE [dbo].[sp_Synaptix_DB_ModItemCollection_Reset];

    IF OBJECT_ID(N'[dbo].[sp_Synaptix_DB_ModItemCollection_RegisterSlot]', N'P') IS NOT NULL
        DROP PROCEDURE [dbo].[sp_Synaptix_DB_ModItemCollection_RegisterSlot];

    IF OBJECT_ID(N'[dbo].[sp_Synaptix_DB_ModItemCollection_LoadCompleted]', N'P') IS NOT NULL
        DROP PROCEDURE [dbo].[sp_Synaptix_DB_ModItemCollection_LoadCompleted];

    IF OBJECT_ID(N'[dbo].[sp_Synaptix_DB_ModItemCollection_LoadSlots]', N'P') IS NOT NULL
        DROP PROCEDURE [dbo].[sp_Synaptix_DB_ModItemCollection_LoadSlots];

    IF OBJECT_ID(N'[dbo].[trg_Synaptix_DB_ModItemCollection_CharacterSoftDelete]', N'TR') IS NOT NULL
        DROP TRIGGER [dbo].[trg_Synaptix_DB_ModItemCollection_CharacterSoftDelete];

    IF OBJECT_ID(N'[dbo].[trg_Synaptix_DB_ModItemCollection_CharacterDelete]', N'TR') IS NOT NULL
        DROP TRIGGER [dbo].[trg_Synaptix_DB_ModItemCollection_CharacterDelete];

    IF OBJECT_ID(N'[dbo].[tbl_Synaptix_DB_ModItemCollection_Audit]', N'U') IS NOT NULL
        DROP TABLE [dbo].[tbl_Synaptix_DB_ModItemCollection_Audit];

    IF OBJECT_ID(N'[dbo].[tbl_Synaptix_DB_ModItemCollection_Completed]', N'U') IS NOT NULL
        DROP TABLE [dbo].[tbl_Synaptix_DB_ModItemCollection_Completed];

    IF OBJECT_ID(N'[dbo].[tbl_Synaptix_DB_ModItemCollection_Slots]', N'U') IS NOT NULL
        DROP TABLE [dbo].[tbl_Synaptix_DB_ModItemCollection_Slots];

    COMMIT TRANSACTION;
    PRINT '[Synaptix] ItemCollection DB objects rolled back cleanly.';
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
