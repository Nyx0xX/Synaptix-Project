USE [RF_WORLD]
GO

-- ============================================================================
-- Author:       Synaptix
-- Create Date:  2026-10-28
-- Script:       Synaptix_DB_ModMountSystem.sql
-- Description:  Persistent storage for the additional Mount System equipment slot.
-- Target DB:    RF_WORLD
-- Version:      v1.0
-- ============================================================================
-- Storage contract:
--   Serial identifies tbl_base.Serial. One row means one equipped mount;
--   no row means an empty slot. Do not insert placeholder or empty-item rows.
--   The client displays slot 16 (zero-based cell 15). This is not EK6/EK7.
--
--   ItemUID and Durability preserve the native unsigned 64-bit bit patterns in
--   SQL BIGINT, matching native RF item storage. Values with bit 63 set are
--   represented as negative signed BIGINT values, not truncated or clamped.
--   Upgrade, ETSerialNumber, ItemTime and LendRegdTime store unsigned 32-bit
--   values as nonnegative BIGINT, including 4294967295 when used as a sentinel.
--   ItemTime and LendRegdTime retain native values; they are not SQL dates.
--   CsMethod=1 stores remaining online-use seconds; the server converts to/from
--   a runtime deadline. CsMethod=2 stores the native absolute expiry time.
--
-- Integration contract:
--   Transfer inventory ownership and write/delete this row in the SAME native
--   character-save transaction and connection. This schema alone does not
--   implement login/save hooks or prevent duplicates across inventory tables.
--   Use RowVersion for conditional update/delete and check affected row counts.
--   Coordinate absent-row inserts with the native character/session save lock.
--   UpdateDate must be set to GETDATE() on UPDATE; its default covers INSERT.
--   Preserve equipment across login, but do not restore an active riding buff.
--   Runtime pointers, storage indices and session item serials are not stored.
--   Character delete/restore/copy tools must explicitly handle this table,
--   following the native DCK policy. No cascading deletion is introduced.
--
-- Re-running this script preserves existing rows and does not recreate a table.
-- Future schema changes must use an explicit migration rather than DROP TABLE.
-- ============================================================================

SET NOCOUNT ON;
SET XACT_ABORT ON;

BEGIN TRY
    BEGIN TRANSACTION;

    IF OBJECT_ID(N'[dbo].[tbl_Synaptix_DB_ModMountSystem]', N'U') IS NULL
    BEGIN
        CREATE TABLE [dbo].[tbl_Synaptix_DB_ModMountSystem]
        (
            [Serial]          [int]       NOT NULL,
            [ItemUID]         [bigint]    NOT NULL,
            [TableCode]       [tinyint]   NOT NULL,
            [ItemIndex]       [int]       NOT NULL,
            [Durability]      [bigint]    NOT NULL,
            [Upgrade]         [bigint]    NOT NULL,
            [IsLocked]        [bit]       NOT NULL,
            [ETSerialNumber]  [bigint]    NOT NULL,
            [CsMethod]        [tinyint]   NOT NULL,
            [ItemTime]        [bigint]    NOT NULL,
            [LendRegdTime]    [bigint]    NOT NULL,
            [UpdateDate]      [datetime]  NOT NULL
                CONSTRAINT [DF_tbl_Synaptix_DB_ModMountSystem_UpdateDate]
                DEFAULT (GETDATE()),
            [RowVersion]      [rowversion] NOT NULL,

            CONSTRAINT [PK_tbl_Synaptix_DB_ModMountSystem]
                PRIMARY KEY CLUSTERED ([Serial]),
            CONSTRAINT [UQ_tbl_Synaptix_DB_ModMountSystem_ItemUID]
                UNIQUE NONCLUSTERED ([ItemUID]),
            CONSTRAINT [CK_tbl_Synaptix_DB_ModMountSystem_ItemUID]
                CHECK ([ItemUID] <> 0),
            -- Mounts use the server cloak item table (client table 8).
            CONSTRAINT [CK_tbl_Synaptix_DB_ModMountSystem_TableCode]
                CHECK ([TableCode] = 7),
            CONSTRAINT [CK_tbl_Synaptix_DB_ModMountSystem_ItemIndex]
                CHECK ([ItemIndex] BETWEEN 0 AND 65534),
            CONSTRAINT [CK_tbl_Synaptix_DB_ModMountSystem_Upgrade]
                CHECK ([Upgrade] BETWEEN 0 AND 4294967295),
            CONSTRAINT [CK_tbl_Synaptix_DB_ModMountSystem_ETSerialNumber]
                CHECK ([ETSerialNumber] BETWEEN 0 AND 4294967295),
            CONSTRAINT [CK_tbl_Synaptix_DB_ModMountSystem_ItemTime]
                CHECK ([ItemTime] BETWEEN 0 AND 4294967295),
            CONSTRAINT [CK_tbl_Synaptix_DB_ModMountSystem_LendRegdTime]
                CHECK ([LendRegdTime] BETWEEN 0 AND 4294967295)
        ) ON [PRIMARY];

        PRINT '[Synaptix] Table tbl_Synaptix_DB_ModMountSystem created successfully.';
    END
    ELSE
    BEGIN
        PRINT '[Synaptix] Table tbl_Synaptix_DB_ModMountSystem already exists. Existing data preserved.';
    END;

    -- DCK soft deletion keeps equipment for native character restoration.
    -- Permanent deletion removes the extra slot together with its owner.
    IF OBJECT_ID(N'[dbo].[trg_Synaptix_DB_ModMountSystem_CharacterDelete]', N'TR') IS NULL
    BEGIN
        EXEC(N'CREATE TRIGGER [dbo].[trg_Synaptix_DB_ModMountSystem_CharacterDelete]
            ON [dbo].[tbl_base]
            AFTER DELETE
            AS
            BEGIN
                SET NOCOUNT ON;
                DELETE mount
                FROM [dbo].[tbl_Synaptix_DB_ModMountSystem] AS mount
                INNER JOIN deleted AS [owner] ON [owner].[Serial] = mount.[Serial];
            END;');
    END;

    COMMIT TRANSACTION;
END TRY
BEGIN CATCH
    IF XACT_STATE() <> 0
        ROLLBACK TRANSACTION;

    DECLARE @ErrorMessage NVARCHAR(4000) = ERROR_MESSAGE();
    RAISERROR(N'[Synaptix] Mount System schema installation failed: %s', 16, 1, @ErrorMessage);
END CATCH;
GO
