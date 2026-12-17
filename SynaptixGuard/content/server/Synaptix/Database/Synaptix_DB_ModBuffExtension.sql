USE [RF_WORLD]
GO

-- ============================================================================
-- Author:       Synaptix
-- Create Date:  2026-12-17
-- Script:       Synaptix_DB_ModBuffExtension.sql
-- Description:  Row-per-effect persistent storage, triggers, and stored
--               procedures for BuffExtension shadow continuous effect slots
--               (logical slots 8..15; stored as shadow SlotIndex 0..7).
-- Target DB:    RF_WORLD
-- Version:      v1.0
-- ============================================================================

SET NOCOUNT ON;
SET XACT_ABORT ON;

BEGIN TRY
    BEGIN TRANSACTION;

    IF OBJECT_ID(N'[dbo].[tbl_Synaptix_DB_ModBuffExtension]', N'U') IS NULL
    BEGIN
        CREATE TABLE [dbo].[tbl_Synaptix_DB_ModBuffExtension]
        (
            [CharSerial]   [int]          NOT NULL, -- References tbl_base.Serial
            [ContCode]     [tinyint]      NOT NULL, -- 0 = Harmful (DCF), 1 = Help (HCF)
            [SlotIndex]    [tinyint]      NOT NULL, -- 0..7 (shadow slots for logical 8..15)
            [EffectCode]   [tinyint]      NOT NULL, -- 0 = Skill, 1 = Force
            [EffectIndex]  [smallint]     NOT NULL, -- EDF record index
            [EffectLv]     [tinyint]      NOT NULL, -- 1..7 (1-based native _sf_continous::m_byLv)
            [LeftSec]      [int]          NOT NULL, -- Remaining duration in seconds (1..65535)
            [SavedAt]      [datetime2](0) NOT NULL
                CONSTRAINT [DF_tbl_Synaptix_DB_ModBuffExtension_SavedAt]
                DEFAULT (SYSUTCDATETIME()),

            CONSTRAINT [PK_tbl_Synaptix_DB_ModBuffExtension]
                PRIMARY KEY CLUSTERED ([CharSerial] ASC, [ContCode] ASC, [SlotIndex] ASC),
            CONSTRAINT [CK_tbl_Synaptix_DB_ModBuffExtension_ContCode]
                CHECK ([ContCode] IN (0, 1)),
            CONSTRAINT [CK_tbl_Synaptix_DB_ModBuffExtension_SlotIndex]
                CHECK ([SlotIndex] BETWEEN 0 AND 7),
            CONSTRAINT [CK_tbl_Synaptix_DB_ModBuffExtension_EffectCode]
                CHECK ([EffectCode] IN (0, 1)),
            CONSTRAINT [CK_tbl_Synaptix_DB_ModBuffExtension_EffectIndex]
                CHECK ([EffectIndex] >= 0),
            CONSTRAINT [CK_tbl_Synaptix_DB_ModBuffExtension_EffectLv]
                CHECK ([EffectLv] BETWEEN 1 AND 7),
            CONSTRAINT [CK_tbl_Synaptix_DB_ModBuffExtension_LeftSec]
                CHECK ([LeftSec] BETWEEN 1 AND 65535)
        ) ON [PRIMARY];

        PRINT '[Synaptix] Table tbl_Synaptix_DB_ModBuffExtension created successfully.';
    END
    ELSE
    BEGIN
        PRINT '[Synaptix] Table tbl_Synaptix_DB_ModBuffExtension already exists. Preserving existing rows.';
    END;

    -- Clean up extended buffs on permanent character hard deletion
    IF OBJECT_ID(N'[dbo].[trg_Synaptix_DB_ModBuffExtension_CharacterDelete]', N'TR') IS NOT NULL
        DROP TRIGGER [dbo].[trg_Synaptix_DB_ModBuffExtension_CharacterDelete];

    EXEC(N'CREATE TRIGGER [dbo].[trg_Synaptix_DB_ModBuffExtension_CharacterDelete]
ON [dbo].[tbl_base]
AFTER DELETE
AS
BEGIN
    SET NOCOUNT ON;
    DELETE B
    FROM [dbo].[tbl_Synaptix_DB_ModBuffExtension] AS B
    INNER JOIN deleted AS D ON D.[Serial] = B.[CharSerial];
END;');

    -- Clean up extended buffs on character soft deletion (DCK 0 -> 1)
    IF OBJECT_ID(N'[dbo].[trg_Synaptix_DB_ModBuffExtension_CharacterSoftDelete]', N'TR') IS NOT NULL
        DROP TRIGGER [dbo].[trg_Synaptix_DB_ModBuffExtension_CharacterSoftDelete];

    EXEC(N'CREATE TRIGGER [dbo].[trg_Synaptix_DB_ModBuffExtension_CharacterSoftDelete]
ON [dbo].[tbl_base]
AFTER UPDATE
AS
BEGIN
    SET NOCOUNT ON;
    IF NOT UPDATE([DCK]) RETURN;
    DELETE B
    FROM [dbo].[tbl_Synaptix_DB_ModBuffExtension] AS B
    INNER JOIN inserted AS I ON I.[Serial] = B.[CharSerial]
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

-- 1. Load active shadow buffs for a character
IF OBJECT_ID(N'[dbo].[sp_Synaptix_DB_ModBuffExtension_Load]', N'P') IS NOT NULL
    DROP PROCEDURE [dbo].[sp_Synaptix_DB_ModBuffExtension_Load];
GO

CREATE PROCEDURE [dbo].[sp_Synaptix_DB_ModBuffExtension_Load]
    @CharSerial INT
AS
BEGIN
    SET NOCOUNT ON;

    SELECT
        [ContCode],
        [SlotIndex],
        [EffectCode],
        [EffectIndex],
        [EffectLv],
        [LeftSec]
    FROM [dbo].[tbl_Synaptix_DB_ModBuffExtension] WITH (NOLOCK)
    WHERE [CharSerial] = @CharSerial
      AND [LeftSec] > 0
    ORDER BY [ContCode] ASC, [SlotIndex] ASC;
END;
GO

-- 2. Clear all shadow buffs for a character (used before save snapshot or on wipe)
IF OBJECT_ID(N'[dbo].[sp_Synaptix_DB_ModBuffExtension_Clear]', N'P') IS NOT NULL
    DROP PROCEDURE [dbo].[sp_Synaptix_DB_ModBuffExtension_Clear];
GO

CREATE PROCEDURE [dbo].[sp_Synaptix_DB_ModBuffExtension_Clear]
    @CharSerial INT
AS
BEGIN
    SET NOCOUNT ON;

    DELETE FROM [dbo].[tbl_Synaptix_DB_ModBuffExtension]
    WHERE [CharSerial] = @CharSerial;
END;
GO

-- 3. Upsert one shadow buff slot
IF OBJECT_ID(N'[dbo].[sp_Synaptix_DB_ModBuffExtension_Upsert]', N'P') IS NOT NULL
    DROP PROCEDURE [dbo].[sp_Synaptix_DB_ModBuffExtension_Upsert];
GO

CREATE PROCEDURE [dbo].[sp_Synaptix_DB_ModBuffExtension_Upsert]
    @CharSerial  INT,
    @ContCode    TINYINT,
    @SlotIndex   TINYINT,
    @EffectCode  TINYINT,
    @EffectIndex SMALLINT,
    @EffectLv    TINYINT,
    @LeftSec     INT
AS
BEGIN
    SET NOCOUNT ON;
    SET XACT_ABORT ON;

    MERGE [dbo].[tbl_Synaptix_DB_ModBuffExtension] WITH (HOLDLOCK) AS target
    USING (
        SELECT @CharSerial AS CharSerial, @ContCode AS ContCode, @SlotIndex AS SlotIndex
    ) AS source
    ON (
        target.[CharSerial] = source.[CharSerial] AND
        target.[ContCode]   = source.[ContCode]   AND
        target.[SlotIndex]  = source.[SlotIndex]
    )
    WHEN MATCHED THEN
        UPDATE SET
            target.[EffectCode]  = @EffectCode,
            target.[EffectIndex] = @EffectIndex,
            target.[EffectLv]    = @EffectLv,
            target.[LeftSec]     = @LeftSec,
            target.[SavedAt]     = SYSUTCDATETIME()
    WHEN NOT MATCHED THEN
        INSERT ([CharSerial], [ContCode], [SlotIndex], [EffectCode], [EffectIndex], [EffectLv], [LeftSec], [SavedAt])
        VALUES (@CharSerial, @ContCode, @SlotIndex, @EffectCode, @EffectIndex, @EffectLv, @LeftSec, SYSUTCDATETIME());
END;
GO
