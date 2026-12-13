USE [RF_WORLD]
GO

-- =============================================
-- Author:      Synaptix
-- Create Date: 2026-04-08
-- Description: Alters tbl_general to support extended currency limits (Max 4.29B)
-- Version:     v1.0
-- =============================================

-- 1. Upgrade 'Dalant' column to BIGINT
IF EXISTS(SELECT * FROM sys.columns WHERE Name = N'Dalant' AND Object_ID = Object_ID(N'[dbo].[tbl_base]'))
BEGIN
    -- Drop Default Constraint First (SQL Server restriction)
    IF EXISTS(SELECT * FROM sys.default_constraints WHERE name = N'DF_tbl_base_Dalant')
        ALTER TABLE [dbo].[tbl_base] DROP CONSTRAINT [DF_tbl_base_Dalant];

    -- Alter Column
    ALTER TABLE [dbo].[tbl_base] ALTER COLUMN [Dalant] [bigint] NOT NULL;
    
    -- Restore Default Constraint
    ALTER TABLE [dbo].[tbl_base] ADD CONSTRAINT [DF_tbl_base_Dalant] DEFAULT ((0)) FOR [Dalant];
    
    PRINT '[Synaptix] Column Dalant upgraded to BIGINT successfully.'
END
GO

-- 2. Upgrade 'Gold' column to BIGINT
IF EXISTS(SELECT * FROM sys.columns WHERE Name = N'Gold' AND Object_ID = Object_ID(N'[dbo].[tbl_base]'))
BEGIN
    -- Drop Default Constraint First
    IF EXISTS(SELECT * FROM sys.default_constraints WHERE name = N'DF_tbl_base_Gold')
        ALTER TABLE [dbo].[tbl_base] DROP CONSTRAINT [DF_tbl_base_Gold];

    -- Alter Column
    ALTER TABLE [dbo].[tbl_base] ALTER COLUMN [Gold] [bigint] NOT NULL;
    
    -- Restore Default Constraint
    ALTER TABLE [dbo].[tbl_base] ADD CONSTRAINT [DF_tbl_base_Gold] DEFAULT ((0)) FOR [Gold];
    
    PRINT '[Synaptix] Column Gold upgraded to BIGINT successfully.'
END
GO
