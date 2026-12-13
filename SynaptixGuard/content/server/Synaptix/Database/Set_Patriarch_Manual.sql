USE [RF_WORLD]
GO

/*******************************************************************************
  RF Online Patriarch / Council Manual Appointment Script
  ======================================================
  This script is used to manually assign or update a character's position 
  in the Race Council (Archon & Councilors) directly in the database.

  INSTRUCTIONS:
  1. Set the variables under the "USER CONFIGURATION" block below.
  2. Make sure ZoneServer is offline before executing to prevent cache issues.
  3. Execute this SQL script in SQL Server Management Studio (SSMS).
*******************************************************************************/

-- ==========================================
-- BEGIN: USER CONFIGURATION
-- ==========================================
DECLARE @TargetName VARCHAR(17) = 'Synaptix[B]'; -- Target character's nickname
DECLARE @TargetRace TINYINT     = 0;             -- Race Code (0 = Bellato, 1 = Cora, 2 = Accretia)
DECLARE @TargetPosition TINYINT = 4;             -- Target Council Position Code (See reference below)
-- ==========================================
-- END: USER CONFIGURATION
-- ==========================================


/*******************************************************************************
  RACE CODE REFERENCE:
  --------------------
  0 = Bellato
  1 = Cora
  2 = Accretia

  POSITION / CLASSTYPE REFERENCE:
  -------------------------------
  [ Election Winners / Left Wing - State = 2 (Elected via Votes) ]
  0 = Archon (Patriarch / Race Leader)
  1 = Left Consul (Left Vice-Leader)
  2 = Left Striker (Left Attacker)
  3 = Left Defender (Left Defender)
  4 = Left Supporter (Left Supporter)

  [ Appointed Positions / Right Wing - State = 3 (Appointed by Archon) ]
  5 = Right Consul (Right Vice-Leader)
  6 = Right Striker (Right Attacker)
  7 = Right Defender (Right Defender)
  8 = Right Supporter (Right Supporter)

  [ Commoner / Failed Candidate ]
  255 = Failed on Election (Demoted / Regular Player)
*******************************************************************************/


-- ==========================================
-- AUTOMATIC UPDATE / INSERT PROCESS
-- ==========================================

-- 1. Automatically fetch the latest active election serial (eSerial) from tbl_patriarch_elect
DECLARE @ElectSerial INT;
SELECT TOP 1 @ElectSerial = Serial 
FROM tbl_patriarch_elect 
ORDER BY Serial DESC;

-- Fallback to 1 if no election history is found
IF @ElectSerial IS NULL SET @ElectSerial = 1;

-- Ensure election period is set to active in-office status (ProcType = 4)
-- ZoneServer internal startup query specifically requires 'ProcType >= 4' to load candidates into memory!
UPDATE dbo.tbl_patriarch_elect
SET ProcType = 4, tmUpdate = GETDATE()
WHERE Serial = @ElectSerial AND ProcType < 4;

-- 2. Determine State based on target position (Left Wing/Archon = 2, Right Wing = 3)
DECLARE @State TINYINT = 2;
IF @TargetPosition >= 5 AND @TargetPosition <= 8
    SET @State = 3; -- Right wing appointed by Archon
ELSE IF @TargetPosition = 255
    SET @State = 1; -- Failed/discharge

-- 3. Retrieve Avatar Serial (ASerial) from tbl_base by character name
DECLARE @CharSerial INT;
DECLARE @BaseRace INT;
SELECT @CharSerial = Serial, @BaseRace = Race FROM tbl_base WHERE Name = @TargetName;

IF @CharSerial IS NULL
BEGIN
    PRINT 'ERROR: Character ''' + @TargetName + ''' not found in tbl_base table!';
    RETURN;
END

-- Auto-detect / align Race if not properly configured (0=Bellato, 1=Cora, 2=Accretia)
IF @TargetRace IS NULL OR @TargetRace > 2
    SET @TargetRace = CAST((@BaseRace / 2) AS TINYINT);

-- 4. Check if someone else is currently holding this target position in the SAME race and election period
-- If yes, demote them to regular player (ClassType = 255, State = 1) to prevent duplicate assignments
IF EXISTS (
    SELECT 1 
    FROM dbo.tbl_patriarch_candidate 
    WHERE eSerial = @ElectSerial 
      AND Race = @TargetRace 
      AND ClassType = @TargetPosition 
      AND ASerial <> @CharSerial
      AND @TargetPosition <> 255
)
BEGIN
    UPDATE dbo.tbl_patriarch_candidate
    SET ClassType = 255, 
        State = 1,
        dtUpScore = GETDATE()
    WHERE eSerial = @ElectSerial 
      AND Race = @TargetRace 
      AND ClassType = @TargetPosition 
      AND ASerial <> @CharSerial;
      
    PRINT 'INFO: Demoted previous holder of ClassType ' + CAST(@TargetPosition AS VARCHAR(3)) + ' to ClassType 255.';
END

-- 5. Insert or Update candidate status in the database
IF EXISTS (
    SELECT 1 
    FROM dbo.tbl_patriarch_candidate 
    WHERE eSerial = @ElectSerial AND ASerial = @CharSerial
)
BEGIN
    -- If character already exists in candidate table for this period, UPDATE it
    UPDATE dbo.tbl_patriarch_candidate
    SET Race = @TargetRace, -- Ensure race is aligned properly to prevent mismatch issues (e.g. Cora/Accretia)
        ClassType = @TargetPosition,
        State = @State,
        dtUpScore = GETDATE()
    WHERE eSerial = @ElectSerial AND ASerial = @CharSerial;
    
    PRINT 'SUCCESS: Character ''' + @TargetName + ''' found in candidates list. Position updated to ClassType: ' + CAST(@TargetPosition AS VARCHAR(3)) + ' for eSerial: ' + CAST(@ElectSerial AS VARCHAR(10)) + '.';
END
ELSE
BEGIN
    -- If character is not in candidate table for this period, INSERT a new record
    INSERT INTO dbo.tbl_patriarch_candidate (
        eSerial,    -- Current election period ID
        Race,       -- Race Code
        Lv,         -- Level at registration
        Rank,       -- PVP Rank at registration
        Grade,      -- PVP Grade
        PvpPoint,   -- Current PvP Points
        ASerial,    -- Avatar Serial (Unique Character ID)
        AName,      -- Character Name
        GSerial,    -- Guild Serial (-1 if guildless)
        GName,      -- Guild Name (empty if guildless)
        WinCnt,     -- Historical win count (Default 0)
        ClassType,  -- Council Position ID (0-8, or 255)
        State,      -- Status (1=Failed, 2=Win, 3=Appointed)
        Score,      -- Current Vote Score (Default 0)
        Refund,     -- Refund status (Default 0)
        dtUpScore   -- Last updated timestamp
    )
    SELECT 
        @ElectSerial,
        @TargetRace, -- Insert matching selected configuration race (fixing Cora/Accretia mismatch)
        b.Lv,
        ISNULL(r.Rank, 1) AS Rank,
        ISNULL(r.Grade, 1) AS Grade,
        ISNULL(r.PvpPoint, 0.0) AS PvpPoint,
        b.Serial AS ASerial,
        b.Name AS AName,
        -1 AS GSerial,
        '' AS GName,
        0 AS WinCnt,
        @TargetPosition AS ClassType,
        @State AS State,
        0 AS Score,
        0 AS Refund,
        GETDATE() AS dtUpScore
    FROM tbl_base AS b
    LEFT JOIN tbl_PvpRankToday AS r ON b.Serial = r.Serial
    WHERE b.Serial = @CharSerial;

    PRINT 'SUCCESS: Character ''' + @TargetName + ''' not found in candidates list. Performed INSERT to ClassType: ' + CAST(@TargetPosition AS VARCHAR(3)) + ' for eSerial: ' + CAST(@ElectSerial AS VARCHAR(10)) + '.';
END
GO
