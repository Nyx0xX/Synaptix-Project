USE [RF_WORLD]
GO

SET ANSI_NULLS ON;
SET QUOTED_IDENTIFIER ON;
GO

-- ============================================================================
-- Author:       Synaptix
-- Create Date:  2026-12-17
-- Script:       Synaptix_DB_ModAuctionHouse.sql
-- Description:  Persistent offline/overflow seller payout escrow and stored
--               procedures for the Cross-Race Auction House mod.
-- Target DB:    RF_WORLD
-- Version:      v1.0
-- ============================================================================

SET NOCOUNT ON;
SET XACT_ABORT ON;

BEGIN TRY
    BEGIN TRANSACTION;

    IF OBJECT_ID(N'[dbo].[tbl_Synaptix_DB_ModAuctionHouse_PendingPay]', N'U') IS NULL
    BEGIN
        CREATE TABLE [dbo].[tbl_Synaptix_DB_ModAuctionHouse_PendingPay]
        (
            [Id]            [bigint] IDENTITY(1,1) NOT NULL,
            [SellerSerial]  [int]                  NOT NULL, -- References tbl_base.Serial
            [SellerAccount] [varchar](32)          NOT NULL
                CONSTRAINT [DF_tbl_Synaptix_DB_ModAuctionHouse_PendingPay_SellerAccount]
                DEFAULT (''),
            [RegistSerial]  [int]                  NOT NULL, -- Native tbl_utsellinfo.serial
            [BuyerSerial]   [int]                  NOT NULL, -- References tbl_base.Serial
            [Amount]        [bigint]               NOT NULL, -- Net payout credited to seller
            [Tax]           [bigint]               NOT NULL
                CONSTRAINT [DF_tbl_Synaptix_DB_ModAuctionHouse_PendingPay_Tax]
                DEFAULT (0),
            [Currency]      [tinyint]              NOT NULL, -- 0 = Racial, 1 = Gold, 2 = Cash
            [Status]        [tinyint]              NOT NULL
                CONSTRAINT [DF_tbl_Synaptix_DB_ModAuctionHouse_PendingPay_Status]
                DEFAULT (0),                                 -- 0 = Pending, 1 = Claimed, 2 = RolledBack
            [CreatedAt]     [datetime]             NOT NULL
                CONSTRAINT [DF_tbl_Synaptix_DB_ModAuctionHouse_PendingPay_CreatedAt]
                DEFAULT (GETUTCDATE()),
            [ClaimedAt]     [datetime]             NULL,

            CONSTRAINT [PK_tbl_Synaptix_DB_ModAuctionHouse_PendingPay]
                PRIMARY KEY CLUSTERED ([Id]),
            CONSTRAINT [UQ_tbl_Synaptix_DB_ModAuctionHouse_PendingPay_RegCur]
                UNIQUE NONCLUSTERED ([RegistSerial] ASC, [Currency] ASC),
            CONSTRAINT [CK_tbl_Synaptix_DB_ModAuctionHouse_PendingPay_Amount]
                CHECK ([Amount] > 0),
            CONSTRAINT [CK_tbl_Synaptix_DB_ModAuctionHouse_PendingPay_Tax]
                CHECK ([Tax] >= 0),
            CONSTRAINT [CK_tbl_Synaptix_DB_ModAuctionHouse_PendingPay_Currency]
                CHECK ([Currency] IN (0, 1, 2)),
            CONSTRAINT [CK_tbl_Synaptix_DB_ModAuctionHouse_PendingPay_Status]
                CHECK ([Status] IN (0, 1, 2))
        ) ON [PRIMARY];

        CREATE NONCLUSTERED INDEX [IX_tbl_Synaptix_DB_ModAuctionHouse_PendingPay_SellerPending]
            ON [dbo].[tbl_Synaptix_DB_ModAuctionHouse_PendingPay] ([SellerSerial] ASC, [Status] ASC)
            INCLUDE ([Amount], [Currency], [RegistSerial], [SellerAccount])
            WHERE ([Status] = 0);

        PRINT '[Synaptix] Table tbl_Synaptix_DB_ModAuctionHouse_PendingPay created successfully.';
    END
    ELSE
    BEGIN
        PRINT '[Synaptix] Table tbl_Synaptix_DB_ModAuctionHouse_PendingPay already exists. Preserving existing rows.';
    END;

    -- Clean up unclaimed rows only on permanent hard deletion of tbl_base
    IF OBJECT_ID(N'[dbo].[trg_Synaptix_DB_ModAuctionHouse_CharacterDelete]', N'TR') IS NOT NULL
        DROP TRIGGER [dbo].[trg_Synaptix_DB_ModAuctionHouse_CharacterDelete];

    EXEC(N'CREATE TRIGGER [dbo].[trg_Synaptix_DB_ModAuctionHouse_CharacterDelete]
ON [dbo].[tbl_base]
AFTER DELETE
AS
BEGIN
    SET NOCOUNT ON;
    UPDATE P
       SET P.[Status] = 2,
           P.[ClaimedAt] = GETUTCDATE()
      FROM [dbo].[tbl_Synaptix_DB_ModAuctionHouse_PendingPay] AS P
     INNER JOIN deleted AS D ON D.[Serial] = P.[SellerSerial]
     WHERE P.[Status] = 0;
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

-- 1. Idempotent insert of an offline/overflow seller payout
IF OBJECT_ID(N'[dbo].[sp_Synaptix_DB_ModAuctionHouse_InsertPendingPay]', N'P') IS NOT NULL
    DROP PROCEDURE [dbo].[sp_Synaptix_DB_ModAuctionHouse_InsertPendingPay];
GO

CREATE PROCEDURE [dbo].[sp_Synaptix_DB_ModAuctionHouse_InsertPendingPay]
    @SellerSerial  INT,
    @SellerAccount VARCHAR(32),
    @RegistSerial  INT,
    @BuyerSerial   INT,
    @Amount        BIGINT,
    @Tax           BIGINT,
    @Currency      TINYINT
AS
BEGIN
    SET NOCOUNT ON;
    SET XACT_ABORT ON;

    IF @Amount <= 0 OR @Currency NOT IN (0, 1, 2)
    BEGIN
        SELECT CAST(0 AS BIT) AS [Inserted];
        RETURN;
    END;

    BEGIN TRANSACTION;

    IF NOT EXISTS (
        SELECT 1
          FROM [dbo].[tbl_Synaptix_DB_ModAuctionHouse_PendingPay] WITH (UPDLOCK, HOLDLOCK)
         WHERE [RegistSerial] = @RegistSerial
           AND [Currency]     = @Currency
    )
    BEGIN
        INSERT INTO [dbo].[tbl_Synaptix_DB_ModAuctionHouse_PendingPay]
            ([SellerSerial], [SellerAccount], [RegistSerial], [BuyerSerial], [Amount], [Tax], [Currency], [Status], [CreatedAt])
        VALUES
            (@SellerSerial, ISNULL(@SellerAccount, ''), @RegistSerial, @BuyerSerial, @Amount, @Tax, @Currency, 0, GETUTCDATE());

        COMMIT TRANSACTION;
        SELECT CAST(1 AS BIT) AS [Inserted];
        RETURN;
    END;

    COMMIT TRANSACTION;
    SELECT CAST(0 AS BIT) AS [Inserted];
END;
GO

-- 2. Atomic claim of pending seller payouts on login (UPDLOCK, READPAST prevents double-claim)
IF OBJECT_ID(N'[dbo].[sp_Synaptix_DB_ModAuctionHouse_ClaimPendingPay]', N'P') IS NOT NULL
    DROP PROCEDURE [dbo].[sp_Synaptix_DB_ModAuctionHouse_ClaimPendingPay];
GO

CREATE PROCEDURE [dbo].[sp_Synaptix_DB_ModAuctionHouse_ClaimPendingPay]
    @SellerSerial   INT,
    @CurrencyFilter TINYINT = 255 -- 255 = all currencies, or 0/1/2
AS
BEGIN
    SET NOCOUNT ON;
    SET XACT_ABORT ON;

    DECLARE @Claimed TABLE
    (
        [Id]            BIGINT      NOT NULL,
        [RegistSerial]  INT         NOT NULL,
        [Amount]        BIGINT      NOT NULL,
        [Currency]      TINYINT     NOT NULL,
        [SellerAccount] VARCHAR(32) NOT NULL
    );

    BEGIN TRANSACTION;

    UPDATE P
       SET P.[Status]    = 1,
           P.[ClaimedAt] = GETUTCDATE()
    OUTPUT INSERTED.[Id],
           INSERTED.[RegistSerial],
           INSERTED.[Amount],
           INSERTED.[Currency],
           INSERTED.[SellerAccount]
      INTO @Claimed ([Id], [RegistSerial], [Amount], [Currency], [SellerAccount])
      FROM [dbo].[tbl_Synaptix_DB_ModAuctionHouse_PendingPay] AS P WITH (UPDLOCK, READPAST)
     WHERE P.[SellerSerial] = @SellerSerial
       AND P.[Status]       = 0
       AND (@CurrencyFilter = 255 OR P.[Currency] = @CurrencyFilter);

    COMMIT TRANSACTION;

    SELECT [Id], [RegistSerial], [Amount], [Currency], [SellerAccount]
      FROM @Claimed
     ORDER BY [Id] ASC;
END;
GO

-- 3. Re-queue (Status = 0) or permanently roll back (Status = 2) a claimed/pending payout
IF OBJECT_ID(N'[dbo].[sp_Synaptix_DB_ModAuctionHouse_RollbackPendingPay]', N'P') IS NOT NULL
    DROP PROCEDURE [dbo].[sp_Synaptix_DB_ModAuctionHouse_RollbackPendingPay];
GO

CREATE PROCEDURE [dbo].[sp_Synaptix_DB_ModAuctionHouse_RollbackPendingPay]
    @Id        BIGINT,
    @NewStatus TINYINT -- 0 = Pending (retry later), 2 = RolledBack (cancelled)
AS
BEGIN
    SET NOCOUNT ON;
    SET XACT_ABORT ON;

    IF @NewStatus NOT IN (0, 2)
        RETURN;

    UPDATE [dbo].[tbl_Synaptix_DB_ModAuctionHouse_PendingPay]
       SET [Status]    = @NewStatus,
           [ClaimedAt] = CASE WHEN @NewStatus = 0 THEN NULL ELSE GETUTCDATE() END
     WHERE [Id] = @Id;
END;
GO
