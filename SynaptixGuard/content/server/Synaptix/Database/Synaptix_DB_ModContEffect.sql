USE [RF_WORLD]
GO

-- =============================================
-- Author:      Synaptix
-- Create Date: 2026-04-05
-- Description: Shadow Table for Extended Buff Slots (8-12)
-- Version:     v3.0
-- =============================================

IF EXISTS (SELECT * FROM sys.objects WHERE object_id = OBJECT_ID(N'[dbo].[tbl_Synaptix_DB_ModContEffect]') AND type in (N'U'))
BEGIN
    DROP TABLE [dbo].[tbl_Synaptix_DB_ModContEffect];
END

CREATE TABLE [dbo].[tbl_Synaptix_DB_ModContEffect](
    [Serial] [int] NOT NULL PRIMARY KEY,
    
    -- Shadow Help Continued Factor (Buffs 8-12)
    [HCF8] [bigint] DEFAULT 0,
    [HCF9] [bigint] DEFAULT 0,
    [HCF10] [bigint] DEFAULT 0,
    [HCF11] [bigint] DEFAULT 0,
    [HCF12] [bigint] DEFAULT 0,

    -- Shadow Damage Continued Factor (Debuffs 8-12)
    [DCF8] [bigint] DEFAULT 0,
    [DCF9] [bigint] DEFAULT 0,
    [DCF10] [bigint] DEFAULT 0,
    [DCF11] [bigint] DEFAULT 0,
    [DCF12] [bigint] DEFAULT 0,

    [UpdateDate] [datetime] DEFAULT GETDATE()
) ON [PRIMARY]
GO

PRINT '[Synaptix] Table tbl_Synaptix_DB_ModContEffect created successfully.'
GO
