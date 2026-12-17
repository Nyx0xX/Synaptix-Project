USE [RF_WORLD]
GO

-- ============================================================================
-- Author:       Synaptix
-- Create Date:  2026-12-17
-- Script:       Synaptix_DB_ModItemCollection.sql
-- Description:  Persistent storage, triggers, and stored procedures for the
--               Item Collection System (RF 4.55 Codex -> AoP 4.15).
--               Idempotent migration — preserves existing rows on re-run.
-- Target DB:    RF_WORLD
-- Version:      v1.0
-- ============================================================================

SET NOCOUNT ON;
SET XACT_ABORT ON;

BEGIN TRY
    BEGIN TRANSACTION;

    -- 1. Slot Progress Table (one row per owner + collection with active slots)
    IF OBJECT_ID(N'[dbo].[tbl_Synaptix_DB_ModItemCollection_Slots]', N'U') IS NULL
    BEGIN
        CREATE TABLE [dbo].[tbl_Synaptix_DB_ModItemCollection_Slots]
        (
            [OwnerType]      [tinyint]     NOT NULL CONSTRAINT [DF_Synaptix_IC_Slots_OwnerType] DEFAULT (0), -- 0 = Character (OwnerId=CharSerial), 1 = AccountRace (OwnerId=AccountSerial)
            [OwnerId]        [int]         NOT NULL,
            [RaceCode]       [tinyint]     NOT NULL CONSTRAINT [DF_Synaptix_IC_Slots_RaceCode] DEFAULT (0),  -- 0=Bellato, 1=Cora, 2=Accretia (0 when OwnerType=0)
            [CollectionIdx]  [smallint]    NOT NULL, -- 0..3213 matching ItemCollection.bin
            [SlotMask]       [tinyint]     NOT NULL, -- 6-bit mask (bits 0..5)
            [UpdatedAt]      [datetime2]   NOT NULL CONSTRAINT [DF_Synaptix_IC_Slots_UpdatedAt] DEFAULT (SYSUTCDATETIME()),

            CONSTRAINT [PK_tbl_Synaptix_DB_ModItemCollection_Slots]
                PRIMARY KEY CLUSTERED ([OwnerType], [OwnerId], [RaceCode], [CollectionIdx]),
            CONSTRAINT [CK_tbl_Synaptix_DB_ModItemCollection_Slots_OwnerType]
                CHECK ([OwnerType] IN (0, 1)),
            CONSTRAINT [CK_tbl_Synaptix_DB_ModItemCollection_Slots_SlotMask]
                CHECK ([SlotMask] BETWEEN 0 AND 63)
        ) ON [PRIMARY];

        CREATE NONCLUSTERED INDEX [IX_tbl_Synaptix_DB_ModItemCollection_Slots_Owner]
            ON [dbo].[tbl_Synaptix_DB_ModItemCollection_Slots] ([OwnerType] ASC, [OwnerId] ASC, [RaceCode] ASC);

        PRINT '[Synaptix] Table tbl_Synaptix_DB_ModItemCollection_Slots created successfully.';
    END
    ELSE
    BEGIN
        PRINT '[Synaptix] Table tbl_Synaptix_DB_ModItemCollection_Slots already exists — preserving data.';
    END;

    -- 2. Completed Collections Table (permanent & timed completion records)
    IF OBJECT_ID(N'[dbo].[tbl_Synaptix_DB_ModItemCollection_Completed]', N'U') IS NULL
    BEGIN
        CREATE TABLE [dbo].[tbl_Synaptix_DB_ModItemCollection_Completed]
        (
            [OwnerType]      [tinyint]     NOT NULL CONSTRAINT [DF_Synaptix_IC_Comp_OwnerType] DEFAULT (0),
            [OwnerId]        [int]         NOT NULL,
            [RaceCode]       [tinyint]     NOT NULL CONSTRAINT [DF_Synaptix_IC_Comp_RaceCode] DEFAULT (0),
            [CollectionIdx]  [smallint]    NOT NULL,
            [CompletedAtUtc] [bigint]      NOT NULL, -- Unix epoch seconds
            [ExpiresAtUtc]   [bigint]      NOT NULL CONSTRAINT [DF_Synaptix_IC_Comp_ExpiresAt] DEFAULT (0), -- 0 = Permanent
            [RewardClaimed]  [bit]         NOT NULL CONSTRAINT [DF_Synaptix_IC_Comp_Reward] DEFAULT (0),
            [UpdatedAt]      [datetime2]   NOT NULL CONSTRAINT [DF_Synaptix_IC_Comp_UpdatedAt] DEFAULT (SYSUTCDATETIME()),

            CONSTRAINT [PK_tbl_Synaptix_DB_ModItemCollection_Completed]
                PRIMARY KEY CLUSTERED ([OwnerType], [OwnerId], [RaceCode], [CollectionIdx]),
            CONSTRAINT [CK_tbl_Synaptix_DB_ModItemCollection_Completed_OwnerType]
                CHECK ([OwnerType] IN (0, 1))
        ) ON [PRIMARY];

        CREATE NONCLUSTERED INDEX [IX_tbl_Synaptix_DB_ModItemCollection_Completed_Owner]
            ON [dbo].[tbl_Synaptix_DB_ModItemCollection_Completed] ([OwnerType] ASC, [OwnerId] ASC, [RaceCode] ASC);

        PRINT '[Synaptix] Table tbl_Synaptix_DB_ModItemCollection_Completed created successfully.';
    END
    ELSE
    BEGIN
        PRINT '[Synaptix] Table tbl_Synaptix_DB_ModItemCollection_Completed already exists — preserving data.';
    END;

    -- 3. Immutable Audit Ledger (registrations, completions, rewards, expiries, GM actions)
    IF OBJECT_ID(N'[dbo].[tbl_Synaptix_DB_ModItemCollection_Audit]', N'U') IS NULL
    BEGIN
        CREATE TABLE [dbo].[tbl_Synaptix_DB_ModItemCollection_Audit]
        (
            [AuditId]        [bigint] IDENTITY(1,1) NOT NULL,
            [OwnerType]      [tinyint]     NOT NULL,
            [OwnerId]        [int]         NOT NULL,
            [CharSerial]     [int]         NOT NULL,
            [RaceCode]       [tinyint]     NOT NULL,
            [ActionType]     [tinyint]     NOT NULL, -- 1=RegisterSlot, 2=Complete, 3=RewardGrant, 4=Expire, 5=GmReset, 6=GmComplete
            [CollectionIdx]  [smallint]    NOT NULL,
            [SlotIdx]        [tinyint]     NOT NULL,
            [ItemTableCode]  [tinyint]     NOT NULL,
            [ItemIndex]      [smallint]    NOT NULL,
            [ItemUpgrade]    [tinyint]     NOT NULL,
            [ItemUID]        [bigint]      NOT NULL,
            [CreatedAt]      [datetime2]   NOT NULL CONSTRAINT [DF_Synaptix_IC_Audit_CreatedAt] DEFAULT (SYSUTCDATETIME()),

            CONSTRAINT [PK_tbl_Synaptix_DB_ModItemCollection_Audit]
                PRIMARY KEY CLUSTERED ([AuditId])
        ) ON [PRIMARY];

        CREATE NONCLUSTERED INDEX [IX_tbl_Synaptix_DB_ModItemCollection_Audit_Char]
            ON [dbo].[tbl_Synaptix_DB_ModItemCollection_Audit] ([CharSerial] ASC, [CreatedAt] DESC);

        PRINT '[Synaptix] Table tbl_Synaptix_DB_ModItemCollection_Audit created successfully.';
    END
    ELSE
    BEGIN
        PRINT '[Synaptix] Table tbl_Synaptix_DB_ModItemCollection_Audit already exists — preserving data.';
    END;

    -- Character hard-delete cleanup trigger (character-scoped rows only; preserves audit ledger)
    IF OBJECT_ID(N'[dbo].[trg_Synaptix_DB_ModItemCollection_CharacterDelete]', N'TR') IS NOT NULL
        DROP TRIGGER [dbo].[trg_Synaptix_DB_ModItemCollection_CharacterDelete];

    EXEC(N'CREATE TRIGGER [dbo].[trg_Synaptix_DB_ModItemCollection_CharacterDelete]
ON [dbo].[tbl_base]
AFTER DELETE
AS
BEGIN
    SET NOCOUNT ON;
    DELETE S
    FROM [dbo].[tbl_Synaptix_DB_ModItemCollection_Slots] AS S
    INNER JOIN deleted AS D ON D.[Serial] = S.[OwnerId]
    WHERE S.[OwnerType] = 0;

    DELETE C
    FROM [dbo].[tbl_Synaptix_DB_ModItemCollection_Completed] AS C
    INNER JOIN deleted AS D ON D.[Serial] = C.[OwnerId]
    WHERE C.[OwnerType] = 0;
END;');

    -- Character soft-delete cleanup trigger (DCK 0 -> 1)
    IF OBJECT_ID(N'[dbo].[trg_Synaptix_DB_ModItemCollection_CharacterSoftDelete]', N'TR') IS NOT NULL
        DROP TRIGGER [dbo].[trg_Synaptix_DB_ModItemCollection_CharacterSoftDelete];

    EXEC(N'CREATE TRIGGER [dbo].[trg_Synaptix_DB_ModItemCollection_CharacterSoftDelete]
ON [dbo].[tbl_base]
AFTER UPDATE
AS
BEGIN
    SET NOCOUNT ON;
    IF NOT UPDATE([DCK]) RETURN;

    DELETE S
    FROM [dbo].[tbl_Synaptix_DB_ModItemCollection_Slots] AS S
    INNER JOIN inserted AS I ON I.[Serial] = S.[OwnerId]
    INNER JOIN deleted  AS D ON D.[Serial] = I.[Serial]
    WHERE S.[OwnerType] = 0 AND I.[DCK] = 1 AND ISNULL(D.[DCK], 0) = 0;

    DELETE C
    FROM [dbo].[tbl_Synaptix_DB_ModItemCollection_Completed] AS C
    INNER JOIN inserted AS I ON I.[Serial] = C.[OwnerId]
    INNER JOIN deleted  AS D ON D.[Serial] = I.[Serial]
    WHERE C.[OwnerType] = 0 AND I.[DCK] = 1 AND ISNULL(D.[DCK], 0) = 0;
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

-- 1. Load slot masks for an owner
IF OBJECT_ID(N'[dbo].[sp_Synaptix_DB_ModItemCollection_LoadSlots]', N'P') IS NOT NULL
    DROP PROCEDURE [dbo].[sp_Synaptix_DB_ModItemCollection_LoadSlots];
GO

CREATE PROCEDURE [dbo].[sp_Synaptix_DB_ModItemCollection_LoadSlots]
    @OwnerType TINYINT,
    @OwnerId   INT,
    @RaceCode  TINYINT
AS
BEGIN
    SET NOCOUNT ON;

    SELECT
        [CollectionIdx],
        [SlotMask]
    FROM [dbo].[tbl_Synaptix_DB_ModItemCollection_Slots] WITH (NOLOCK)
    WHERE [OwnerType] = @OwnerType
      AND [OwnerId]   = @OwnerId
      AND [RaceCode]  = @RaceCode;
END;
GO

-- 2. Load completed collections for an owner
IF OBJECT_ID(N'[dbo].[sp_Synaptix_DB_ModItemCollection_LoadCompleted]', N'P') IS NOT NULL
    DROP PROCEDURE [dbo].[sp_Synaptix_DB_ModItemCollection_LoadCompleted];
GO

CREATE PROCEDURE [dbo].[sp_Synaptix_DB_ModItemCollection_LoadCompleted]
    @OwnerType TINYINT,
    @OwnerId   INT,
    @RaceCode  TINYINT
AS
BEGIN
    SET NOCOUNT ON;

    SELECT
        [CollectionIdx],
        [CompletedAtUtc],
        [ExpiresAtUtc],
        [RewardClaimed]
    FROM [dbo].[tbl_Synaptix_DB_ModItemCollection_Completed] WITH (NOLOCK)
    WHERE [OwnerType] = @OwnerType
      AND [OwnerId]   = @OwnerId
      AND [RaceCode]  = @RaceCode;
END;
GO

-- 3. Upsert slot mask (and optionally completion record) + append audit row atomically
IF OBJECT_ID(N'[dbo].[sp_Synaptix_DB_ModItemCollection_RegisterSlot]', N'P') IS NOT NULL
    DROP PROCEDURE [dbo].[sp_Synaptix_DB_ModItemCollection_RegisterSlot];
GO

CREATE PROCEDURE [dbo].[sp_Synaptix_DB_ModItemCollection_RegisterSlot]
    @OwnerType       TINYINT,
    @OwnerId         INT,
    @CharSerial      INT,
    @RaceCode        TINYINT,
    @CollectionIdx   SMALLINT,
    @SlotIdx         TINYINT,
    @NewSlotMask     TINYINT,
    @IsCompleted     BIT,
    @CompletedAtUtc  BIGINT,
    @ExpiresAtUtc    BIGINT,
    @RewardClaimed   BIT,
    @ItemTableCode   TINYINT,
    @ItemIndex       SMALLINT,
    @ItemUpgrade     TINYINT,
    @ItemUID         BIGINT
AS
BEGIN
    SET NOCOUNT ON;
    SET XACT_ABORT ON;

    BEGIN TRANSACTION;

    MERGE [dbo].[tbl_Synaptix_DB_ModItemCollection_Slots] WITH (HOLDLOCK) AS T
    USING (
        SELECT @OwnerType AS OwnerType, @OwnerId AS OwnerId, @RaceCode AS RaceCode, @CollectionIdx AS CollectionIdx
    ) AS S
    ON (T.[OwnerType] = S.[OwnerType] AND T.[OwnerId] = S.[OwnerId] AND T.[RaceCode] = S.[RaceCode] AND T.[CollectionIdx] = S.[CollectionIdx])
    WHEN MATCHED THEN
        UPDATE SET T.[SlotMask] = @NewSlotMask, T.[UpdatedAt] = SYSUTCDATETIME()
    WHEN NOT MATCHED THEN
        INSERT ([OwnerType], [OwnerId], [RaceCode], [CollectionIdx], [SlotMask], [UpdatedAt])
        VALUES (@OwnerType, @OwnerId, @RaceCode, @CollectionIdx, @NewSlotMask, SYSUTCDATETIME());

    IF @IsCompleted = 1
    BEGIN
        MERGE [dbo].[tbl_Synaptix_DB_ModItemCollection_Completed] WITH (HOLDLOCK) AS C
        USING (
            SELECT @OwnerType AS OwnerType, @OwnerId AS OwnerId, @RaceCode AS RaceCode, @CollectionIdx AS CollectionIdx
        ) AS S
        ON (C.[OwnerType] = S.[OwnerType] AND C.[OwnerId] = S.[OwnerId] AND C.[RaceCode] = S.[RaceCode] AND C.[CollectionIdx] = S.[CollectionIdx])
        WHEN MATCHED THEN
            UPDATE SET
                C.[CompletedAtUtc] = @CompletedAtUtc,
                C.[ExpiresAtUtc]   = @ExpiresAtUtc,
                C.[RewardClaimed]  = @RewardClaimed,
                C.[UpdatedAt]      = SYSUTCDATETIME()
        WHEN NOT MATCHED THEN
            INSERT ([OwnerType], [OwnerId], [RaceCode], [CollectionIdx], [CompletedAtUtc], [ExpiresAtUtc], [RewardClaimed], [UpdatedAt])
            VALUES (@OwnerType, @OwnerId, @RaceCode, @CollectionIdx, @CompletedAtUtc, @ExpiresAtUtc, @RewardClaimed, SYSUTCDATETIME());
    END;

    INSERT INTO [dbo].[tbl_Synaptix_DB_ModItemCollection_Audit]
        ([OwnerType], [OwnerId], [CharSerial], [RaceCode], [ActionType], [CollectionIdx], [SlotIdx], [ItemTableCode], [ItemIndex], [ItemUpgrade], [ItemUID])
    VALUES
        (@OwnerType, @OwnerId, @CharSerial, @RaceCode, CASE WHEN @IsCompleted = 1 THEN 2 ELSE 1 END, @CollectionIdx, @SlotIdx, @ItemTableCode, @ItemIndex, @ItemUpgrade, @ItemUID);

    COMMIT TRANSACTION;
END;
GO

-- 4. Reset all or one collection for GM %collection reset
IF OBJECT_ID(N'[dbo].[sp_Synaptix_DB_ModItemCollection_Reset]', N'P') IS NOT NULL
    DROP PROCEDURE [dbo].[sp_Synaptix_DB_ModItemCollection_Reset];
GO

CREATE PROCEDURE [dbo].[sp_Synaptix_DB_ModItemCollection_Reset]
    @OwnerType     TINYINT,
    @OwnerId       INT,
    @CharSerial    INT,
    @RaceCode      TINYINT,
    @CollectionIdx SMALLINT -- -1 = reset all
AS
BEGIN
    SET NOCOUNT ON;
    SET XACT_ABORT ON;

    BEGIN TRANSACTION;

    IF @CollectionIdx < 0
    BEGIN
        DELETE FROM [dbo].[tbl_Synaptix_DB_ModItemCollection_Slots]
        WHERE [OwnerType] = @OwnerType AND [OwnerId] = @OwnerId AND [RaceCode] = @RaceCode;

        DELETE FROM [dbo].[tbl_Synaptix_DB_ModItemCollection_Completed]
        WHERE [OwnerType] = @OwnerType AND [OwnerId] = @OwnerId AND [RaceCode] = @RaceCode;
    END
    ELSE
    BEGIN
        DELETE FROM [dbo].[tbl_Synaptix_DB_ModItemCollection_Slots]
        WHERE [OwnerType] = @OwnerType AND [OwnerId] = @OwnerId AND [RaceCode] = @RaceCode AND [CollectionIdx] = @CollectionIdx;

        DELETE FROM [dbo].[tbl_Synaptix_DB_ModItemCollection_Completed]
        WHERE [OwnerType] = @OwnerType AND [OwnerId] = @OwnerId AND [RaceCode] = @RaceCode AND [CollectionIdx] = @CollectionIdx;
    END;

    INSERT INTO [dbo].[tbl_Synaptix_DB_ModItemCollection_Audit]
        ([OwnerType], [OwnerId], [CharSerial], [RaceCode], [ActionType], [CollectionIdx], [SlotIdx], [ItemTableCode], [ItemIndex], [ItemUpgrade], [ItemUID])
    VALUES
        (@OwnerType, @OwnerId, @CharSerial, @RaceCode, 5, @CollectionIdx, 255, 255, -1, 0, 0);

    COMMIT TRANSACTION;
END;
GO
