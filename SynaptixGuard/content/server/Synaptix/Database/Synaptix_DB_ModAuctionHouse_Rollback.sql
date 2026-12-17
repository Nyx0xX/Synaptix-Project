USE [RF_WORLD]
GO

-- ============================================================================
-- Author:       Synaptix
-- Create Date:  2026-12-17
-- Script:       Synaptix_DB_ModAuctionHouse_Rollback.sql
-- Description:  Clean rollback for AuctionHouse DB objects in RF_WORLD.
--               Native tbl_utsellinfo / tbl_utsingleiteminfo / tbl_utresultinfo
--               tables are never altered by this mod and remain untouched.
-- Target DB:    RF_WORLD
-- Version:      v1.0
-- ============================================================================

SET NOCOUNT ON;
SET XACT_ABORT ON;

BEGIN TRY
    BEGIN TRANSACTION;

    IF OBJECT_ID(N'[dbo].[sp_Synaptix_DB_ModAuctionHouse_RollbackPendingPay]', N'P') IS NOT NULL
        DROP PROCEDURE [dbo].[sp_Synaptix_DB_ModAuctionHouse_RollbackPendingPay];

    IF OBJECT_ID(N'[dbo].[sp_Synaptix_DB_ModAuctionHouse_ClaimPendingPay]', N'P') IS NOT NULL
        DROP PROCEDURE [dbo].[sp_Synaptix_DB_ModAuctionHouse_ClaimPendingPay];

    IF OBJECT_ID(N'[dbo].[sp_Synaptix_DB_ModAuctionHouse_InsertPendingPay]', N'P') IS NOT NULL
        DROP PROCEDURE [dbo].[sp_Synaptix_DB_ModAuctionHouse_InsertPendingPay];

    IF OBJECT_ID(N'[dbo].[trg_Synaptix_DB_ModAuctionHouse_CharacterDelete]', N'TR') IS NOT NULL
        DROP TRIGGER [dbo].[trg_Synaptix_DB_ModAuctionHouse_CharacterDelete];

    IF OBJECT_ID(N'[dbo].[tbl_Synaptix_DB_ModAuctionHouse_PendingPay]', N'U') IS NOT NULL
        DROP TABLE [dbo].[tbl_Synaptix_DB_ModAuctionHouse_PendingPay];

    COMMIT TRANSACTION;
    PRINT '[Synaptix] AuctionHouse DB rollback completed successfully.';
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
