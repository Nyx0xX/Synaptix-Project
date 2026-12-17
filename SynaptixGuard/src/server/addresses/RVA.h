#pragma once
#include <stdint.h>

// =============================================================
// GLOBAL ADDRESS TABLE (RVA MAP)
// =============================================================
// Centralized definitions for all Legacy Game Engine offsets.
// Base Address is assumed to be retrieved via GetModuleHandle(NULL).

namespace RVA {
// ---------------------------------------------------------
// Player Logic (Hooks)
// ---------------------------------------------------------
constexpr uintptr_t CalcExp = 0x322D0;         // CPlayer::CalcExp
constexpr uintptr_t AlterExp = 0x345C0;        // CPlayer::AlterExp
constexpr uintptr_t SetServerRate = 0x18F480;  // CMainThread::SetServerRate
constexpr uintptr_t AlterExp_Animus = 0xDA790; // CAnimus::AlterExp
constexpr uintptr_t Emb_AlterStat =
    0x30DA0; // CPlayer::Emb_AlterStat (Central Mastery)

// [GLOBAL RATE VARIABLES]
// Bases for memory-direct overrides found via Xrefs
constexpr uintptr_t g_ItemRootRate = 0x835400;
constexpr uintptr_t g_MasteryRate = 0x83540C;
constexpr uintptr_t g_PlayerExpRate = 0x835414;
constexpr uintptr_t g_AnimsExpRate = 0x835410;
constexpr uintptr_t g_LostExpRate = 0x83541C;
constexpr uintptr_t g_ForceRate = 0x835408;
constexpr uintptr_t SetDamage = 0x36780; // Possible Update Required?
constexpr uintptr_t ChatAllRequest =
    0x15D4B0; // Verified via IDA (0x14015D4B0)yer::pc_ChatAllRequest
constexpr uintptr_t ChatCircleRequest =
    0x15C4F0;                                  // Verified via IDA (0x14015C4F0)
constexpr uintptr_t ChatMapRequest = 0x15D2C0; // Verified via IDA (0x14015D2C0)
constexpr uintptr_t ChatCheatRequest =
    0x15CD50; // Verified via IDA (0x14015CD50)
constexpr uintptr_t SendData_ChatTrans =
    0xA03B0; // Notice Interceptor (Verified by Nyx)
constexpr uintptr_t TakeGroundingItem =
    0x7D7E0; // CPlayer::pc_TakeGroundingItem
constexpr uintptr_t CreateItemBox =
    0x10F840; // CItemBox* CreateItemBox(_STORAGE_LIST::_db_con*, CPlayer*, ...)
              // FIRST overload — player drops only
constexpr uintptr_t CItemBoxCreate =
    0x10E670; // CItemBox::Create — catches ALL item box creation
constexpr uintptr_t GetEff_Have = 0x4CD60; // _effect_parameter::GetEff_Have
constexpr uintptr_t GetIndexEmptyCon =
    0xC7490;                                 // _STORAGE_LIST::GetIndexEmptyCon
constexpr uintptr_t IsRidingUnit = 0xC1BA0;  // CPlayer::IsRidingUnit
constexpr uintptr_t IsSiegeMode = 0xAECD0;   // CPlayer::IsSiegeMode
constexpr uintptr_t IsPartyMode = 0x1CA50;   // CPartyPlayer::IsPartyMode
constexpr uintptr_t IsBossMonster = 0x50850; // CMonster::IsBossMonster
constexpr uintptr_t TowerIsEmpty = 0x72390;  // _TOWER_PARAM::IsEmpty
constexpr uintptr_t Emb_AlterDurPoint = 0x303F0; // CPlayer::Emb_AlterDurPoint
constexpr uintptr_t Emb_AddStorage = 0x2F410;    // CPlayer::Emb_AddStorage
constexpr uintptr_t GetNewItemSerial = 0xC5C60;  // CPlayerDB::GetNewItemSerial
constexpr uintptr_t IsOverLapItem = 0x168F0;     // IsOverLapItem(int tableCode)
constexpr uintptr_t pc_CanSelectClassRequest =
    0x667D0; // CPlayer::pc_CanSelectClassRequest
constexpr uintptr_t pc_SelectClassRequest =
    0x64200; // CPlayer::pc_SelectClassRequest
constexpr uintptr_t SendMsg_SelectClassResult =
    0xA2280; // CPlayer::SendMsg_SelectClassResult
constexpr uintptr_t InsertSFContEffect =
    0x11A7B0; // CCharacter::InsertSFContEffect
constexpr uintptr_t RemoveSFContEffect =
    0x11B350;                                // CCharacter::RemoveSFContEffect
constexpr uintptr_t UpdateSFCont = 0x11B800; // CCharacter::UpdateSFCont
constexpr uintptr_t IsSFActableByClass = 0x70170; // CPlayer::IsSFActableByClass

// ---------------------------------------------------------
// Player Data Access (Getters/Setters)
// ---------------------------------------------------------
constexpr uintptr_t GetLevel = 0x48F00;  // CPlayer::GetLevel
constexpr uintptr_t GetHP = 0x48EA0;     // CPlayer::GetHP
constexpr uintptr_t GetFP = 0x4FAA0;     // CPlayer::GetFP
constexpr uintptr_t GetSP = 0x4FAE0;     // CPlayer::GetSP
constexpr uintptr_t GetDP = 0x4FB20;     // CPlayer::GetDefense (DP)
constexpr uintptr_t GetMaxFP = 0x4E520;  // CPlayer::GetMaxFP
constexpr uintptr_t GetMaxSP = 0x4E5A0;  // CPlayer::GetMaxSP
constexpr uintptr_t GetMaxDP = 0x4C9D0;  // CPlayer::GetMaxDP
constexpr uintptr_t IsPremium = 0x41010; // CPlayer::IsPremium

// ---------------------------------------------------------
// Stat Uncap Packet Senders
// ---------------------------------------------------------
constexpr uintptr_t SendMsg_MaxHFSP       = 0x99C80; // CPlayer::SendMsg_MaxHFSP [11,3]
constexpr uintptr_t SendMsg_Recover       = 0x99D40; // CPlayer::SendMsg_Recover [11,2]
constexpr uintptr_t SendMsg_AlterSPInform = 0xA2710; // CPlayer::SendMsg_AlterSPInform [11,12]
constexpr uintptr_t SendMsg_AlterHPInform = 0xA2830; // CPlayer::SendMsg_AlterHPInform [11,14]
constexpr uintptr_t SendMsg_AlterMaxDP    = 0xA2C10; // CPlayer::SendMsg_AlterMaxDP [11,133]
constexpr uintptr_t SendMsg_SetHPInform   = 0xA3BF0; // CPlayer::SendMsg_SetHPInform [17,13]
constexpr uintptr_t SendMsg_SetSPInform   = 0xA3C90; // CPlayer::SendMsg_SetSPInform [17,14]

// ---------------------------------------------------------
// Combat Attack Serializers & Broadcast (ZoneServer x64)
// ---------------------------------------------------------
constexpr uintptr_t SendMsg_AttackResult_Gen             = 0x97A60; // [5, 7] Normal Attack
constexpr uintptr_t SendMsg_AttackResult_Skill           = 0x97C80; // [5, 8] Skill Attack
constexpr uintptr_t SendMsg_AttackResult_Force           = 0x97F20; // [5, 9] Force Attack
constexpr uintptr_t SendMsg_AttackResult_SelfDestruction = 0x98570; // [5, 25] Self-Destruct
constexpr uintptr_t CircleReport                         = 0x120C50; // CGameObject::CircleReport (5-arg)
constexpr uintptr_t CircleReport_5Arg                    = 0x120C50; // CGameObject::CircleReport(uchar*, char*, int, bool)
constexpr uintptr_t CircleReport_6Arg                    = 0x120F90; // CGameObject::CircleReport(uchar*, char*, int, uint32_t, bool)

constexpr uintptr_t GetDalant = 0xF710; // CPlayerDB::GetDalant
constexpr uintptr_t GetGold   = 0xF720; // CPlayerDB::GetGold
constexpr uintptr_t SetDalant =
    0x4F9E0; // CPlayerDB::SetDalant (or CPlayer::SetMoney)
constexpr uintptr_t IsClassChangeableLv =
    0xC5A30; // CPlayerDB::IsClassChangeableLv

// ---------------------------------------------------------
// Animus Logic
// ---------------------------------------------------------
constexpr uintptr_t GetAnimusLevel = 0xDE440; // CAnimus::GetLevel

// ---------------------------------------------------------
// Objects / Global Arrays
// ---------------------------------------------------------
constexpr uintptr_t ItemBoxBase = 0xEA4130; // g_ItemBox array pointer

// ---------------------------------------------------------
// GM Commands (Native Table Integration)
// ---------------------------------------------------------
constexpr uintptr_t RegistCheatTable = 0x19F950;
constexpr uintptr_t RegistCheatTableUnion = 0x19F9D0;
constexpr uintptr_t RegistCheatTableOnlyInternal = 0x1A2C60;
constexpr uintptr_t RegistCheat = 0x1A3530;
constexpr uintptr_t RegistCheatEndRecord = 0x1A3AC0;

// ---------------------------------------------------------
// Static Patches (Offsets from Base)
// ---------------------------------------------------------
constexpr uintptr_t BankGoldMax = 0x5E4330;   // 0x1405E4330 - 0x140000000
constexpr uintptr_t BankDalantMax = 0x5E4338; // 0x1405E4338 - 0x140000000
constexpr uintptr_t TrunkIoMoneyRequest =
    0xB7BB0; // 0x1400B7BB0 (Trunk Deposit/Withdraw clamp)
constexpr uintptr_t CanAddMoneyForMaxLimMoney = 0x19BA0; // 0x140019BA0
constexpr uintptr_t CanAddMoneyForMaxLimGold = 0x19C20;  // 0x140019C20
constexpr uintptr_t DataValidCheckRevise =
    0xD0A30;                              // 0x1400D0A30 (2B Loader Clamp)
constexpr uintptr_t AddDalant = 0x2D140;  // 0x14002D140 (2B Add Clamp)
constexpr uintptr_t dev_dalant = 0x84D30; // 0x140084D30 (2B GM Clamp)
constexpr uintptr_t AddGold = 0x2D370;    // 0x14002D370 (500k Gold Add Clamp)
constexpr uintptr_t dev_gold = 0x84E60;   // 0x140084E60 (500k GM Clamp)
constexpr uintptr_t Reged_Char_Complete =
    0xC9A70; // 0x1400C9A70 (Lobby UI Clamp)

// ---------------------------------------------------------
// Networking & Global Processes
// ---------------------------------------------------------
constexpr uintptr_t LoadSendMsg_Raw = 0x3CACB0;
constexpr uintptr_t LoadSendMsg_Wrapper = 0x3CB2E0;
constexpr uintptr_t g_NetProcess = 0xEA4018; // Corrected: g_Network.m_pProcess[0] in ZoneServer x64 (verified from disassembly)
constexpr uintptr_t g_Main = 0xEF3370;       // CMainThread Global RVA
// ZoneServer 4.15: native GetBoosterAddSpeed uses item table 7 (+0x4D0)
// and SFContDelMessage resolves effect table 0 at RVA 0x397E0380.
constexpr uintptr_t ItemRecordTables = 0x397DEA10;
constexpr uintptr_t EffectRecordTables = 0x397E0380;
constexpr uintptr_t RecordDataStride = 0xB0;
constexpr uintptr_t g_Player = 0x397EB280;   // CPlayer Array (.data)
constexpr uintptr_t ClientLineAnalysis = 0x16EE90; // CNetworkEX::ClientLineAnalysis (Main-17 Dispatcher)
constexpr uintptr_t pc_EquipPart = 0x77F80;
constexpr uintptr_t pc_EmbellishPart = 0x78440;
constexpr uintptr_t pc_OffPart = 0x78AF0;
constexpr uintptr_t pc_AlterItemSlotRequest = 0xB9780;
constexpr uintptr_t pc_AlterLinkBoardSlotRequest = 0xB98A0; // CPlayer::pc_AlterLinkBoardSlotRequest
constexpr uintptr_t Emb_EquipLink = 0x31DC0;                // CPlayer::Emb_EquipLink
constexpr uintptr_t SendMsg_LinkBoardDownloadResult = 0x9DAC0; // CPlayer::SendMsg_LinkBoardDownloadResult
constexpr uintptr_t CPlayerDB_PushLink = 0xC5390;           // CPlayerDB::PushLink
constexpr uintptr_t CPlayerDB_PopLink = 0xC5460;            // CPlayerDB::PopLink
constexpr uintptr_t CPlayerDB_GetPtrItemStorage = 0xC5CC0;  // CPlayerDB::GetPtrItemStorage
constexpr uintptr_t CUserDB_Update_LinkBoardSlot = 0xCDC30; // CUserDB::Update_LinkBoardSlot
constexpr uintptr_t SendMsg_EquipPartResult = 0x9B5D0;  // [7,10]
constexpr uintptr_t SendMsg_EmbellishResult = 0x9B660;  // [7,12]
constexpr uintptr_t SendMsg_OffPartResult = 0x9B6F0; // [7,14]; 0x9B700 is inside this function
constexpr uintptr_t NetClose = 0x241E0;              // CPlayer::NetClose
constexpr uintptr_t ExitUpdateDataToWorld = 0x31EF0; // CPlayer::ExitUpdateDataToWorld
constexpr uintptr_t SetEquipEffect = 0x27FD0;        // CPlayer::SetEquipEffect
constexpr uintptr_t CalcEquipSpeed = 0x2E860;        // CPlayer::CalcEquipSpeed
constexpr uintptr_t IsEffectableEquip = 0x2EEF0;     // CPlayer::IsEffectableEquip
constexpr uintptr_t SenseState = 0x2EE30;            // CPlayer::SenseState
constexpr uintptr_t GetSkillLv = 0x0F7F0;            // _MASTERY_PARAM::GetSkillLv
constexpr uintptr_t EquipSF_IsEnableSkill = 0xD5EF0; // CEquipItemSFAgent::IsEnableSkill
constexpr uintptr_t EquipSF_StartContSF = 0xD6200;   // CEquipItemSFAgent::StartContSF
constexpr uintptr_t EquipSF_EndContSF = 0xD6350;     // CEquipItemSFAgent::EndContSF
constexpr uintptr_t BreakCloakBooster = 0x3D8A0;     // CPlayer::BreakCloakBooster

// ---------------------------------------------------------
// 13-Slot Buff Engine RVAs
// ---------------------------------------------------------
constexpr uintptr_t db_Load_UI = 0x145FE0;   // CMainThread::_db_Load_UI
constexpr uintptr_t db_Update_UI = 0x14B520; // CMainThread::_db_Update_UI
constexpr uintptr_t SFContInsertMessage =
    0x2B360;                                    // CPlayer::SFContInsertMessage
constexpr uintptr_t SFContDelMessage = 0x2B5A0; // CPlayer::SFContDelMessage
constexpr uintptr_t SFContUpdateTimeMessage =
    0x2B750; // CPlayer::SFContUpdateTimeMessage
constexpr uintptr_t SendMsg_AddEffect = 0xA4410; // CPlayer::SendMsg_AddEffect
constexpr uintptr_t SendMsg_AlterContEffectTime =
    0xA4180; // CPlayer::SendMsg_AlterContEffectTime
constexpr uintptr_t LoadSendMsg = 0x3CA0B0;  // WARNING: Inside CNetProcess::RecvThread (DO NOT USE); use LoadSendMsg_Raw / LoadSendMsg_Wrapper
constexpr uintptr_t GetRecord = 0xF5F0;      // CRecordData::GetRecord (Effect)
constexpr uintptr_t CalcEffectBit = 0x4F2C0; // CCharacter::CalcEffectBit
constexpr uintptr_t GetSFContCurTime =
    0xF730;                                 // _sf_continous::GetSFContCurTime
constexpr uintptr_t SetEff_Plus = 0x4E8E0;  // _effect_parameter::SetEff_Plus
constexpr uintptr_t SetEff_Rate = 0x4E840;  // _effect_parameter::SetEff_Rate
constexpr uintptr_t SetEff_State = 0x4E990; // _effect_parameter::SetEff_State
constexpr uintptr_t RemoveSFContHelpByEffect =
    0x11B5F0; // CCharacter::RemoveSFContHelpByEffect

// ---------------------------------------------------------
// Optimization & System
// ---------------------------------------------------------
constexpr uintptr_t OnDQSRun = 0x183330;
constexpr uintptr_t PopNode_Front = 0x48440;
constexpr uintptr_t AsyncLogger_LogInternal = 0x316240;
constexpr uintptr_t CLogFile_Write = 0x49540;
constexpr uintptr_t CLogFile_WriteFromArg_A = 0x239320; // CLogFile::WriteFromArg(const char*, va_list)
constexpr uintptr_t CLogFile_WriteFromArg_W = 0x2901B0; // CLogFile::WriteFromArg(const wchar_t*, va_list)
constexpr uintptr_t OnLoop = 0x3C98D0;
constexpr uintptr_t DatabaseInit = 0x181B90;

// ---------------------------------------------------------
// ZoneEngine Native Acceleration RVAs (x64, Verified vs .exe.asm / .exe.c)
// ---------------------------------------------------------
constexpr uintptr_t ContUserSaveJobCheck       = 0x18E6B0; // CMainThread::ContUserSaveJobCheck
constexpr uintptr_t UpdateContUserSave         = 0x0CBE80; // CUserDB::UpdateContUserSave(bool bDirect)
constexpr uintptr_t CUserDB_Lobby_Char_Request = 0x0CB5D0; // CUserDB::Lobby_Char_Request (74,944 B /RTCs)
constexpr uintptr_t CUserDB_Exit_Account_Request = 0x0C9460; // CUserDB::Exit_Account_Request (74,944 B /RTCs)
constexpr uintptr_t CUserDB_Exit_Account_Complete = 0x0C97A0; // CUserDB::Exit_Account_Complete

constexpr uintptr_t CGameObject_OnLoop              = 0x11FD00; // CGameObject::OnLoop
constexpr uintptr_t CGameObject_SendMsg_RealFixPos  = 0x120050; // CGameObject::SendMsg_RealFixPosition
constexpr uintptr_t CGameObject_UpdateSecList       = 0x120430; // CGameObject::UpdateSecList
constexpr uintptr_t CGameObject_CircleReport_4      = 0x120C50; // CGameObject::CircleReport(pbyType, szMsg, nMsgSize, bToOne)
constexpr uintptr_t CGameObject_CircleReport_5      = 0x120F90; // CGameObject::CircleReport(pbyType, szMsg, nMsgSize, dwPassObjSerial, bToOne)
constexpr uintptr_t CGameObject_CalcCirclePlayerNum = 0x1212E0; // CGameObject::CalcCirclePlayerNum(int nRange)
constexpr uintptr_t CGameObject_ResetCirclePlayer   = 0x1218E0; // CGameObject::_ResetCirclePlayer
constexpr uintptr_t CGameObject_GetUseSectorRange   = 0x050B30; // CGameObject::GetUseSectorRange
constexpr uintptr_t GetLoopTime                     = 0x04CF00; // GetLoopTime()

constexpr uintptr_t CMapData_OnLoop            = 0x125330; // CMapData::OnLoop
constexpr uintptr_t CMapData_GetRectInRadius   = 0x128200; // CMapData::GetRectInRadius
constexpr uintptr_t CMapData_UpdateSecterList  = 0x128A00; // CMapData::UpdateSecterList
constexpr uintptr_t CMapData_EnterMap          = 0x128B50; // CMapData::EnterMap
constexpr uintptr_t CMapData_ExitMap           = 0x128CE0; // CMapData::ExitMap
constexpr uintptr_t CMapData_GetSectorListPlayer = 0x1286F0; // CMapData::GetSectorListPlayer
constexpr uintptr_t CMapOperation_OnLoop       = 0x137760; // CMapOperation::OnLoop

constexpr uintptr_t CHolyKeeper_SearchAttackTarget = 0x0E6910; // CHolyKeeper::SearchAttackTarget (40,768 B /RTCs)
constexpr uintptr_t CHolyKeeper_GetAttackPivot     = 0x0E67E0; // CHolyKeeper::GetAttackPivot
constexpr uintptr_t AutominePersonal_IsInstalled   = 0x0975F0; // AutominePersonal::is_installed
constexpr uintptr_t MiningTicket_GetLastCriTicket  = 0x094460; // MiningTicket::GetLastCriTicket
constexpr uintptr_t CHolyStoneSystem_AuthTicket    = 0x1F6040; // CHolyStoneSystem::AuthMiningTicket
constexpr uintptr_t CPlayerDB_GetRaceCode          = 0x00F650; // CPlayerDB::GetRaceCode
constexpr uintptr_t CMainThread_IsReleaseMode      = 0x005E50; // CMainThread::IsReleaseServiceMode
constexpr uintptr_t CCharacter_GetStealth          = 0x11BD30; // CCharacter::GetStealth
constexpr uintptr_t CExtDummy_IsInBBox             = 0x423ED0; // CExtDummy::IsInBBox

constexpr uintptr_t CPostSystemManager_Loop    = 0x28D570; // CPostSystemManager::Loop (6,832 B /RTCs)
constexpr uintptr_t CMyTimer_CountingTimer     = 0x395680; // CMyTimer::CountingTimer
constexpr uintptr_t OnLoop_GuildSystem         = 0x1D9030; // OnLoop_GuildSystem(bool bChangeDay)
constexpr uintptr_t CGuild_IsFill              = 0x1D4910; // CGuild::IsFill
constexpr uintptr_t CGuild_Loop                = 0x1D3910; // CGuild::Loop
constexpr uintptr_t CPlayer_SendMsg_OtherShapeAll  = 0x098D70; // CPlayer::SendMsg_OtherShapeAll
constexpr uintptr_t CPlayer_SendMsg_OtherShapePart = 0x098E50; // CPlayer::SendMsg_OtherShapePart

constexpr uintptr_t CMainThread_RuleThread     = 0x183140; // CMainThread::RuleThread
constexpr uintptr_t CMainThread_DQSThread      = 0x183220; // CMainThread::DQSThread
constexpr uintptr_t CMainThread_OnDQSRun       = 0x183330; // CMainThread::OnDQSRun
constexpr uintptr_t CMainThread_PushDQSData    = 0x189680; // CMainThread::PushDQSData
constexpr uintptr_t CMainThread_PingToAccount  = 0x18CFE0; // CMainThread::PingToAccount

constexpr uintptr_t CNetProcess_SetProcess     = 0x3C7DF0; // CNetProcess::SetProcess
constexpr uintptr_t CNetProcess_NetEventThread = 0x3C9D20; // CNetProcess::NetEventThread
constexpr uintptr_t CNetProcess_RecvThread     = 0x3C9F60; // CNetProcess::RecvThread
constexpr uintptr_t CNetProcess_PopRecvMsg     = 0x3CA2A0; // CNetProcess::_PopRecvMsg
constexpr uintptr_t SendThread                 = 0x3CA8F0; // CNetProcess::SendThread
constexpr uintptr_t SendLoop                   = 0x3CAA80; // CNetProcess::_SendLoop
constexpr uintptr_t CNetProcess_LoadSendMsg    = 0x3CACB0; // CNetProcess::LoadSendMsg
constexpr uintptr_t CNetProcess_CheckSend      = 0x3CB6A0; // CNetProcess::_CheckSend
constexpr uintptr_t CNetProcess_PushCloseNode  = 0x3CBBD0; // CNetProcess::PushCloseNode
constexpr uintptr_t CNetProcess_Receipt        = 0x3CBD70; // CNetProcess::_Receipt
constexpr uintptr_t CNetProcess_InternalPkt    = 0x3CC040; // CNetProcess::_InternalPacketProcess
constexpr uintptr_t CNetProcess_CheckWaitKey   = 0x3CC370; // CNetProcess::_CheckWaitKey
constexpr uintptr_t CNetProcess_ForceCloseLoop = 0x3CC490; // CNetProcess::_ForceCloseLoop
constexpr uintptr_t CNetProcess_ResponSH       = 0x3CC5E0; // CNetProcess::_ResponSpeedHack
constexpr uintptr_t CNetProcess_CheckSHDelay   = 0x3CC770; // CNetProcess::_CkeckSpeedHackDeley
constexpr uintptr_t CNetProcess_CheckKeyDelay  = 0x3CC920; // CNetProcess::_CkeckKeyCertifyDeley
constexpr uintptr_t CNetProcess_CheckRecvBreak = 0x3CCA60; // CNetProcess::_CkeckRecvBreak
constexpr uintptr_t CNetProcess_CompleteAsync  = 0x3CB5E0; // CNetProcess::CompleteAnsyncConnect
constexpr uintptr_t NET_BUFFER_AddPopPos       = 0x3CD9D0; // _NET_BUFFER::AddPopPos
constexpr uintptr_t NET_BUFFER_GetPopPoint     = 0x3CDA80; // _NET_BUFFER::GetPopPoint
constexpr uintptr_t NET_BUFFER_Init            = 0x3CD610; // _NET_BUFFER::Init
constexpr uintptr_t CNetIndexList_Size         = 0x005E70; // CNetIndexList::size
constexpr uintptr_t CNetIndexList_PushBack     = 0x04E350; // CNetIndexList::PushNode_Back
constexpr uintptr_t CNetSocket_OnLoop          = 0x3CE690; // CNetSocket::OnLoop
constexpr uintptr_t CNetSocket_Accept_Server   = 0x3CE790; // CNetSocket::Accept_Server
constexpr uintptr_t CNetSocket_Accept_Client   = 0x3CEB30; // CNetSocket::Accept_Client
constexpr uintptr_t CNetSocket_Send            = 0x3CEE50; // CNetSocket::Send
constexpr uintptr_t NetFrameRate_CalcFrameRate = 0x3CDCE0; // CNetFrameRate::CalcFrameRate
constexpr uintptr_t CNetCriticalSection_Ctor   = 0x047FC0; // CNetCriticalSection::CNetCriticalSection
constexpr uintptr_t CMyCriticalSection_Ctor    = 0x3957D0; // CMyCriticalSection::CMyCriticalSection

// --- Full 5-Function BSP / LOS / Pathfinding Suite RVAs ---
constexpr uintptr_t CLevel_GetFirstYpos          = 0x425910; // CLevel::GetFirstYpos
constexpr uintptr_t CLevel_GetNextYposForServer  = 0x425D70; // CLevel::GetNextYposForServer
constexpr uintptr_t CLevel_GetNextYposForServerFar = 0x426920; // CLevel::GetNextYposForServerFar
constexpr uintptr_t CBsp_GetFirstYpos            = 0x42A440; // CBsp::GetFirstYpos
constexpr uintptr_t CBsp_CanYouGoThere           = 0x42C3A0; // CBsp::CanYouGoThere
constexpr uintptr_t CBsp_GetPathFind             = 0x453030; // CBsp::GetPathFind

// --- Verified Global Variables (from ZoneServer PE / ASM) ---
constexpr uintptr_t g_Player_s_nLiveNum = 0x84C030;   // int CPlayer::s_nLiveNum
constexpr uintptr_t g_Network           = 0xE3BD50;   // CNetworkEX g_Network
constexpr uintptr_t g_UserDB            = 0xEA4108;   // CUserDB* g_UserDB
constexpr uintptr_t g_Guild             = 0xEA4160;   // CGuild* g_Guild
constexpr uintptr_t g_HolySys           = 0x41CDB870; // CHolyStoneSystem g_HolySys

// --- Verified Struct Strides & Field Offsets ---
constexpr size_t MAX_PLAYER_SLOTS              = 2532;     // 0x9E4
constexpr size_t MAX_GUILD_SLOTS               = 500;      // 0x1F4
constexpr size_t SIZEOF_CUSERDB                = 0x139D8;  // 80,344 bytes
constexpr size_t SIZEOF_CPLAYER                = 0xC6E0;   // 50,912 bytes
constexpr size_t SIZEOF_CGUILD                 = 0x1DD8;   // 7,640 bytes
constexpr size_t OFF_CUSERDB_SERIAL            = 0x84;     // m_dwSerial (DWORD, -1 = inactive)
constexpr size_t OFF_CUSERDB_BACTIVE           = 0x13618;  // m_bActive (bool)
constexpr size_t OFF_CUSERDB_BFIELD            = 0x13619;  // m_bField (bool)
constexpr size_t OFF_CUSERDB_DBWAIT            = 0x1361B;  // m_bDBWaitState (bool, verified in UpdateContUserSave)
constexpr size_t OFF_CUSERDB_DATAUPDATE        = 0x13660;  // m_bDataUpdate
constexpr size_t OFF_CUSERDB_TERMCONTSAVETIME  = 0x13664;  // m_dwTermContSaveTime
constexpr size_t OFF_CUSERDB_LASTCONTSAVETIME  = 0x13668;  // m_dwLastContSaveTime
constexpr size_t OFF_NET_TP_SEND_BUF_SIZE      = 0x1C;     // _NET_TYPE_PARAM::m_dwSendBufferSize
constexpr size_t OFF_NET_TP_SEND_SAFE_SIZE     = 0x28;     // _NET_TYPE_PARAM::m_dwSendSafeSize
constexpr size_t OFF_NET_TP_PROCESS_MSG_LOOP   = 0x60;     // _NET_TYPE_PARAM::m_dwProcessMsgNumPerLoop
constexpr size_t OFF_CLOGFILE_FILENAME         = 0x00;     // CLogFile::m_szFileName[128]
constexpr size_t OFF_CLOGFILE_LOGCOUNT         = 0x80;     // CLogFile::m_dwLogCount
constexpr size_t OFF_CLOGFILE_WRITEABLE        = 0x84;     // CLogFile::m_bWriteAble
constexpr size_t OFF_CLOGFILE_ADDCOUNT         = 0xB0;     // CLogFile::m_bAddCount
constexpr size_t OFF_CLOGFILE_DATE             = 0xB1;     // CLogFile::m_bDate
constexpr size_t OFF_CLOGFILE_TRACE            = 0xB2;     // CLogFile::m_bTrace
constexpr size_t OFF_CLOGFILE_INIT             = 0xB3;     // CLogFile::m_bInit
constexpr size_t OFF_CMAIN_PWORLDDB            = 0x8F6B0;  // CMainThread::m_pWorldDB
constexpr size_t OFF_CMAIN_LISTDQSDATA         = 0x388EA590; // CMainThread::m_listDQSData
constexpr size_t OFF_CMAIN_BDQSTHREAD          = 0x388EAD5D; // CMainThread::m_bDQSThread

constexpr uintptr_t Patch_PassiveSpecialization = 0x639EB;
constexpr uintptr_t Patch_SkillTierLimit = 0x6F310;
constexpr uintptr_t nMPL = 0x833658;
constexpr uintptr_t nSpMPL = 0x833668;

constexpr uintptr_t pc_ForceRequest_MasteryJump =
    0x67ECF; // JNZ after IsSFUsableSFMastery
constexpr uintptr_t skill_process_MasteryJump =
    0x6A07C; // JNZ after IsSFUsableSFMastery

// --- Cooldown Decoupler RVAs ---
constexpr uintptr_t IsDelay = 0x5EE70;  // _ATTACK_DELAY_CHECKER::IsDelay
constexpr uintptr_t SetDelay = 0x5EA80; // _ATTACK_DELAY_CHECKER::SetDelay

// --- Dynamic Decoupler Offsets ---
constexpr uintptr_t g_Main_Table_Offset = 0x30340;
constexpr uintptr_t FLD_Lv_Offset = 0x150;

// ---------------------------------------------------------
// War Simulation Bots RVAs (Verified x64)
// ---------------------------------------------------------
constexpr uintptr_t MainThread_OnRun    = 0x1897E0; // CMainThread::OnRun
constexpr uintptr_t OtherShapeRequest   = 0x1605D0; // CNetworkEX::OtherShapeRequest
constexpr uintptr_t ProcessCheatCommand = 0x20DB80; // ProcessCheatCommand(CPlayer*, char*)
constexpr uintptr_t pc_AllUserMsgInform = 0x18A940; // CMainThread::pc_AllUserMsgInform
constexpr uintptr_t g_MapOper           = 0xE09EB0; // CMapOperation g_MapOper
constexpr uintptr_t MapOper_GetMapIdx   = 0x1381E0; // CMapOperation::GetMap(CMapData*)
constexpr uintptr_t MapData_IsMapIn     = 0x128960; // CMapData::IsMapIn(float* fPos)

// ---------------------------------------------------------
// BuffExtension RVAs (Verified x64 ZoneServer 4.15)
// ---------------------------------------------------------
constexpr uintptr_t RemoveAllContinousEffectGroup = 0x11B4F0; // CCharacter::RemoveAllContinousEffectGroup
constexpr uintptr_t SFCont_Add                    = 0x2AE10;  // CPlayer::SFCont_Add
constexpr uintptr_t SFCont_Del                    = 0x2B0B0;  // CPlayer::SFCont_Del
constexpr uintptr_t SetEff_Plus_All               = 0x4EA30;  // _effect_parameter::SetEff_Plus (float)
constexpr uintptr_t SetEff_Rate_All               = 0x4EA00;  // _effect_parameter::SetEff_Rate (float)
constexpr uintptr_t SendMsg_DelEffect             = 0xA44B0;  // CPlayer::SendMsg_DelEffect [17,11]
constexpr uintptr_t UserDB_Update_SFContInsert    = 0xD0DF0;  // CUserDB::Update_SFContInsert
constexpr uintptr_t UserDB_Update_SFContDelete    = 0xD0E90;  // CUserDB::Update_SFContDelete
constexpr uintptr_t UserDB_Update_SFContUpdate    = 0xD0F20;  // CUserDB::Update_SFContUpdate
constexpr uintptr_t Character_Destroy             = 0x119700; // CCharacter::Destroy
constexpr uintptr_t Character_UpdateSFCont        = 0x11B800; // CCharacter::UpdateSFCont

// ---------------------------------------------------------
// NpcBuffer RVAs (Verified x64 ZoneServer 4.15)
// ---------------------------------------------------------
constexpr uintptr_t g_StoreList                   = 0x3A95AA38; // CItemStore* g_StoreList
constexpr uintptr_t g_StoreListNum                = 0x3A95AA30; // int g_StoreListNum
constexpr uintptr_t Player_AlterDalant            = 0x35B20;    // CPlayer::AlterDalant
constexpr uintptr_t Player_AlterGold              = 0x35BE0;    // CPlayer::AlterGold
constexpr uintptr_t Player_SendMsg_AlterMoney     = 0x99BA0;    // CPlayer::SendMsg_AlterMoneyInform

// ---------------------------------------------------------
// AutoReconnect RVAs (Verified x64 ZoneServer 4.15)
// ---------------------------------------------------------
constexpr uintptr_t MainThread_pc_NewPosStart     = 0x18B2A0; // CMainThread::pc_NewPosStart
constexpr uintptr_t MainThread_pc_MoveoutUser     = 0x18B5D0; // CMainThread::pc_MoveoutUser
} // namespace RVA

// Byte/Size Constants
namespace Const {
constexpr uintptr_t ExeSize = 0x4000000; // 64MB Range Check
}

// Struct Offsets (Member Variables)
namespace Offset {
constexpr uintptr_t GMFlag = 0x751;     // CPlayer::m_bOper
constexpr uintptr_t UserGrade = 0x754;  // CPlayer::m_byUserDgr
constexpr uintptr_t AnimusPtr = 0xBE08; // CPlayer::m_pRecalledAnimusChar
} // namespace Offset
