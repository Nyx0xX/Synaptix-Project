USE [RF_WORLD]
GO

-- ============================================================================
-- Author:       Synaptix
-- Create Date:  2026-10-29
-- Script:       Synaptix_DB_ModItemLock.sql
-- Description:  Persistent storage and stored procedures for the Item Lock System
--               (Item Sealing / 아이템 봉인).
-- Target DB:    RF_WORLD
-- Version:      v1.0
-- ============================================================================

SET NOCOUNT ON;
SET XACT_ABORT ON;

BEGIN TRY
    BEGIN TRANSACTION;

    IF OBJECT_ID(N'[dbo].[tbl_Synaptix_DB_ModItemLock]', N'U') IS NULL
    BEGIN
        CREATE TABLE [dbo].[tbl_Synaptix_DB_ModItemLock]
        (
            [Serial]          [bigint] IDENTITY(1,1) NOT NULL,
            [CharSerial]      [int]                  NOT NULL, -- References tbl_base.Serial
            [StorageType]     [tinyint]              NOT NULL, -- 0 = Inven (Bag 1..5), 1 = Equip/Mount15, 2 = Embellish
            [SlotIndex]       [tinyint]              NOT NULL, -- 0..99 for Inven, 0..15 for Equip/Embellish/Mount, 0..6 internal Embellish
            [ItemKey]         [bigint]               NOT NULL, -- Permanent m_lnUID item instance identity
            [LockState]       [tinyint]              NOT NULL, -- 1 = Locked, 2 = Unlocking
            [UnlockEpoch]     [bigint]               NOT NULL DEFAULT (0), -- UTC epoch timestamp when unlock completes
            [CreatedAt]       [datetime]             NOT NULL DEFAULT (GETUTCDATE()),
            [UpdateDate]      [datetime]             NOT NULL
                CONSTRAINT [DF_tbl_Synaptix_DB_ModItemLock_UpdateDate]
                DEFAULT (GETDATE()),
            [RowVersion]      [rowversion]           NOT NULL,

            CONSTRAINT [PK_tbl_Synaptix_DB_ModItemLock]
                PRIMARY KEY CLUSTERED ([Serial]),
            CONSTRAINT [CK_tbl_Synaptix_DB_ModItemLock_StorageType]
                CHECK ([StorageType] IN (0, 1, 2)),
            CONSTRAINT [CK_tbl_Synaptix_DB_ModItemLock_LockState]
                CHECK ([LockState] IN (1, 2))
        ) ON [PRIMARY];

        CREATE UNIQUE NONCLUSTERED INDEX [IX_tbl_Synaptix_DB_ModItemLock_Slot]
            ON [dbo].[tbl_Synaptix_DB_ModItemLock] ([CharSerial] ASC, [StorageType] ASC, [SlotIndex] ASC);

        CREATE NONCLUSTERED INDEX [IX_tbl_Synaptix_DB_ModItemLock_Char]
            ON [dbo].[tbl_Synaptix_DB_ModItemLock] ([CharSerial] ASC);

        PRINT '[Synaptix] Table tbl_Synaptix_DB_ModItemLock created successfully.';
    END
    ELSE
    BEGIN
        PRINT '[Synaptix] Table tbl_Synaptix_DB_ModItemLock already exists. Preserving data and checking schema migration...';

        IF EXISTS (
            SELECT 1
            FROM sys.check_constraints
            WHERE name = N'CK_tbl_Synaptix_DB_ModItemLock_StorageType'
              AND parent_object_id = OBJECT_ID(N'[dbo].[tbl_Synaptix_DB_ModItemLock]')
              AND definition NOT LIKE N'%(2)%'
              AND definition NOT LIKE N'%,2%'
              AND definition NOT LIKE N'%, 2%'
        )
        BEGIN
            ALTER TABLE [dbo].[tbl_Synaptix_DB_ModItemLock]
                DROP CONSTRAINT [CK_tbl_Synaptix_DB_ModItemLock_StorageType];

            ALTER TABLE [dbo].[tbl_Synaptix_DB_ModItemLock]
                ADD CONSTRAINT [CK_tbl_Synaptix_DB_ModItemLock_StorageType]
                CHECK ([StorageType] IN (0, 1, 2));

            PRINT '[Synaptix] Migrated CK_tbl_Synaptix_DB_ModItemLock_StorageType to allow StorageType IN (0, 1, 2).';
        END
    END;

    -- Clean up locks on permanent character hard deletion
    IF OBJECT_ID(N'[dbo].[trg_Synaptix_DB_ModItemLock_CharacterDelete]', N'TR') IS NOT NULL
        DROP TRIGGER [dbo].[trg_Synaptix_DB_ModItemLock_CharacterDelete];

    EXEC(N'CREATE TRIGGER [dbo].[trg_Synaptix_DB_ModItemLock_CharacterDelete]
ON [dbo].[tbl_base]
AFTER DELETE
AS
BEGIN
    SET NOCOUNT ON;
    DELETE L
    FROM [dbo].[tbl_Synaptix_DB_ModItemLock] AS L
    INNER JOIN deleted AS D ON D.[Serial] = L.[CharSerial];
END;');

    -- Clean up locks on character soft deletion (DCK 0 -> 1)
    IF OBJECT_ID(N'[dbo].[trg_Synaptix_DB_ModItemLock_CharacterSoftDelete]', N'TR') IS NOT NULL
        DROP TRIGGER [dbo].[trg_Synaptix_DB_ModItemLock_CharacterSoftDelete];

    EXEC(N'CREATE TRIGGER [dbo].[trg_Synaptix_DB_ModItemLock_CharacterSoftDelete]
ON [dbo].[tbl_base]
AFTER UPDATE
AS
BEGIN
    SET NOCOUNT ON;
    IF NOT UPDATE([DCK]) RETURN;
    DELETE L
    FROM [dbo].[tbl_Synaptix_DB_ModItemLock] AS L
    INNER JOIN inserted AS I ON I.[Serial] = L.[CharSerial]
    INNER JOIN deleted  AS D ON D.[Serial] = I.[Serial]
    WHERE I.[DCK] = 1 AND ISNULL(D.[DCK], 0) = 0;
END;');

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

-- ============================================================================
-- Stored Procedures
-- ============================================================================

-- 1. Load active item locks for a character
IF OBJECT_ID(N'[dbo].[sp_Synaptix_DB_ModItemLock_Load]', N'P') IS NOT NULL
    DROP PROCEDURE [dbo].[sp_Synaptix_DB_ModItemLock_Load];
GO

CREATE PROCEDURE [dbo].[sp_Synaptix_DB_ModItemLock_Load]
    @CharSerial INT
AS
BEGIN
    SET NOCOUNT ON;

    SELECT
        [StorageType],
        [SlotIndex],
        [ItemKey],
        [LockState],
        [UnlockEpoch]
    FROM [dbo].[tbl_Synaptix_DB_ModItemLock] WITH (NOLOCK)
    WHERE [CharSerial] = @CharSerial;
END;
GO

-- 2. Upsert lock state for a slot
IF OBJECT_ID(N'[dbo].[sp_Synaptix_DB_ModItemLock_Set]', N'P') IS NOT NULL
    DROP PROCEDURE [dbo].[sp_Synaptix_DB_ModItemLock_Set];
GO

CREATE PROCEDURE [dbo].[sp_Synaptix_DB_ModItemLock_Set]
    @CharSerial  INT,
    @StorageType TINYINT,
    @SlotIndex   TINYINT,
    @ItemKey     BIGINT,
    @LockState   TINYINT,
    @UnlockEpoch BIGINT
AS
BEGIN
    SET NOCOUNT ON;
    SET XACT_ABORT ON;

    BEGIN TRANSACTION;

    -- Keep (CharSerial, ItemKey) unique if the same item previously had a stale row at another slot
    IF @ItemKey <> 0
    BEGIN
        DELETE FROM [dbo].[tbl_Synaptix_DB_ModItemLock]
        WHERE [CharSerial] = @CharSerial
          AND [ItemKey] = @ItemKey
          AND NOT ([StorageType] = @StorageType AND [SlotIndex] = @SlotIndex);
    END;

    MERGE [dbo].[tbl_Synaptix_DB_ModItemLock] WITH (HOLDLOCK) AS target
    USING (SELECT @CharSerial AS CharSerial, @StorageType AS StorageType, @SlotIndex AS SlotIndex) AS source
    ON (target.[CharSerial] = source.[CharSerial] AND target.[StorageType] = source.[StorageType] AND target.[SlotIndex] = source.[SlotIndex])
    WHEN MATCHED THEN
        UPDATE SET
            target.[ItemKey]     = @ItemKey,
            target.[LockState]   = @LockState,
            target.[UnlockEpoch] = @UnlockEpoch,
            target.[UpdateDate]  = GETDATE()
    WHEN NOT MATCHED THEN
        INSERT ([CharSerial], [StorageType], [SlotIndex], [ItemKey], [LockState], [UnlockEpoch], [CreatedAt], [UpdateDate])
        VALUES (@CharSerial, @StorageType, @SlotIndex, @ItemKey, @LockState, @UnlockEpoch, GETUTCDATE(), GETDATE());

    COMMIT TRANSACTION;
END;
GO

-- 3. Remove lock state for a slot
IF OBJECT_ID(N'[dbo].[sp_Synaptix_DB_ModItemLock_Remove]', N'P') IS NOT NULL
    DROP PROCEDURE [dbo].[sp_Synaptix_DB_ModItemLock_Remove];
GO

CREATE PROCEDURE [dbo].[sp_Synaptix_DB_ModItemLock_Remove]
    @CharSerial  INT,
    @StorageType TINYINT,
    @SlotIndex   TINYINT
AS
BEGIN
    SET NOCOUNT ON;

    DELETE FROM [dbo].[tbl_Synaptix_DB_ModItemLock]
    WHERE [CharSerial] = @CharSerial
      AND [StorageType] = @StorageType
      AND [SlotIndex] = @SlotIndex;
END;
GO

-- 4. Move lock record to an unoccupied slot (refuses silent swap on destination collision)
IF OBJECT_ID(N'[dbo].[sp_Synaptix_DB_ModItemLock_Move]', N'P') IS NOT NULL
    DROP PROCEDURE [dbo].[sp_Synaptix_DB_ModItemLock_Move];
GO

CREATE PROCEDURE [dbo].[sp_Synaptix_DB_ModItemLock_Move]
    @CharSerial  INT,
    @SrcStorage  TINYINT,
    @SrcSlot     TINYINT,
    @DstStorage  TINYINT,
    @DstSlot     TINYINT
AS
BEGIN
    SET NOCOUNT ON;
    SET XACT_ABORT ON;

    IF @SrcStorage = @DstStorage AND @SrcSlot = @DstSlot
        RETURN;

    BEGIN TRANSACTION;

    DECLARE @SrcRow BIGINT = (
        SELECT [Serial]
        FROM [dbo].[tbl_Synaptix_DB_ModItemLock] WITH (UPDLOCK, HOLDLOCK)
        WHERE [CharSerial] = @CharSerial AND [StorageType] = @SrcStorage AND [SlotIndex] = @SrcSlot
    );
    DECLARE @DstRow BIGINT = (
        SELECT [Serial]
        FROM [dbo].[tbl_Synaptix_DB_ModItemLock] WITH (UPDLOCK, HOLDLOCK)
        WHERE [CharSerial] = @CharSerial AND [StorageType] = @DstStorage AND [SlotIndex] = @DstSlot
    );

    IF @SrcRow IS NOT NULL AND @DstRow IS NOT NULL
    BEGIN
        -- Never silently relocate an unrelated item's lock row; use sp_Synaptix_DB_ModItemLock_Swap for intentional swaps.
        ROLLBACK TRANSACTION;
        RAISERROR('ItemLock destination slot already occupied', 16, 1);
        RETURN;
    END
    ELSE IF @SrcRow IS NOT NULL
    BEGIN
        UPDATE [dbo].[tbl_Synaptix_DB_ModItemLock]
        SET [StorageType] = @DstStorage,
            [SlotIndex]   = @DstSlot,
            [UpdateDate]  = GETDATE()
        WHERE [Serial] = @SrcRow;
    END

    COMMIT TRANSACTION;
END;
GO

-- 5. Swap two lock slots atomically (zero unique-index conflict)
IF OBJECT_ID(N'[dbo].[sp_Synaptix_DB_ModItemLock_Swap]', N'P') IS NOT NULL
    DROP PROCEDURE [dbo].[sp_Synaptix_DB_ModItemLock_Swap];
GO

CREATE PROCEDURE [dbo].[sp_Synaptix_DB_ModItemLock_Swap]
    @CharSerial  INT,
    @StorageA    TINYINT,
    @SlotA       TINYINT,
    @StorageB    TINYINT,
    @SlotB       TINYINT
AS
BEGIN
    SET NOCOUNT ON;
    SET XACT_ABORT ON;

    IF @StorageA = @StorageB AND @SlotA = @SlotB
        RETURN;

    BEGIN TRANSACTION;

    DECLARE @RowA BIGINT = (
        SELECT [Serial]
        FROM [dbo].[tbl_Synaptix_DB_ModItemLock]
        WHERE [CharSerial] = @CharSerial AND [StorageType] = @StorageA AND [SlotIndex] = @SlotA
    );
    DECLARE @RowB BIGINT = (
        SELECT [Serial]
        FROM [dbo].[tbl_Synaptix_DB_ModItemLock]
        WHERE [CharSerial] = @CharSerial AND [StorageType] = @StorageB AND [SlotIndex] = @SlotB
    );

    IF @RowA IS NOT NULL AND @RowB IS NOT NULL
    BEGIN
        UPDATE [dbo].[tbl_Synaptix_DB_ModItemLock]
        SET [StorageType] = 2, [SlotIndex] = 255
        WHERE [Serial] = @RowA;

        UPDATE [dbo].[tbl_Synaptix_DB_ModItemLock]
        SET [StorageType] = @StorageA, [SlotIndex] = @SlotA, [UpdateDate] = GETDATE()
        WHERE [Serial] = @RowB;

        UPDATE [dbo].[tbl_Synaptix_DB_ModItemLock]
        SET [StorageType] = @StorageB, [SlotIndex] = @SlotB, [UpdateDate] = GETDATE()
        WHERE [Serial] = @RowA;
    END
    ELSE IF @RowA IS NOT NULL
    BEGIN
        UPDATE [dbo].[tbl_Synaptix_DB_ModItemLock]
        SET [StorageType] = @StorageB, [SlotIndex] = @SlotB, [UpdateDate] = GETDATE()
        WHERE [Serial] = @RowA;
    END
    ELSE IF @RowB IS NOT NULL
    BEGIN
        UPDATE [dbo].[tbl_Synaptix_DB_ModItemLock]
        SET [StorageType] = @StorageA, [SlotIndex] = @SlotA, [UpdateDate] = GETDATE()
        WHERE [Serial] = @RowB;
    END

    COMMIT TRANSACTION;
END;
GO

