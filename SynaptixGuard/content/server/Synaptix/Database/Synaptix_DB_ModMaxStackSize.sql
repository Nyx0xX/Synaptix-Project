USE [RF_BILLING]
GO

-- ============================================================================
-- Project:      Synaptix GameGuard & Server Engine (RF Online 4.15 AoP)
-- Script:       Synaptix_DB_ModMaxStackSize.sql
-- Description:  Dynamic In-Place Patcher for Billing Stored Procedures.
--               Reads the existing live procedure definition from SQL Server
--               and only patches the legacy CCR quantity clamp from 99 to 'X' (255).
--               Does NOT overwrite custom procedure logic or drop permissions.
-- Target DB:    RF_BILLING
-- Version:      v2.0 (Dynamic In-Place Patcher)
-- ============================================================================

SET NOCOUNT ON;

-- 1. Configure Desired Max Stack Limit ('X')
DECLARE @targetCap INT = 255; -- Ubah nilai ini jika ingin batas lain (misal 255)

-- 2. Dynamic In-Place Patching Cursor
DECLARE @procName NVARCHAR(100);
DECLARE @sql NVARCHAR(MAX);
DECLARE @patchedCount INT = 0;

DECLARE proc_cursor CURSOR FOR 
    SELECT name 
    FROM sys.procedures 
    WHERE name IN ('RF_ChargeBalance', 'RF_ChargeBalance_415');

OPEN proc_cursor;
FETCH NEXT FROM proc_cursor INTO @procName;

WHILE @@FETCH_STATUS = 0
BEGIN
    SELECT @sql = OBJECT_DEFINITION(OBJECT_ID(@procName));
    
    -- Cek apakah procedure memiliki clamp legacy (>99 atau > 99)
    IF @sql IS NOT NULL AND (@sql LIKE '%>99%' OR @sql LIKE '%> 99%')
    BEGIN
        -- Ubah 'CREATE PROCEDURE' menjadi 'ALTER PROCEDURE'
        SET @sql = STUFF(@sql, PATINDEX('%CREATE%PROCEDURE%', @sql), 6, 'ALTER');
        
        -- Patch clamp legacy dari 99 ke target cap
        SET @sql = REPLACE(@sql, '>99', '>' + CAST(@targetCap AS VARCHAR(10)));
        SET @sql = REPLACE(@sql, '> 99', '> ' + CAST(@targetCap AS VARCHAR(10)));
        
        -- Eksekusi perubahan ke SQL Server secara in-place
        EXEC sp_executesql @sql;
        SET @patchedCount = @patchedCount + 1;
        PRINT '[Synaptix] Patched ' + @procName + ' successfully (Clamp upgraded to ' + CAST(@targetCap AS VARCHAR(10)) + ').';
    END
    ELSE IF @sql IS NOT NULL AND @sql LIKE '%>' + CAST(@targetCap AS VARCHAR(10)) + '%'
    BEGIN
        PRINT '[Synaptix] ' + @procName + ' is already configured with clamp > ' + CAST(@targetCap AS VARCHAR(10)) + '.';
    END
    ELSE
    BEGIN
        PRINT '[Synaptix] Notice: ' + @procName + ' does not contain legacy 99 clamp. Skipped.';
    END

    FETCH NEXT FROM proc_cursor INTO @procName;
END;

CLOSE proc_cursor;
DEALLOCATE proc_cursor;

PRINT '[Synaptix] Max stack billing procedure patch complete. Total procedures patched: ' + CAST(@patchedCount AS VARCHAR(10));
GO
