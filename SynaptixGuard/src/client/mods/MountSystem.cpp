#include "core/Globals.h"
#include "mods/MountSystem.h"
#include "mods/ItemFormat455Bridge.h"
#include "mods/ItemLock.h"
#include "protocol/MountItem455.h"
#include "protocol/MountSystemProtocol.h"
#include "core/Logger.h"
#include "core/SafeRead.h"
#include "MinHook.h"
#include "addresses/Logic.h"
#include "addresses/UI.h"
#include "addresses/Window.h"
#include <cstdio>
#include <cmath>
#include <cstdlib>
#include <cstring>
#include <set>
#include <vector>
#include <algorithm>
#include <intrin.h>
#include <windows.h>
#include <mmsystem.h>
#pragma comment(lib, "winmm.lib")

namespace Mods
{

static inline void MountNoLog(const char*, ...) {}

static MountSystemProtocol::State g_pendingMountState{};
static bool g_hasPendingMountState = false;
static MountSystemProtocol::State g_appliedMountState{};
static bool g_hasAppliedMountState = false;
static bool g_mountBaseDownloadReady = false;
static bool g_mountWorldReady = false;
static bool g_mountRestoreWaitLogged = false;
static uint16_t g_pendingMountLinkBoard[50]{};
static bool g_hasPendingMountLinkBoard = false;
static void ApplyPendingMountState();
static void ApplyPendingMountLinks();
static void ResetClientMountSessionState();
static void ArmMountRelogProbe();
static char TraceMountZoneDispatch(void *, const unsigned char *, const unsigned char *);
typedef char(__thiscall *MountZoneDispatch)(void*, const unsigned char*, const unsigned char*);
static MountZoneDispatch g_originalMountZoneDispatch = nullptr;
typedef bool(__thiscall *MountExtensionDispatch)(void*, int, const unsigned char*, const unsigned char*);
static MountExtensionDispatch g_originalMountExtensionDispatch = nullptr;

static char __fastcall MountZoneDispatchHook(void* self, void*, const unsigned char* header,
                                           const unsigned char* body)
{
    if (header && header[2] == 3 && header[3] == 4) {
        ResetClientMountSessionState();
        g_mountBaseDownloadReady = false;
        g_mountWorldReady = false;
        g_hasAppliedMountState = false;
        g_hasPendingMountState = false; // The native base download replaces the equipment board.
        char result = g_originalMountZoneDispatch(self, header, body);
        g_mountBaseDownloadReady = body && body[0] == 0;
        return result;
    }
    if (header && header[2] == 3 && header[3] == 45) {
        uint16_t size = 0;
        memcpy(&size, header, 2);
        if (body && size >= 4 + sizeof(g_pendingMountLinkBoard)) {
            memcpy(g_pendingMountLinkBoard, body, sizeof(g_pendingMountLinkBoard));
            g_hasPendingMountLinkBoard = true;
        }
        char result = g_originalMountZoneDispatch(self, header, body);
        ApplyPendingMountLinks();
        return result;
    }
    if (header && header[2] == 3 && header[3] == 2) {
        // sub_55E730 completes player/map initialization for success0/9.
        // Restore only after it returns, in the native packet-update phase.
        g_mountWorldReady = false;
        char result = g_originalMountZoneDispatch(self, header, body);
        g_mountWorldReady = body && (body[0] == 0 || body[0] == 9);
        if (g_mountWorldReady) {
            MountNoLog("[MountSystem] Native world entry completed; applying pending slot state.");
            ApplyPendingMountState();
            ArmMountRelogProbe();
        }
        return result;
    }
    if (header && header[2] == (MountSystemProtocol::StateMessage & 255)
        && header[3] == (MountSystemProtocol::StateMessage >> 8))
    {
        uint16_t size;
        memcpy(&size, header, 2);
        if (body && size == sizeof(MountSystemProtocol::State) + 4)
        {
            if (g_hasAppliedMountState && memcmp(&g_appliedMountState, body, sizeof(g_appliedMountState)) == 0)
                return 1;
            memcpy(&g_pendingMountState, body, sizeof(g_pendingMountState));
            g_hasPendingMountState = true;
            g_mountRestoreWaitLogged = false;
            MountNoLog("[MountSystem] Slot state received: character=%u zone=%u equipped=%u item=%u serial=%u",
                g_pendingMountState.characterSerial, g_pendingMountState.zoneIndex,
                g_pendingMountState.equipped, g_pendingMountState.itemIndex, g_pendingMountState.itemSerial);
            ApplyPendingMountState(); // Late snapshots use the same native update phase.
        }
        return 1; // Never dispatch this extension to an unmodified native handler.
    }
    return TraceMountZoneDispatch(self, header, body);
}

// sub_897B40 routes types >100 to sub_896FE0 after native packet assembly
// and decryption. They never reach CNetworkMgr::AnalysisZoneServerPacket.
static bool __fastcall MountExtensionDispatchHook(void* self, void*, int socketIndex,
                                                 const unsigned char* header, const unsigned char* body)
{
    if (header && header[2] == (MountSystemProtocol::StateMessage & 255)
        && header[3] == (MountSystemProtocol::StateMessage >> 8))
        return MountZoneDispatchHook(self, nullptr, header, body) != 0;
    return g_originalMountExtensionDispatch(self, socketIndex, header, body);
}

// ─────────────────────────────────────────────────────────────────────────────
// Native Engine Function Typedefs (Verified line-by-line from RF_Online_415.bin.c)
// ─────────────────────────────────────────────────────────────────────────────

// Widget lifecycle (CGUIItem: 0x444 bytes, CGUIObjectEx: 0x58 bytes)
typedef void *(__thiscall *t_CGUIItem_ctor)(void *thisPtr);
typedef void(__thiscall *t_CGUIItem_dtor)(void *thisPtr);
typedef void *(__thiscall *t_CGUIObjectEx_ctor)(void *thisPtr);
typedef void(__thiscall *t_CGUIObjectEx_dtor)(void *thisPtr);

static t_CGUIItem_ctor fn_CGUIItem_ctor = (t_CGUIItem_ctor)0x005F4370;
static t_CGUIItem_dtor fn_CGUIItem_dtor = (t_CGUIItem_dtor)0x005F45D0;
static t_CGUIObjectEx_ctor fn_CGUIObjectEx_ctor = (t_CGUIObjectEx_ctor)0x005FEE40;
static t_CGUIObjectEx_dtor fn_CGUIObjectEx_dtor = (t_CGUIObjectEx_dtor)0x005FEF50;

// Exact helpers used by sub_648680 .. sub_649F00 in RF_Online_415.bin.c (lines 439927-440610)
typedef int(__thiscall *t_sub_5E8850)(void *obj, int mouseObs);
typedef unsigned short *(__thiscall *t_sub_50EE90)(void *thisPtr);
typedef int(__cdecl *t_sub_74CE50)(int objEx, int size, char bActive);
typedef int(__cdecl *t_sub_74CDD0)(int objEx, int size, char bType);
typedef int(__cdecl *t_sub_74CED0)(int objEx, int size, char bType);
typedef int(__thiscall *t_sub_5FF280)(void *thisPtr);
typedef int(__thiscall *t_sub_5F46B0)(void *thisPtr, int desc);
typedef int(__thiscall *t_sub_524100)(int thisPtr, int icon);
typedef int(__thiscall *t_sub_5F47A0)(void *thisPtr, char flag);
typedef char *(__thiscall *t_sub_5E9B50)(void *thisPtr);
typedef unsigned int(__thiscall *t_sub_47CD30)(void *thisPtr, unsigned char alpha);
typedef int *(__thiscall *t_sub_5F5590)(void *thisPtr);
typedef unsigned char(__thiscall *t_sub_47AF80)(void *thisPtr, unsigned char slot);
typedef int(__thiscall *t_sub_634100)(void *thisPtr, unsigned int msg, int param);
typedef int(__thiscall *t_sub_553E80)(void *thisPtr, int idx);
typedef unsigned char(__thiscall *t_sub_504A20)(void *thisPtr);
typedef int(__thiscall *t_sub_6333D0)(void *thisPtr, int a2);
typedef unsigned char(__thiscall *t_sub_40AEE0)(void *thisPtr);
typedef int(__thiscall *t_sub_40AF40)(void *thisPtr, int a2);
typedef void *(__cdecl *t_sub_4F1830)();
typedef unsigned char(__thiscall *t_sub_52C090)(void *thisPtr);
typedef char *(__thiscall *t_sub_4F9990)(void *thisPtr);
typedef void *(__thiscall *t_sub_6397B0)(void *thisPtr, char a2, unsigned char a3, char a4, int a5);
typedef int(__thiscall *t_sub_6340B0)(void *thisPtr, unsigned int msg, void *lparam);
typedef int(__cdecl *t_sub_749280)();
typedef unsigned char(__cdecl *t_sub_648360)(void *a1);
typedef unsigned char(__cdecl *t_sub_5F63D0)(void *pDesc);
typedef unsigned char(__cdecl *t_sub_5F63F0)(void *pDesc);
typedef int(__thiscall *t_sub_6014C0)(int thisPtr);
typedef int(__thiscall *t_sub_601590)(int thisPtr, unsigned char a2, unsigned char a3);
typedef int(__thiscall *t_sub_5F4AF0)(void *thisPtr, float a2);
typedef int(__cdecl *t_sub_7477F0)(unsigned int cellIdx, unsigned int pageIdx, int iconSize, int outStruct);

static t_sub_5E8850 fn_sub_5E8850 = (t_sub_5E8850)0x005E8850;
static t_sub_50EE90 fn_sub_50EE90 = (t_sub_50EE90)0x0050EE90;
static t_sub_74CE50 fn_sub_74CE50 = (t_sub_74CE50)0x0074CE50;
static t_sub_74CDD0 fn_sub_74CDD0 = (t_sub_74CDD0)0x0074CDD0;
static t_sub_74CED0 fn_sub_74CED0 = (t_sub_74CED0)0x0074CED0;
static t_sub_5FF280 fn_sub_5FF280 = (t_sub_5FF280)0x005FF280;
static t_sub_5F46B0 fn_sub_5F46B0 = (t_sub_5F46B0)0x005F46B0;
static t_sub_524100 fn_sub_524100 = (t_sub_524100)0x00524100;
static t_sub_5F47A0 fn_sub_5F47A0 = (t_sub_5F47A0)0x005F47A0;
static t_sub_5E9B50 fn_sub_5E9B50 = (t_sub_5E9B50)0x005E9B50;
static t_sub_47CD30 fn_sub_47CD30 = (t_sub_47CD30)0x0047CD30;
static t_sub_5F5590 fn_sub_5F5590 = (t_sub_5F5590)0x005F5590;
static t_sub_47AF80 fn_sub_47AF80 = (t_sub_47AF80)0x0047AF80;
static t_sub_634100 fn_sub_634100 = (t_sub_634100)0x00634100;
static t_sub_553E80 fn_sub_553E80 = (t_sub_553E80)0x00553E80;
static t_sub_504A20 fn_sub_504A20 = (t_sub_504A20)0x00504A20;
static t_sub_6333D0 fn_sub_6333D0 = (t_sub_6333D0)0x006333D0;
static t_sub_40AEE0 fn_sub_40AEE0 = (t_sub_40AEE0)0x0040AEE0;
static t_sub_40AF40 fn_sub_40AF40 = (t_sub_40AF40)0x0040AF40;
static t_sub_4F1830 fn_sub_4F1830 = (t_sub_4F1830)0x004F1830;
static t_sub_52C090 fn_sub_52C090 = (t_sub_52C090)0x0052C090;
static t_sub_4F9990 fn_sub_4F9990 = (t_sub_4F9990)0x004F9990;
static t_sub_6397B0 fn_sub_6397B0 = (t_sub_6397B0)0x006397B0;
static t_sub_6340B0 fn_sub_6340B0 = (t_sub_6340B0)0x006340B0;
static t_sub_749280 fn_sub_749280 = (t_sub_749280)0x00749280;
static t_sub_648360 fn_sub_648360 = (t_sub_648360)0x00648360;
static t_sub_5F63D0 fn_sub_5F63D0 = (t_sub_5F63D0)0x005F63D0;
static t_sub_5F63F0 fn_sub_5F63F0 = (t_sub_5F63F0)0x005F63F0;
static t_sub_6014C0 fn_sub_6014C0 = (t_sub_6014C0)0x006014C0;
static t_sub_601590 fn_sub_601590 = (t_sub_601590)0x00601590;
static t_sub_5F4AF0 fn_sub_5F4AF0 = (t_sub_5F4AF0)0x005F4AF0;
static t_sub_7477F0 fn_sub_7477F0 = (t_sub_7477F0)0x007477F0;

// Item & Board Inspection Helpers
typedef void *(__cdecl *t_sub_41EEF0)(void *pBoardObj);
typedef unsigned char(__thiscall *t_sub_40FE40)(void *pCItem);
typedef uintptr_t(__thiscall *t_sub_404B70)(void *pCItem);
typedef int(__thiscall *t_sub_40A8E0)(void *pCItem);
typedef void *(__thiscall *t_sub_4F8FA0)(void *pBoardMgr, unsigned char byBoardNo);
typedef void *(__thiscall *t_sub_4F99B0)(void *pBoardMgr);
typedef unsigned char(__thiscall *t_sub_471970)(void *pBoardMgr);
typedef unsigned char(__thiscall *t_sub_471B00)(void *pBoardMgr);
typedef int(__thiscall *t_sub_4F95F0)(int pBoardMgr, unsigned char srcBoard, unsigned char srcPack,
                                      unsigned char srcSlot, unsigned char bMove, unsigned char dstBoard,
                                      unsigned char dstPack, unsigned char dstSlot);
typedef void *(__thiscall *t_sub_47B850)(void *pInvenBoard, unsigned char pack, unsigned char slot);
typedef int(__thiscall *t_sub_471DC0)(void *pGameMode);
typedef unsigned char(__thiscall *t_sub_41C090)(void *pAvatar, void *pCItem, int bShowMsg);
typedef unsigned char(__thiscall *t_sub_41D660)(void *pAvatar, void *pCItem);
typedef unsigned char(__thiscall *t_sub_4BCA90)(void *pBoard1B, int pCItem);
typedef char *(__thiscall *t_sub_5DE430)(void *pMsgTbl, unsigned int msgId);
typedef void(__cdecl *t_sub_5C1760)(const char *msg);
typedef int(__thiscall *t_sub_564CE0)(void *pNetItem, unsigned short wSerial);

static t_sub_41EEF0 fn_sub_41EEF0 = (t_sub_41EEF0)0x0041EEF0;
static t_sub_40FE40 fn_sub_40FE40 = (t_sub_40FE40)0x0040FE40;
static t_sub_404B70 fn_sub_404B70 = (t_sub_404B70)0x00404B70;
static t_sub_40A8E0 fn_sub_40A8E0 = (t_sub_40A8E0)0x0040A8E0;
static t_sub_4F8FA0 fn_sub_4F8FA0 = (t_sub_4F8FA0)0x004F8FA0;
static t_sub_4F99B0 fn_sub_4F99B0 = (t_sub_4F99B0)0x004F99B0;
static t_sub_471970 fn_sub_471970 = (t_sub_471970)0x00471970;
static t_sub_471B00 fn_sub_471B00 = (t_sub_471B00)0x00471B00;
static t_sub_4F95F0 fn_sub_4F95F0 = (t_sub_4F95F0)0x004F95F0;
static t_sub_47B850 fn_sub_47B850 = (t_sub_47B850)0x0047B850;
static t_sub_471DC0 fn_sub_471DC0 = (t_sub_471DC0)0x00471DC0;
static t_sub_41C090 fn_sub_41C090 = (t_sub_41C090)0x0041C090;
static t_sub_41D660 fn_sub_41D660 = (t_sub_41D660)0x0041D660;
static t_sub_4BCA90 fn_sub_4BCA90 = (t_sub_4BCA90)0x004BCA90;
static t_sub_5DE430 fn_sub_5DE430 = (t_sub_5DE430)0x005DE430;
static t_sub_5C1760 fn_sub_5C1760 = (t_sub_5C1760)0x005C1760;
static t_sub_564CE0 fn_sub_564CE0 = (t_sub_564CE0)0x00564CE0;

// Phase 5 & 6 Native Helpers (Skill UI, Stats, 3D CEquipObject & Animation)
typedef char(__stdcall *t_sub_41DA00)(char a1, int a2, char *a3);
typedef unsigned char(__thiscall *t_sub_4F6D70)(void *pBoard, unsigned char pack);
typedef void *(__thiscall *t_sub_4F6650)(void *pBoard, unsigned char pack, unsigned char cell);
typedef void *(__cdecl *t_sub_41EF20)(void *pBoardObj);
typedef void *(__thiscall *t_sub_48CF80)(void *pSFObj);
typedef int(__thiscall *t_sub_6922D0)(void *pSFGuiItem);
typedef BOOL(__thiscall *t_sub_450B00)(void *pPlayer, char part);
typedef int(__thiscall *t_sub_466E60)(void *pSFObj, unsigned char state);
typedef float *(__thiscall *t_sub_418C70)(void *pAvatar);
typedef void(__thiscall *t_sub_4461F0)(float *pStat, void *pCItem, int bAdd);
typedef void *(__thiscall *t_sub_46FDA0)(void *thisPtr);
typedef void(__thiscall *t_sub_402780)(void *thisPtr);
typedef int(__thiscall *t_sub_46F5B0)(void *thisPtr, int a2);
typedef void(__thiscall *t_sub_46F8E0)(void *thisPtr);
typedef void *(__thiscall *t_sub_46E4C0)(void *thisPtr);
typedef void *(__thiscall *t_sub_5DC080)(void *thisPtr, unsigned int a2, unsigned int a3);
typedef int(__stdcall *t_sub_919E80)(int a1, int a2);
typedef int(__thiscall *t_sub_479200)(void *thisPtr, unsigned char a2, unsigned char a3, int a4);
typedef int(__thiscall *t_sub_4793F0)(void *thisPtr, unsigned char a2, unsigned char a3, int a4);
typedef int(__thiscall *t_sub_408510)(void *pBoardObj);
typedef int(__thiscall *t_sub_4723C0)(void *thisPtr);
typedef BOOL(__thiscall *t_sub_46F8B0)(void *pPlayer, unsigned int dwCharSerial);
typedef void(__thiscall *t_sub_4432C0)(void *pPlayer, unsigned short wCode, unsigned char a3, int a4);
typedef int(__thiscall *t_sub_4422E0)(void *thisPtr, int part, void *mesh, int init);
typedef void(__thiscall *t_sub_91A3B0)(void *thisPtr, int mesh);
typedef int(__thiscall *t_sub_455EC0)(void **thisPtr, unsigned int a2, int a3);

static t_sub_41DA00 fn_sub_41DA00 = (t_sub_41DA00)0x0041DA00;
static t_sub_4F6D70 fn_sub_4F6D70 = (t_sub_4F6D70)0x004F6D70;
static t_sub_4F6650 fn_sub_4F6650 = (t_sub_4F6650)0x004F6650;
static t_sub_41EF20 fn_sub_41EF20 = (t_sub_41EF20)0x0041EF20;
static t_sub_48CF80 fn_sub_48CF80 = (t_sub_48CF80)0x0048CF80;
static t_sub_6922D0 fn_sub_6922D0 = (t_sub_6922D0)0x006922D0;
static t_sub_450B00 fn_sub_450B00 = (t_sub_450B00)0x00450B00;
static t_sub_466E60 fn_sub_466E60 = (t_sub_466E60)0x00466E60;
static t_sub_418C70 fn_sub_418C70 = (t_sub_418C70)0x00418C70;
static t_sub_4461F0 fn_sub_4461F0 = (t_sub_4461F0)0x004461F0;
static t_sub_46FDA0 fn_sub_46FDA0 = (t_sub_46FDA0)0x0046FDA0;
static t_sub_402780 fn_sub_402780 = (t_sub_402780)0x00402780;
static t_sub_46F5B0 fn_sub_46F5B0 = (t_sub_46F5B0)0x0046F5B0;
static t_sub_46F8E0 fn_sub_46F8E0 = (t_sub_46F8E0)0x0046F8E0;
static t_sub_46E4C0 fn_sub_46E4C0 = (t_sub_46E4C0)0x0046E4C0;
static t_sub_5DC080 fn_sub_5DC080 = (t_sub_5DC080)0x005DC080;
static t_sub_919E80 fn_sub_919E80 = (t_sub_919E80)0x00919E80;
static t_sub_479200 fn_sub_479200 = (t_sub_479200)0x00479200;
static t_sub_4793F0 fn_sub_4793F0 = (t_sub_4793F0)0x004793F0;
static t_sub_408510 fn_sub_408510 = (t_sub_408510)0x00408510;
static t_sub_4723C0 fn_sub_4723C0 = (t_sub_4723C0)0x004723C0;
static t_sub_46F8B0 fn_sub_46F8B0 = (t_sub_46F8B0)0x0046F8B0;
static t_sub_4432C0 fn_sub_4432C0 = (t_sub_4432C0)0x004432C0;
static t_sub_4422E0 fn_sub_4422E0 = (t_sub_4422E0)0x004422E0;
static t_sub_91A3B0 fn_sub_91A3B0 = (t_sub_91A3B0)0x0091A3B0;
static t_sub_455EC0 fn_sub_455EC0 = (t_sub_455EC0)0x00455EC0;

static std::set<int> s_mountIndices;

// ─────────────────────────────────────────────────────────────────────────────
// Mount Descriptor & Item Detection
// ─────────────────────────────────────────────────────────────────────────────
static bool IsMountDescriptor(unsigned int desc)
{
    if (desc == 0 || desc == 0xFFFFFFFF)
        return false;
    if (((desc >> 28) & 0xF) != 0)
        return false;
    unsigned int fixPart = (desc >> 20) & 0xFF;
    unsigned int group   = (desc >> 16) & 0xF;
    return (fixPart == 200) || (group == 8);
}

static bool IsMountItem(void *pObj)
{
    if (!pObj)
        return false;
    __try
    {
        if (SafeRead::IsBad(pObj, 4))
            return false;

        void *pCItem = nullptr;
        if (*(unsigned int *)pObj == 0x00A9D00C && !SafeRead::IsBad(pObj, 588))
        {
            pCItem = fn_sub_41EEF0(pObj);
        }
        if (!pCItem)
            pCItem = pObj;

        if (SafeRead::IsBad(pCItem, 100))
            return false;

        unsigned int embeddedDesc = *(unsigned int *)((char *)pCItem + 92);
        if (IsMountDescriptor(embeddedDesc))
            return true;

        unsigned char kind = fn_sub_40FE40(pCItem);
        uintptr_t row = fn_sub_404B70(pCItem);
        if (row && !SafeRead::IsBad((void *)row, 80))
        {
            unsigned int idx = *(unsigned int *)(row + 0);
            unsigned int clcode = *(unsigned int *)(row + 4);
            unsigned int model = *(unsigned int *)(row + 72);

            if (IsMountDescriptor(model))
                return true;

            if (ItemFormat455Bridge::IsMountByCodeOrIndex(clcode, idx))
                return true;

            if (kind == 3 || kind == 6) // Cloak kind in Item.edf
            {
                if ((clcode >> 16) == 0xC415 || (clcode >> 24) == 0xDC)
                    return true;
                if ((idx >= 2040 && idx <= 2069) || s_mountIndices.count((int)idx) > 0)
                    return true;
            }
        }
    }
    __except (EXCEPTION_EXECUTE_HANDLER)
    {
    }
    return false;
}

static void LoadMountEDFRecords()
{
    static bool s_loaded = false;
    if (s_loaded)
        return;
    s_loaded = true;

    for (int i = 2040; i <= 2069; ++i)
        s_mountIndices.insert(i);

    for (const auto &entry : ItemFormat455Bridge::CopyAllMounts())
        s_mountIndices.insert((int)entry.assignedCloakIndex);

    std::vector<unsigned char> payload;
    if (!Synaptix::Mount455::DecryptEdfFile("DataTable\\Item.edf", payload))
        return;

    const size_t payloadSize = payload.size();
    uint32_t nativeCloakCount = 0;
    size_t pos = 0;
    size_t blockIdx = 0;
    while (pos + 10 <= payloadSize)
    {
        unsigned short id_val = *(unsigned short *)(payload.data() + pos);
        unsigned int length = *(unsigned int *)(payload.data() + pos + 2);
        unsigned int own = *(unsigned int *)(payload.data() + pos + 6);
        if ((id_val >> 8) != 0xF1 || own != pos || pos + 10 + length > payloadSize)
            break;

        unsigned char tableId = (unsigned char)(id_val & 0xFF);
        size_t body = pos + 10;
        if (tableId == 8 && length >= 8)
        {
            unsigned int count = *(unsigned int *)(payload.data() + body);
            unsigned int rs = *(unsigned int *)(payload.data() + body + 4);
            nativeCloakCount = count;
            size_t rows_start = body + 8;
            for (unsigned int r = 0; r < count; ++r)
            {
                if (rows_start + (r + 1) * rs <= pos + 10 + length)
                {
                    unsigned char *r_data = payload.data() + rows_start + r * rs;
                    unsigned int clcode = *(unsigned int *)(r_data + 4);
                    unsigned int model = (rs >= 76) ? *(unsigned int *)(r_data + 72) : 0;
                    if ((clcode >> 16) == 0xC415 || (clcode >> 24) == 0xDC || IsMountDescriptor(model))
                    {
                        s_mountIndices.insert((int)r);
                    }
                }
            }
        }
        else if (blockIdx == 46 && length >= 8)
        {
            unsigned int count = *(unsigned int *)(payload.data() + body);
            unsigned int rs = *(unsigned int *)(payload.data() + body + 4);
            if (rs == Synaptix::Mount455::kMountItem455RowSize &&
                (uint64_t)count * rs + 8 == length)
            {
                for (unsigned int r = 0; r < count; ++r)
                    s_mountIndices.insert((int)(nativeCloakCount + r));
            }
        }
        pos = body + length;
        ++blockIdx;
    }
}

// ─────────────────────────────────────────────────────────────────────────────
// 1. Icon Routing Hook: sub_747400 -> item.spr Page 38
// ─────────────────────────────────────────────────────────────────────────────
typedef int(__cdecl *t_sub_747400)(unsigned int a1, unsigned int a2, int a3, int a4);
static t_sub_747400 orig_sub_747400 = nullptr;

static int __cdecl hk_sub_747400(unsigned int a1, unsigned int a2, int a3, int a4)
{
    if (IsMountDescriptor(a2))
    {
        return fn_sub_7477F0(a1, 38u, a3, a4);
    }
    return orig_sub_747400(a1, a2, a3, a4);
}

// ─────────────────────────────────────────────────────────────────────────────
// 2. Level B Heap Child Widgets for CGUIEquipWindow Slot 15 (16th Slot)
// ─────────────────────────────────────────────────────────────────────────────
struct MountSlot15Widgets
{
    char *win = nullptr;
    char *item = nullptr;        // 0x444 (1092) bytes, CGUIItem
    char *placeholder = nullptr; // 0x58 (88) bytes, CGUIObjectEx
    char *frame = nullptr;       // 0x58 (88) bytes, CGUIObjectEx
    char *overlay = nullptr;     // 0x58 (88) bytes, CGUIObjectEx
};
static MountSlot15Widgets g_slot15;

static void FreeSlot15()
{
    if (g_slot15.item)
    {
        fn_CGUIItem_dtor(g_slot15.item);
        free(g_slot15.item);
        g_slot15.item = nullptr;
    }
    if (g_slot15.placeholder)
    {
        fn_CGUIObjectEx_dtor(g_slot15.placeholder);
        free(g_slot15.placeholder);
        g_slot15.placeholder = nullptr;
    }
    if (g_slot15.frame)
    {
        fn_CGUIObjectEx_dtor(g_slot15.frame);
        free(g_slot15.frame);
        g_slot15.frame = nullptr;
    }
    if (g_slot15.overlay)
    {
        fn_CGUIObjectEx_dtor(g_slot15.overlay);
        free(g_slot15.overlay);
        g_slot15.overlay = nullptr;
    }
    g_slot15.win = nullptr;
}

static void EnsureSlot15Allocated(char *win)
{
    if (g_slot15.item && g_slot15.win == win)
        return;

    FreeSlot15();

    g_slot15.win = win;
    g_slot15.item = (char *)malloc(0x444);
    g_slot15.placeholder = (char *)malloc(0x58);
    g_slot15.frame = (char *)malloc(0x58);
    g_slot15.overlay = (char *)malloc(0x58);

    memset(g_slot15.item, 0, 0x444);
    memset(g_slot15.placeholder, 0, 0x58);
    memset(g_slot15.frame, 0, 0x58);
    memset(g_slot15.overlay, 0, 0x58);

    fn_CGUIItem_ctor(g_slot15.item);
    fn_CGUIObjectEx_ctor(g_slot15.placeholder);
    fn_CGUIObjectEx_ctor(g_slot15.frame);
    fn_CGUIObjectEx_ctor(g_slot15.overlay);
}

static inline char *GetSlotItem(char *win, unsigned int s)
{
    if (s == 15)
    {
        EnsureSlot15Allocated(win);
        return g_slot15.item;
    }
    return win + 1092 * s + 324;
}

static inline char *GetSlotPlaceholder(char *win, unsigned int s)
{
    if (s == 15)
    {
        EnsureSlot15Allocated(win);
        return g_slot15.placeholder;
    }
    return win + 88 * s + 16704;
}

static inline char *GetSlotFrame(char *win, unsigned int s)
{
    if (s == 15)
    {
        EnsureSlot15Allocated(win);
        return g_slot15.frame;
    }
    return win + 88 * s + 18024;
}

static inline char *GetSlotOverlay(char *win, unsigned int s)
{
    if (s == 15)
    {
        EnsureSlot15Allocated(win);
        return g_slot15.overlay;
    }
    return win + 88 * s + 19344;
}

// ─────────────────────────────────────────────────────────────────────────────
// 3. CGUIEquipWindow Hooks (Exact 4.15 Signatures from lines 439844-440610)
// ─────────────────────────────────────────────────────────────────────────────
typedef void *(__thiscall *t_sub_648380)(char *thisPtr);
typedef void(__thiscall *t_sub_648550)(char *thisPtr);
typedef int(__thiscall *t_sub_648680)(char *thisPtr);
typedef int(__thiscall *t_sub_648C90)(char *thisPtr);
typedef int(__thiscall *t_sub_648E70)(char *thisPtr, char a2, unsigned char a3, int a4, int a5, int a6, int a7);
typedef int(__thiscall *t_sub_648FC0)(char *thisPtr, char a2, unsigned char a3, int a4, int a5);
typedef char *(__thiscall *t_sub_649150)(char *thisPtr, int a2, unsigned char a3, int a4);
typedef int(__thiscall *t_sub_6491B0)(char *thisPtr, int a2, unsigned char a3);
typedef unsigned int(__thiscall *t_sub_649210)(char *thisPtr, int a2, unsigned char a3, int a4);
typedef int(__thiscall *t_sub_6492A0)(char *thisPtr, unsigned char a2);
typedef void(__thiscall *t_sub_649330)(unsigned char *thisPtr, int a2);
typedef int(__thiscall *t_sub_649650)(void *thisPtr, int a2, int a3);
typedef unsigned int(__thiscall *t_sub_649890)(char *thisPtr, char a2);
typedef unsigned short *(__thiscall *t_sub_649AD0)(char *thisPtr);
typedef int(__thiscall *t_sub_649E60)(char *thisPtr, int a2, unsigned char a3, unsigned int *a4);
typedef int(__thiscall *t_sub_649EB0)(char *thisPtr, int a2, unsigned char a3, unsigned int *a4);
typedef BOOL(__thiscall *t_sub_649F00)(char *thisPtr, unsigned char a2);

static t_sub_648380 orig_sub_648380 = nullptr;
static t_sub_648550 orig_sub_648550 = nullptr;
static t_sub_648680 orig_sub_648680 = nullptr;
static t_sub_648C90 orig_sub_648C90 = nullptr;
static t_sub_648E70 orig_sub_648E70 = nullptr;
static t_sub_648FC0 orig_sub_648FC0 = nullptr;
static t_sub_649150 orig_sub_649150 = nullptr;
static t_sub_6491B0 orig_sub_6491B0 = nullptr;
static t_sub_649210 orig_sub_649210 = nullptr;
static t_sub_6492A0 orig_sub_6492A0 = nullptr;
static t_sub_649330 orig_sub_649330 = nullptr;
static t_sub_649650 orig_sub_649650 = nullptr;
static t_sub_649890 orig_sub_649890 = nullptr;
static t_sub_649AD0 orig_sub_649AD0 = nullptr;
static t_sub_649E60 orig_sub_649E60 = nullptr;
static t_sub_649EB0 orig_sub_649EB0 = nullptr;
static t_sub_649F00 orig_sub_649F00 = nullptr;

// Forward declarations
static int __fastcall hk_sub_6492A0(char *thisPtr, void *edx, unsigned char a2);
static unsigned int __fastcall hk_sub_649890(char *thisPtr, void *edx, char a2);
static int __fastcall hk_sub_649650(void *thisPtr, void *edx, int a2, int a3);
static int __fastcall hk_sub_6491B0(char *thisPtr, void *edx, int a2, unsigned char a3);
static BOOL __fastcall hk_sub_649F00(char *thisPtr, void *edx, unsigned char a2);
static int __cdecl hk_sub_48F650();

// 0x00648380: CGUIEquipWindow constructor
static void *__fastcall hk_sub_648380(char *thisPtr, void *edx)
{
    void *ret = orig_sub_648380(thisPtr);
    EnsureSlot15Allocated(thisPtr);
    return ret;
}

// 0x00648550: CGUIEquipWindow destructor
static void __fastcall hk_sub_648550(char *thisPtr, void *edx)
{
    orig_sub_648550(thisPtr);
    FreeSlot15();
}

// 0x00648C90: CGUIEquipWindow::SetSprite (lines 440046-440084)
static int __fastcall hk_sub_648C90(char *thisPtr, void *edx)
{
    EnsureSlot15Allocated(thisPtr);
    int result = orig_sub_648C90(thisPtr);

    struct
    {
        unsigned short v4[2];
        short v5;
        short pad;
    } sprDesc = {{0, 0}, 0, 0};

    fn_sub_50EE90(sprDesc.v4);
    sprDesc.v4[0] = (sprDesc.v4[0] & 0xFF00) | 6;
    sprDesc.v4[1] = 1;
    sprDesc.v5 = 14; // Group 1, Index 14 (Mount silhouette in Inventory.spr)

    typedef int(__thiscall * tSetPlaceholderSpr)(void *, void *, int);
    tSetPlaceholderSpr fnSetPlaceholder = *(tSetPlaceholderSpr *)(*(uintptr_t *)g_slot15.placeholder + 20);
    fnSetPlaceholder(g_slot15.placeholder, sprDesc.v4, 1);

    fn_sub_74CE50((int)g_slot15.frame, 32, 0);
    fn_sub_74CDD0((int)g_slot15.overlay, 32, 0);
    fn_sub_5FF280(g_slot15.overlay);

    return result;
}

// 0x00648680: CGUIEquipWindow::Init layout & AddChild (lines 439928-440043)
static int __fastcall hk_sub_648680(char *thisPtr, void *edx)
{
    EnsureSlot15Allocated(thisPtr);

    // 1. Call vtable+24 (sub_648C90) & vtable+12 (SetSize 228x287)
    (*(void(__thiscall **)(char *))(*(uintptr_t *)thisPtr + 24))(thisPtr);
    (*(void(__thiscall **)(char *, int, int))(*(uintptr_t *)thisPtr + 12))(thisPtr, 228, 287);

    // 2. Sync item & overlay sizes with placeholder sizes for slots 0..15
    for (int i = 0; i < 16; ++i)
    {
        char *item = GetSlotItem(thisPtr, i);
        char *placeholder = GetSlotPlaceholder(thisPtr, i);
        char *overlay = GetSlotOverlay(thisPtr, i);

        (*(void(__thiscall **)(char *, char *))(*(uintptr_t *)item + 116))(item, placeholder + 12);
        (*(void(__thiscall **)(char *, int, int))(*(uintptr_t *)overlay + 12))(
            overlay,
            *(int *)(placeholder + 12) + 2,
            *(int *)(placeholder + 16) + 2);
    }

    // 3. Position slots 0..15 (exact 4.15 coordinates + Slot 15 at (+150, +4) matching 4.55)
    static const int s_slotOffsets[16][2] = {
        {82, 7},    // 0: Helmet
        {82, 77},   // 1: Upper
        {82, 147},  // 2: Lower
        {12, 77},   // 3: Weapon
        {82, 217},  // 4: Shoes
        {152, 147}, // 5: Cloak
        {152, 77},  // 6: Shield
        {12, 147},  // 7: Gloves
        {44, 217},  // 8: Ring 0
        {152, 217}, // 9: Ring 1
        {150, 39},  // 10: Amulet 0
        {185, 39},  // 11: Amulet 1
        {11, 39},   // 12: Bullet 0
        {46, 39},   // 13: Bullet 1
        {46, 4},    // 14: Booster / Jetpack
        {150, 4}    // 15: Mount (right of Helmet, symmetric with Slot 14 and aligned with Slot 10)
    };

    int winX = *((int *)thisPtr + 1);
    int winY = *((int *)thisPtr + 2);
    for (int s = 0; s < 16; ++s)
    {
        char *item = GetSlotItem(thisPtr, s);
        (*(void(__thiscall **)(char *, int, int))(*(uintptr_t *)item + 4))(
            item,
            winX + s_slotOffsets[s][0],
            winY + s_slotOffsets[s][1]);
    }

    // 4. Sync placeholder, overlay, and frame positions from item positions for slots 0..15
    for (int j = 0; j < 16; ++j)
    {
        char *item = GetSlotItem(thisPtr, j);
        char *placeholder = GetSlotPlaceholder(thisPtr, j);
        char *overlay = GetSlotOverlay(thisPtr, j);
        char *frame = GetSlotFrame(thisPtr, j);

        (*(void(__thiscall **)(char *, char *))(*(uintptr_t *)placeholder + 8))(placeholder, item + 4);
        (*(void(__thiscall **)(char *, int, int))(*(uintptr_t *)overlay + 4))(
            overlay,
            *(int *)(item + 4) - 1,
            *(int *)(item + 8) - 1);
        (*(void(__thiscall **)(char *, int, int))(*(uintptr_t *)frame + 4))(
            frame,
            *(int *)(item + 4) - 1,
            *(int *)(item + 8) - 1);
    }

    // 5. Attach children, bind mouse observer (thisPtr + 128), and clear slots 0..15
    for (int k = 0; k < 16; ++k)
    {
        char *item = GetSlotItem(thisPtr, k);
        char *placeholder = GetSlotPlaceholder(thisPtr, k);
        char *frame = GetSlotFrame(thisPtr, k);
        char *overlay = GetSlotOverlay(thisPtr, k);

        (*(void(__thiscall **)(char *, char *))(*(uintptr_t *)thisPtr + 124))(thisPtr, placeholder);
        (*(void(__thiscall **)(char *, char *))(*(uintptr_t *)thisPtr + 124))(thisPtr, item);
        (*(void(__thiscall **)(char *, char *))(*(uintptr_t *)thisPtr + 124))(thisPtr, frame);

        int mouseObs = thisPtr ? (int)(thisPtr + 128) : 0;
        fn_sub_5E8850(overlay, mouseObs);
        (*(void(__thiscall **)(char *, char *))(*(uintptr_t *)thisPtr + 124))(thisPtr, overlay);

        hk_sub_6492A0(thisPtr, nullptr, (unsigned char)k);
        (*(void(__thiscall **)(char *, int, int, int))(*(uintptr_t *)thisPtr + 220))(thisPtr, 0, k, 0);
    }

    // 6. Attach top-level highlight/hover widgets (+5166, +5207, +5249) on top of all slots
    unsigned int *top1 = (unsigned int *)thisPtr + 5166;
    unsigned int *top2 = (unsigned int *)thisPtr + 5207;
    unsigned int *top3 = (unsigned int *)thisPtr + 5249;
    (*(void(__thiscall **)(unsigned int *, int))(*top1 + 88))(top1, 0);
    (*(void(__thiscall **)(unsigned int *, int))(*top2 + 88))(top2, 0);
    (*(void(__thiscall **)(unsigned int *, int))(*top3 + 88))(top3, 0);
    (*(void(__thiscall **)(char *, unsigned int *))(*(uintptr_t *)thisPtr + 124))(thisPtr, top1);
    (*(void(__thiscall **)(char *, unsigned int *))(*(uintptr_t *)thisPtr + 124))(thisPtr, top2);
    return (*(int(__thiscall **)(char *, unsigned int *))(*(uintptr_t *)thisPtr + 124))(thisPtr, top3);
}

// 0x00648E70: CGUIEquipWindow::TakeInItem (lines 440105-440131, 6 stack args)
static int __fastcall hk_sub_648E70(char *thisPtr, void *edx, char a2, unsigned char a3, int a4, int a5, int a6, int a7)
{
    if (a3 < 15)
        return orig_sub_648E70(thisPtr, a2, a3, a4, a5, a6, a7);
    if (a3 >= 16)
        return 0;

    EnsureSlot15Allocated(thisPtr);
    fn_sub_5F46B0(g_slot15.item, a4);
    fn_sub_524100((int)g_slot15.item, a5);
    fn_sub_5F47A0(g_slot15.item, 1);
    (*(void(__thiscall **)(char *))(*(uintptr_t *)g_slot15.item + 24))(g_slot15.item);
    *fn_sub_5E9B50(g_slot15.placeholder) = -1;
    fn_sub_47CD30(g_slot15.placeholder, 0xFFu);
    (*(void(__thiscall **)(char *, int, int, int))(*(uintptr_t *)thisPtr + 212))(
        thisPtr,
        (unsigned char)a2,
        (unsigned char)a3,
        0);
    *((int *)g_slot15.item + 120) = 1; // offset +480 (matches this[273 * a3 + 201] relative to +81)
    hk_sub_48F650(); // Refresh Mount Skill AF1F2 usability immediately on Slot 15 equip
    return 1;
}

// 0x00648FC0: CGUIEquipWindow::TakeOutItem (lines 440136-440185, 4 stack args)
static int __fastcall hk_sub_648FC0(char *thisPtr, void *edx, char a2, unsigned char a3, int a4, int a5)
{
    if (a3 < 15)
        return orig_sub_648FC0(thisPtr, a2, a3, a4, a5);
    if (a3 >= 16)
        return 0;

    EnsureSlot15Allocated(thisPtr);
    if (fn_sub_47AF80(thisPtr, a3))
        return 0;
    unsigned int *v10 = (unsigned int *)(*(int(__thiscall **)(char *, int, unsigned char))(*(uintptr_t *)thisPtr + 216))(
        thisPtr,
        (unsigned char)a2,
        a3);
    if (v10)
        fn_sub_634100(thisPtr, 0x3326u, v10[22]);
    if (!fn_sub_553E80(*(void **)0x027BB994, 3))
        return 0;

    hk_sub_6492A0(thisPtr, nullptr, a3);
    *((int *)g_slot15.item + 120) = 0;
    hk_sub_48F650(); // Refresh Mount Skill AF1F2 usability immediately on Slot 15 unequip
    return 1;
}

// 0x00649150: CGUIEquipWindow::SetUsableSlot (lines 440191-440205, 3 stack args)
static char *__fastcall hk_sub_649150(char *thisPtr, void *edx, int a2, unsigned char a3, int a4)
{
    if (a3 < 15)
        return orig_sub_649150(thisPtr, a2, a3, a4);
    if (a3 >= 16)
        return (char *)(uintptr_t)a3;

    EnsureSlot15Allocated(thisPtr);
    char *result = fn_sub_5E9B50(g_slot15.overlay);
    *result = a4 ? 42 : -1;
    return result;
}

// 0x006491B0: CGUIEquipWindow::GetItem (lines 440208-440215, 2 stack args)
static int __fastcall hk_sub_6491B0(char *thisPtr, void *edx, int a2, unsigned char a3)
{
    if (a3 < 15)
        return orig_sub_6491B0(thisPtr, a2, a3);
    if (a3 >= 16)
        return 0;

    EnsureSlot15Allocated(thisPtr);
    if (fn_sub_504A20(g_slot15.item))
        return 0;
    return (int)g_slot15.item;
}

// 0x00649210: CGUIEquipWindow::SetSlotFrame (lines 440218-440237, 3 stack args)
static unsigned int __fastcall hk_sub_649210(char *thisPtr, void *edx, int a2, unsigned char a3, int a4)
{
    if (a3 < 15)
        return orig_sub_649210(thisPtr, a2, a3, a4);
    if (a3 >= 16)
        return a3;

    EnsureSlot15Allocated(thisPtr);
    if (a4)
    {
        *fn_sub_5E9B50(g_slot15.frame) = 42;
        return fn_sub_47CD30(g_slot15.frame, 0x90u);
    }
    else
    {
        *fn_sub_5E9B50(g_slot15.frame) = -1;
        return fn_sub_47CD30(g_slot15.frame, 0xFFu);
    }
}

// 0x006492A0: CGUIEquipWindow::SetEmpty (lines 440240-440255, 1 stack arg)
static int __fastcall hk_sub_6492A0(char *thisPtr, void *edx, unsigned char a2)
{
    if (a2 < 15)
        return orig_sub_6492A0(thisPtr, a2);
    if (a2 >= 16)
        return a2;

    EnsureSlot15Allocated(thisPtr);
    fn_sub_5F5590(g_slot15.item);
    *fn_sub_5E9B50(g_slot15.placeholder) = 6;
    unsigned int v3 = fn_sub_47CD30(g_slot15.placeholder, 0x70u);
    v3 = (v3 & 0xFFFFFF00u) | a2;
    return (*(int(__thiscall **)(char *, int, unsigned int, int))(*(uintptr_t *)thisPtr + 212))(thisPtr, 0, v3, 0);
}

// 0x00649330: CGUIEquipWindow::MouseMotionEvent (lines 440258-440343, 1 stack arg, this = win + 128)
static void __fastcall hk_sub_649330(unsigned char *thisPtr, void *edx, int a2)
{
    char *win = (char *)thisPtr - 128;
    EnsureSlot15Allocated(win);

    fn_sub_6333D0(thisPtr, a2);
    unsigned short evtType = *(unsigned short *)(a2 + 4);

    if (evtType == 1 || evtType == 7)
    {
        if (fn_sub_40AEE0(*(void **)0x027BB9A0))
        {
            fn_sub_40AF40(*(void **)0x027BB9A0, 0);
        }
        else if (thisPtr[20956] < 16u && *(char **)a2 == GetSlotOverlay(win, thisPtr[20956]))
        {
            void *dragMgr = fn_sub_4F1830();
            if (fn_sub_52C090(dragMgr))
            {
                if (thisPtr[20864] == thisPtr[20956] || thisPtr[20865] == thisPtr[20956])
                {
                    char v10[16] = {0};
                    void *v3 = fn_sub_6397B0(v10, 0, thisPtr[20956], 0, 0);
                    fn_sub_6340B0(win, 0x502u, v3);
                }
            }
            else
            {
                fn_sub_749280();
                char v11[16] = {0};
                if (*(int *)0x028020F4)
                {
                    void *v4 = fn_sub_6397B0(v11, 0, thisPtr[20956], 1, 0);
                    fn_sub_6340B0(win, 0x510u, v4);
                }
                else if (*(int *)0x028020FC)
                {
                    void *v5 = fn_sub_6397B0(v11, 0, thisPtr[20956], 1, 0);
                    fn_sub_6340B0(win, 0x512u, v5);
                }
                else if (*(int *)0x028020F8)
                {
                    void *v6 = fn_sub_6397B0(v11, 0, thisPtr[20956], 1, 0);
                    fn_sub_6340B0(win, 0x511u, v6);
                }
                else
                {
                    void *v7 = fn_sub_6397B0(v11, 0, thisPtr[20956], 1, 0);
                    fn_sub_6340B0(win, 0x504u, v7);
                }
            }
        }
    }
    else if (evtType == 5)
    {
        for (int i = 0; i < 16; ++i)
        {
            if (*(char **)a2 == GetSlotOverlay(win, i))
            {
                hk_sub_649890(win, nullptr, (char)i);
                void *dragMgr = fn_sub_4F1830();
                if (!fn_sub_52C090(dragMgr) && !fn_sub_47AF80(win, (unsigned char)i))
                {
                    char v15[68] = {0};
                    void *v9 = fn_sub_6397B0(v15, 0, (unsigned char)i, 0, 0);
                    fn_sub_6340B0(win, 0x501u, v9);
                }
                return;
            }
        }
    }
    else if (evtType == 6 && thisPtr[20956] < 16u && *(char **)a2 == GetSlotOverlay(win, thisPtr[20956]))
    {
        hk_sub_649890(win, nullptr, (char)255);
    }
}

// 0x00649650: CGUIEquipWindow::CheckSlotType (lines 440356-440424, 2 stack args)
static int __fastcall hk_sub_649650(void *thisPtr, void *edx, int a2, int a3)
{
    if (a2 == 15)
        return IsMountDescriptor((unsigned int)a3) ? 1 : 0;
    if (IsMountDescriptor((unsigned int)a3))
        return 0; // Block Mount from Cloak Slot 5/7
    return orig_sub_649650(thisPtr, a2, a3);
}

// 0x00649890: CGUIEquipWindow::SetFocusSlot (lines 440429-440468, 1 stack arg)
static unsigned int __fastcall hk_sub_649890(char *thisPtr, void *edx, char a2)
{
    EnsureSlot15Allocated(thisPtr);
    *((unsigned char *)thisPtr + 21084) = (unsigned char)a2;

    char *v6 = nullptr;
    void *v2 = fn_sub_4F1830();
    if (fn_sub_52C090(v2))
    {
        void *v3 = fn_sub_4F1830();
        v6 = fn_sub_4F9990(v3);
    }

    unsigned char curSlot = *((unsigned char *)thisPtr + 21084);
    if (v6 &&
        curSlot < 16u &&
        curSlot != *((unsigned char *)thisPtr + 20992) &&
        curSlot != *((unsigned char *)thisPtr + 20993) &&
        (unsigned char)*fn_sub_5E9B50(GetSlotFrame(thisPtr, curSlot)) == 255)
    {
        char *item = GetSlotItem(thisPtr, curSlot);
        if (!fn_sub_648360(v6) && hk_sub_649650(thisPtr, nullptr, curSlot, *((int *)v6 + 23)))
            fn_sub_74CED0((int)(thisPtr + 20996), *(int *)(item + 12), 0);
        else
            fn_sub_74CE50((int)(thisPtr + 20996), *(int *)(item + 12), 0);

        (*(void(__thiscall **)(char *, int, int))(*(uintptr_t *)(thisPtr + 20996) + 12))(
            thisPtr + 20996,
            *(int *)(item + 12) + 2,
            *(int *)(item + 16) + 2);
        (*(void(__thiscall **)(char *, int, int))(*(uintptr_t *)(thisPtr + 20996) + 4))(
            thisPtr + 20996,
            *(int *)(item + 4) - 1,
            *(int *)(item + 8) - 1);
        return fn_sub_47CD30(thisPtr + 20996, 0x90u);
    }
    else
    {
        fn_sub_5FF280(thisPtr + 20996);
        return fn_sub_47CD30(thisPtr + 20996, 0xFFu);
    }
}

// 0x00649AD0: CGUIEquipWindow::SetEquipAbleSlot (lines 440471-440570, 0 stack args!)
static unsigned short *__fastcall hk_sub_649AD0(char *thisPtr, void *edx)
{
    EnsureSlot15Allocated(thisPtr);
    thisPtr[20992] = -1;
    thisPtr[20993] = -1;

    char *v10 = nullptr;
    void *v1 = fn_sub_4F1830();
    if (fn_sub_52C090(v1))
    {
        void *v2 = fn_sub_4F1830();
        v10 = fn_sub_4F9990(v2);
    }

    if (v10 && !fn_sub_648360(v10))
    {
        unsigned int desc = *((unsigned int *)v10 + 23);
        bool canCheck = false;
        if (IsMountDescriptor(desc))
        {
            canCheck = true;
        }
        else
        {
            unsigned char grp = fn_sub_5F63D0((int *)v10 + 23);
            if (grp == 0)
            {
                unsigned char sub = fn_sub_5F63F0((int *)v10 + 23);
                if (sub == 7)
                {
                    if ((unsigned char)*fn_sub_5E9B50(thisPtr + 18552) == 255)
                        canCheck = true;
                }
                else
                {
                    canCheck = true;
                }
            }
            else if (grp == 1)
            {
                canCheck = true;
            }
            else if (grp == 2)
            {
                unsigned char sub = fn_sub_5F63F0((int *)v10 + 23);
                if (sub == 3 || sub == 4 || sub == 14)
                    canCheck = true;
            }
        }

        if (canCheck)
        {
            for (int i = 0; i < 16; ++i)
            {
                if (hk_sub_649650(thisPtr, nullptr, i, (int)desc))
                {
                    thisPtr[20992] = (char)i;
                    break;
                }
            }
        }
    }

    if (thisPtr[20992] == 12 || thisPtr[20992] == 10 || thisPtr[20992] == 8)
        thisPtr[20993] = thisPtr[20992] + 1;

    unsigned short v5[4] = {0};
    unsigned short *result = fn_sub_50EE90(v5);
    v5[0] = (v5[0] & 0xFF00) | 6;
    v5[1] = 3;

    for (int j = 0; j < 2; ++j)
    {
        unsigned char targetSlot = (unsigned char)thisPtr[j + 20992];
        char *animWidget = &thisPtr[164 * j + 20664];
        if (targetSlot < 16u)
        {
            char *item = GetSlotItem(thisPtr, targetSlot);
            (*(void(__thiscall **)(char *, int, int))(*(uintptr_t *)animWidget + 12))(
                animWidget,
                *(int *)(item + 12) + 2,
                *(int *)(item + 16) + 2);
            (*(void(__thiscall **)(char *, int, int))(*(uintptr_t *)animWidget + 4))(
                animWidget,
                *(int *)(item + 4) - 1,
                *(int *)(item + 8) - 1);
            v5[2] = *(int *)(animWidget + 12) != 34;
            (*(void(__thiscall **)(char *, unsigned short *, int))(*(uintptr_t *)animWidget + 20))(
                animWidget,
                v5,
                1);
            fn_sub_6014C0((int)animWidget);
            fn_sub_601590((int)animWidget, 4u, 1u);
            fn_sub_5F4AF0(animWidget, 10.0f);
        }
        else
        {
            fn_sub_5FF280(animWidget);
        }
        result = (unsigned short *)(uintptr_t)(j + 1);
    }
    return result;
}

// 0x00649E60: CGUIEquipWindow::GetSlotPos (lines 440573-440587, 3 stack args!)
static int __fastcall hk_sub_649E60(char *thisPtr, void *edx, int a2, unsigned char a3, unsigned int *a4)
{
    if (a3 < 15)
        return orig_sub_649E60(thisPtr, a2, a3, a4);
    if (a3 >= 16)
        return 0;

    EnsureSlot15Allocated(thisPtr);
    a4[0] = *((unsigned int *)g_slot15.item + 1);
    a4[1] = *((unsigned int *)g_slot15.item + 2);
    return 1;
}

// 0x00649EB0: CGUIEquipWindow::GetSlotSize (lines 440590-440604, 3 stack args!)
static int __fastcall hk_sub_649EB0(char *thisPtr, void *edx, int a2, unsigned char a3, unsigned int *a4)
{
    if (a3 < 15)
        return orig_sub_649EB0(thisPtr, a2, a3, a4);
    if (a3 >= 16)
        return 0;

    EnsureSlot15Allocated(thisPtr);
    a4[0] = *((unsigned int *)g_slot15.item + 3);
    a4[1] = *((unsigned int *)g_slot15.item + 4);
    return 1;
}

// 0x00649F00: CGUIEquipWindow::IsSlotOccupied (lines 440607-440610, 1 stack arg)
static BOOL __fastcall hk_sub_649F00(char *thisPtr, void *edx, unsigned char a2)
{
    if (a2 < 15)
        return orig_sub_649F00(thisPtr, a2);
    if (a2 >= 16)
        return FALSE;

    EnsureSlot15Allocated(thisPtr);
    return (unsigned char)*fn_sub_5E9B50(g_slot15.frame) != 255;
}

// ─────────────────────────────────────────────────────────────────────────────
// 4. CEquipBoard & CInvenBoard Hooks (Exact 4.15 Signatures)
// ─────────────────────────────────────────────────────────────────────────────
typedef int(__thiscall *t_sub_470E30)(void *thisPtr, unsigned char a2, void *a3, int a4);
typedef int(__thiscall *t_sub_472090)(void *thisPtr, void *a2, unsigned char a3);
typedef int(__thiscall *t_sub_4719E0)(int thisPtr);
typedef BOOL(__thiscall *t_sub_476900)(void *thisPtr, unsigned char a2, unsigned char a3);

static t_sub_470E30 orig_sub_470E30 = nullptr;
static t_sub_472090 orig_sub_472090 = nullptr;
static t_sub_4719E0 orig_sub_4719E0 = nullptr;
static t_sub_476900 orig_sub_476900 = nullptr;

// 0x00470E30: Guard set-item effect check against reading byte_A9D26C[15]
static int __fastcall hk_sub_470E30(void *thisPtr, void *edx, unsigned char a2, void *a3, int a4)
{
    if (a2 >= 15)
        return 0;
    return orig_sub_470E30(thisPtr, a2, a3, a4);
}

// 0x00472090: Validate equipping Mounts exclusively in Slot 15
static int __fastcall hk_sub_472090(void *thisPtr, void *edx, void *a2, unsigned char a3)
{
    if (a3 == 15)
    {
        if (!a2 || !IsMountItem(a2))
            return 0;
        void *pAvatar = *(void **)0x027BB9A0;
        if (!fn_sub_41C090(pAvatar, a2, 1))
            return 0;
        if (!fn_sub_41D660(pAvatar, a2))
            return 0;
        void *pBoard1B = fn_sub_4F8FA0((void *)0x028A0128, 0x1Bu);
        if (!fn_sub_4BCA90(pBoard1B, (int)a2))
            return 1;
        char *msg = fn_sub_5DE430((void *)0x027BD4C0, 0x75Cu);
        fn_sub_5C1760(msg);
        return 0;
    }
    if (a2 && IsMountItem(a2))
    {
        // Prevent Mount from equipping into Cloak Slot 5
        return 0;
    }
    return orig_sub_472090(thisPtr, a2, a3);
}

// 0x004719E0: Route drag-and-drop Mount equip request to check Slot 15 instead of Cloak Slot 5
static int __fastcall hk_sub_4719E0(int thisPtr, void *edx)
{
    unsigned char srcStorage = fn_sub_471970((void *)0x028A0128);
    unsigned char dstStorage = fn_sub_471B00((void *)0x028A0128);
    if (srcStorage != dstStorage && srcStorage != 5)
    {
        void *heldObj = fn_sub_4F99B0((void *)0x028A0128);
        void *citem = heldObj ? fn_sub_41EEF0(heldObj) : nullptr;
        if (citem && IsMountItem(citem))
        {
            if (hk_sub_649F00((char *)(thisPtr + 36), nullptr, 15))
                return 0;
            unsigned short serial = (unsigned short)fn_sub_40A8E0(citem);
            return fn_sub_564CE0(*(void **)(thisPtr + 24), serial);
        }
    }
    return orig_sub_4719E0(thisPtr);
}

// 0x00476900: Route Inventory right-click / double-click auto-equip for Mounts to Slot 15
static BOOL __fastcall hk_sub_476900(void *thisPtr, void *edx, unsigned char a2, unsigned char a3)
{
    if (Mods::ModItemLock::Get().HandleEquipCtrlClick(thisPtr, a2, a3))
        return FALSE;
    if (fn_sub_471DC0(*(void **)0x027BB984))
        return FALSE;
    void *citem = fn_sub_47B850(thisPtr, a2, a3);
    if (citem && IsMountItem(citem))
    {
        if (!fn_sub_41C090(*(void **)0x027BB9A0, citem, 1))
            return TRUE;
        return fn_sub_4F95F0((int)0x028A0128, 0, a2, a3, 1u, 1u, 0, 15) != 0;
    }
    return orig_sub_476900(thisPtr, a2, a3);
}

// ─────────────────────────────────────────────────────────────────────────────
// 5. Phase 5: Mount Skill (AF1F2) EXP Bar Hiding & Slot 15 Auto-Check
// ─────────────────────────────────────────────────────────────────────────────
typedef void(__thiscall *t_sub_55D180)(void *, unsigned char *);
typedef int(__cdecl *t_sub_48F650)();
static t_sub_55D180 orig_sub_55D180 = nullptr;
static t_sub_48F650 orig_sub_48F650 = nullptr;
static void *GetEquippedMountCItem();

static bool IsMountSkillIndex(unsigned int skillIdx)
{
    return skillIdx == 48; // AF1F2 in the supported 4.15 skill dataset
}

static bool IsMountSkillObject(void *sfObj)
{
    if (!sfObj)
        return false;
    const uint32_t *record = *(const uint32_t **)((char *)sfObj + 16);
    return record && !SafeRead::IsBad(record, 8) &&
           IsMountSkillIndex(record[0]) && record[1] == 0xAF1F2;
}

static bool HasValidEquippedMount()
{
    void *item = GetEquippedMountCItem();
    return item && IsMountItem(item);
}

static t_sub_466E60 orig_sub_466E60 = nullptr;

// Enforce the equipment prerequisite on every native state update, including
// updates made by cloak equipment and shortcut/item-link widgets.
static int __fastcall hk_sub_466E60(void *sfObj, void *edx, unsigned char state)
{
    if (IsMountSkillObject(sfObj) && !HasValidEquippedMount())
        state = 3;
    return orig_sub_466E60(sfObj, state);
}

// 0x0055D180: CNetworkMgr::SystemMsg_SFCumResult_zocl (hide EXP bar & set mastery=1 for all Pack 2 Item Skills)
static void __fastcall hk_sub_55D180(void *thisPtr, void *edx, unsigned char *a2)
{
    orig_sub_55D180(thisPtr, a2);
    if (a2 && !*a2)
    {
        void *sfBoard = fn_sub_4F8FA0((void *)0x028A0128, 7u);
        if (sfBoard)
        {
            unsigned char cellCount = fn_sub_4F6D70(sfBoard, 2u);
            for (unsigned char c = 0; c < cellCount; ++c)
            {
                void *cellObj = fn_sub_4F6650(sfBoard, 2u, c);
                void *sfObj = cellObj ? fn_sub_41EF20(cellObj) : nullptr;
                if (sfObj)
                {
                    int skillIdx = (*(int(__thiscall **)(void *))(*(uintptr_t *)sfObj + 28))(sfObj);
                    if (skillIdx >= 0)
                        fn_sub_41DA00(0, skillIdx, (char *)1);

                    void *guiItem = fn_sub_48CF80(sfObj);
                    if (guiItem)
                        fn_sub_6922D0(guiItem); // Hide EXP bar in Skill UI (MUST be after sub_41DA00!)
                }
            }
        }
        hk_sub_48F650();
    }
}

// 0x0048F650: Update Pack 2 (Item Skill) Usability (Cell 0 = Cloak Booster, Cell 1+ = Slot 15 Ride Mount)
static int __cdecl hk_sub_48F650()
{
    int ret = orig_sub_48F650 ? orig_sub_48F650() : 0;

    void *pAvatar = *(void **)0x027BB9A0;
    void *sfBoard = fn_sub_4F8FA0((void *)0x028A0128, 7u);
    if (!pAvatar || !sfBoard)
        return ret;

    BOOL hasMount = HasValidEquippedMount() ? TRUE : FALSE;

    unsigned char cellCount = fn_sub_4F6D70(sfBoard, 2u);
    for (unsigned char c = 0; c < cellCount; ++c)
    {
        void *cellObj = fn_sub_4F6650(sfBoard, 2u, c);
        void *sfObj = cellObj ? fn_sub_41EF20(cellObj) : nullptr;
        if (!sfObj)
            continue;

        void *guiItem = fn_sub_48CF80(sfObj);
        if (guiItem)
            fn_sub_6922D0(guiItem); // Permanently hide EXP bar for Booster & Mount

        if (IsMountSkillObject(sfObj))
        {
            ret = fn_sub_466E60(sfObj, hasMount ? 0u : 3u);
        }
    }

    // In-memory ensure Skill table (Table 13 / 0x0D) row 48 has m_nEffectType = 3 (Help Buff)
    void *tblMgr = *(void **)0x027BB9D4;
    if (tblMgr)
    {
        void *row = fn_sub_5DC080(tblMgr, 0x0Du, 48);
        if (row && !SafeRead::IsBadWrite(row, 148))
        {
            *(uint8_t *)((char *)row + 144) = 3;
        }
    }

    return ret;
}

// 0x004664B0: CSFObj::GetEffectType
// In sub_68E990 (RF_Online_415.bin.c:469245):
//   v6 = *(_BYTE *)a2 - 2;
//   v4 = this[2 * v5 + 81 + v6] + 1120 * i;
//   - Return 2 -> v6 = 0 -> this[81] (DEBUFF / Harmful Queue, Left Column).
//   - Return 3 -> v6 = 1 -> this[82] (HELP BUFF / Beneficial Queue, Right Column).
// Mount Skill (Index 48 / AF1F2) returns 3 (Help Buff) so continuous effect
// is placed into the beneficial Help Buff list (Right Column) and right-click cancelable.
typedef char(__thiscall *t_sub_4664B0)(void *thisPtr);
static t_sub_4664B0 orig_sub_4664B0 = nullptr;

static char __fastcall hk_sub_4664B0(void *thisPtr, void *edx)
{
    if (thisPtr)
    {
        uintptr_t pRec = *(uintptr_t *)((char *)thisPtr + 16); // this[4] = CRecord_Skill*
        if (pRec && !SafeRead::IsBad((void *)pRec, 148))
        {
            unsigned int skillIdx = *(unsigned int *)pRec;
            if (skillIdx == 48 || IsMountSkillIndex(skillIdx))
            {
                return 3;
            }
        }
    }
    return orig_sub_4664B0(thisPtr);
}

static char *g_mountEquipObj = nullptr; // 0x284 (644) bytes, CEquipObject
static void *g_preparedMountItem = nullptr;
static bool g_mountPreparationAttempted = false;
static bool g_isMountRiding = false;
static bool g_isMountSummoning = false;
static int g_mountAnimationState = 0;
static bool g_mountHasTravelSample = false;
static float g_mountTravelX, g_mountTravelZ;
static DWORD g_mountLastTravel;
static bool g_mountTravelling = false;

static void SampleMountTravel(const float *position)
{
    DWORD now = GetTickCount();
    if (!g_mountHasTravelSample) {
        g_mountTravelX = position[0];
        g_mountTravelZ = position[2];
        g_mountHasTravelSample = true;
        g_mountTravelling = false;
        return;
    }
    float dx = position[0] - g_mountTravelX;
    float dz = position[2] - g_mountTravelZ;
    if (dx*dx + dz*dz > .0001f) {
        g_mountTravelX = position[0];
        g_mountTravelZ = position[2];
        g_mountLastTravel = now;
        g_mountTravelling = true;
    } else if (now - g_mountLastTravel >= 120) {
        g_mountTravelling = false;
    }
}

using BindEquipmentEffect = void(__cdecl *)(int, int, unsigned, unsigned, int);
static BindEquipmentEffect originalBindEquipmentEffect = nullptr;
static void __cdecl BindMountEffect(int renderer, int mesh, unsigned key, unsigned grade, int slot)
{
    // Use the normal item-effect lookup for both presets. Each one covers
    // every visual node so switching also replaces the previous attachments.
    if (mesh && g_mountEquipObj && mesh == *reinterpret_cast<int *>(g_mountEquipObj + 596)
        && (!g_isMountRiding || !g_mountTravelling))
    {
        const unsigned modelId = key & 0xFFFFFu;
        if (modelId == 0x8000Bu && key <= 0xA8000Bu)
            key = 0xF8FFFEu;
        else if (modelId == 0x8000Cu && key <= 0xA8000Cu)
            key = 0xF8FFFDu;
    }
    originalBindEquipmentEffect(renderer, mesh, key, grade, slot);
}
static bool g_mountFrameLogged = false;
static bool g_mountRenderLogged = false;
static bool g_mountShadowLogged = false;
static void *g_mountInvokingCaster = nullptr;
static bool g_mountStatsApplied = false;
static unsigned short g_mountBuffCode = 0;
static void *g_mountMovementResetOwner = nullptr;
static unsigned int g_mountMovementResetSerial = 0;
enum class MountRiderPhase { None, MountOn, MountOff };
static MountRiderPhase g_mountRiderPhase = MountRiderPhase::None;
static void *g_mountTransitionOwner = nullptr;
static unsigned int g_mountTransitionSerial = 0;
static DWORD g_mountTransitionStarted = 0;
static bool g_mountSavedRiderLoop = false;
static bool g_mountSavedMeshLoop = false;
static bool g_mountWaitForMeshAnimation = false;

// Opt-in, bounded diagnostics for movement after a world entry. This only
// observes the native controller; it never changes movement or sends packets.
static DWORD g_mountRelogProbeStarted = 0;
static DWORD g_mountRelogProbeLastSample = 0;
static unsigned int g_mountRelogProbeSamples = 0;
static bool g_mountRelogProbeArmed = false;
static DWORD g_mountRelogStepLastSample = 0;
using NativeMovementEffect = int(__fastcall *)(float *, int, unsigned char, float, int);
static NativeMovementEffect g_originalMovementEffect = nullptr;
static NativeMovementEffect g_originalSkillMovementEffect = nullptr;
static unsigned int g_mountRelogEffectSamples = 0;

static char TraceMountZoneDispatch(void *self, const unsigned char *header, const unsigned char *body)
{
    void *avatar = g_mountRelogProbeArmed ? *reinterpret_cast<void **>(0x027BB9A0) : nullptr;
    float *stats = avatar ? fn_sub_418C70(avatar) : nullptr;
    const float before = stats ? stats[42] : 0.0f;
    const char result = g_originalMountZoneDispatch(self, header, body);
    if (stats && avatar == *reinterpret_cast<void **>(0x027BB9A0) && stats[42] != before)
        MountNoLog("[MountRelogProbe] packet [%u,%u] modifier=%.4f->%.4f",
            header ? header[2] : 0, header ? header[3] : 0, before, stats[42]);
    return result;
}

static int __fastcall MountRelogMovementEffect(float *stats, int edx, unsigned char code, float value, int add)
{
    void *avatar = *reinterpret_cast<void **>(0x027BB9A0);
    const bool trace = avatar && stats == fn_sub_418C70(avatar) && code == 12 &&
        g_mountRelogEffectSamples < 200;
    const float before = trace ? stats[42] : 0.0f;
    const uintptr_t caller = reinterpret_cast<uintptr_t>(_ReturnAddress());
    int result = g_originalMovementEffect(stats, edx, code, value, add);
    if (trace) {
        ++g_mountRelogEffectSamples;
        MountNoLog("[MountRelogProbe] speed effect caller=0x%08X add=%d value=%.4f modifier=%.4f->%.4f world=%d ride=%d stats=%d",
            (unsigned int)caller, add, value, before, stats[42], g_mountWorldReady ? 1 : 0,
            g_isMountRiding ? 1 : 0, g_mountStatsApplied ? 1 : 0);
    }
    return result;
}

static int __fastcall MountRelogSkillMovementEffect(float *stats, int edx, unsigned char code, float value, int add)
{
    void *avatar = *reinterpret_cast<void **>(0x027BB9A0);
    const bool trace = avatar && stats == fn_sub_418C70(avatar) && code == 20 &&
        g_mountRelogEffectSamples < 200;
    const float before = trace ? stats[42] : 0.0f;
    const uintptr_t caller = reinterpret_cast<uintptr_t>(_ReturnAddress());
    const int result = g_originalSkillMovementEffect(stats, edx, code, value, add);
    if (trace) {
        ++g_mountRelogEffectSamples;
        MountNoLog("[MountRelogProbe] skill speed caller=0x%08X add=%d value=%.4f modifier=%.4f->%.4f world=%d ride=%d",
            (unsigned int)caller, add, value, before, stats[42], g_mountWorldReady ? 1 : 0,
            g_isMountRiding ? 1 : 0);
    }
    return result;
}

static void ArmMountRelogProbe()
{
    DWORD attributes = GetFileAttributesA("Synaptix\\mount_relog_probe.flag");
    g_mountRelogProbeArmed = attributes != INVALID_FILE_ATTRIBUTES &&
        !(attributes & FILE_ATTRIBUTE_DIRECTORY);
    if (!g_mountRelogProbeArmed)
        return;
    g_mountRelogProbeStarted = GetTickCount();
    g_mountRelogProbeLastSample = 0;
    g_mountRelogProbeSamples = 0;
    g_mountRelogStepLastSample = 0;
    MountNoLog("[MountRelogProbe] Armed for 120 seconds after world entry.");
}

using NativePlayerMovementStep = double(__thiscall *)(float *, float *);
static NativePlayerMovementStep g_originalPlayerMovementStep = nullptr;
using NativeMoveRequest = int(__thiscall *)(void *, void *, int, char);
static NativeMoveRequest g_originalMountProbeMoveRequest = nullptr;

static int __fastcall MountRelogMoveRequest(void *processor, void *, void *target, int repeated, char direction)
{
    void *avatar = g_mountRelogProbeArmed ? *reinterpret_cast<void **>(0x027BB9A0) : nullptr;
    float *stats = avatar ? fn_sub_418C70(avatar) : nullptr;
    const float before = stats ? stats[42] : 0.0f;
    const int result = g_originalMountProbeMoveRequest(processor, target, repeated, direction);
    if (stats && avatar == *reinterpret_cast<void **>(0x027BB9A0) && stats[42] != before)
        MountNoLog("[MountRelogProbe] movement request modifier=%.4f->%.4f result=%d", before, stats[42], result);
    return result;
}

static double __fastcall MountRelogMovementStep(float *avatar, void *, float *target)
{
    const bool trace = g_mountRelogProbeArmed && avatar && target &&
        avatar == *reinterpret_cast<float **>(0x027BB9A0);
    float beforeX = 0, beforeY = 0, beforeZ = 0;
    if (trace) {
        beforeX = avatar[20]; beforeY = avatar[21]; beforeZ = avatar[22];
    }
    const double step = g_originalPlayerMovementStep(avatar, target);
    DWORD now = GetTickCount();
    if (trace && now - g_mountRelogStepLastSample >= 500) {
        g_mountRelogStepLastSample = now;
        DWORD focusProcess = 0;
        GetWindowThreadProcessId(GetForegroundWindow(), &focusProcess);
        float *stats = fn_sub_418C70(avatar);
        uintptr_t speedGetter = (*reinterpret_cast<uintptr_t **>(avatar))[57];
        MountNoLog("[MountRelogProbe] focused=%d getter=0x%08X moveModifier=%.4f step=%.5f before=(%.2f,%.2f,%.2f) after=(%.2f,%.2f,%.2f) target=(%.2f,%.2f,%.2f)",
            focusProcess == GetCurrentProcessId() ? 1 : 0, (unsigned int)speedGetter,
            stats ? stats[42] : 0.0f,
            step, beforeX, beforeY, beforeZ, avatar[20], avatar[21], avatar[22],
            target[0], target[1], target[2]);
    }
    return step;
}

static void SampleMountRelogProbe(void *avatar)
{
    if (!g_mountRelogProbeArmed || !avatar)
        return;
    DWORD now = GetTickCount();
    if (now - g_mountRelogProbeStarted > 120000 || g_mountRelogProbeSamples >= 60) {
        g_mountRelogProbeArmed = false;
        MountNoLog("[MountRelogProbe] Finished: samples=%u", g_mountRelogProbeSamples);
        return;
    }
    DWORD foregroundProcess = 0;
    GetWindowThreadProcessId(GetForegroundWindow(), &foregroundProcess);
    bool movementHeld = foregroundProcess == GetCurrentProcessId() &&
        ((GetAsyncKeyState('W') | GetAsyncKeyState('A') |
          GetAsyncKeyState('S') | GetAsyncKeyState('D')) & 0x8000) != 0;
    if (g_mountRelogProbeSamples && (!movementHeld || now - g_mountRelogProbeLastSample < 500))
        return;
    g_mountRelogProbeLastSample = now;
    ++g_mountRelogProbeSamples;
    const char *p = static_cast<const char *>(avatar);
    void *network = *(void **)0x027BB994;
    void *position = network ? (void *)fn_sub_553E80(network, 0) : nullptr;
    MountNoLog("[MountRelogProbe] t=%lu held=%d pos=(%.2f,%.2f,%.2f) target=(%.2f,%.2f,%.2f) motion=0x%08X mode=%u status=0x%08X direction=%u moving=%d ride=%d summon=%d stats=%d phase=%d",
        now - g_mountRelogProbeStarted, movementHeld ? 1 : 0,
        *(const float *)(p + 80), *(const float *)(p + 84), *(const float *)(p + 88),
        *(const float *)(p + 764), *(const float *)(p + 768), *(const float *)(p + 772),
        *(const unsigned int *)(p + 592), (unsigned int)*(const unsigned char *)(p + 614),
        *(const unsigned int *)(p + 636), (unsigned int)*(const unsigned char *)(p + 22960),
        position ? *((int *)position + 3) : -1, g_isMountRiding ? 1 : 0,
        g_isMountSummoning ? 1 : 0, g_mountStatsApplied ? 1 : 0,
        (int)g_mountRiderPhase);
}

// 0x006901E0: CGUIEffectWindow::FrameMove (Updates HUD continuous buff timer strings)
// Hide only the presentation text. The native duration getter (0x466780) also
// drives the cast guard at 0x413C30: returning zero there rejects even 0 remaining.
typedef void(__thiscall *t_sub_6901E0)(int *thisPtr);
static t_sub_6901E0 orig_sub_6901E0 = nullptr;

static void SuppressMountCountdownText(char *slot)
{
    // The HUD stores the full effect code, not the Skill.dat row index.
    if (slot && slot[0] && *(const uint32_t *)(slot + 96) == 0xAF1F2)
        slot[1104] = '\0';
}

static void __fastcall hk_sub_6901E0(int *thisPtr, void *edx)
{
    orig_sub_6901E0(thisPtr);
    void *pAvatar = *(void **)0x027BB9A0;
    if (!thisPtr || !pAvatar)
        return;

    // Match the native queue's allocated capacity instead of scanning 16 slots.
    typedef unsigned char(__thiscall *tBuffSlotCount)(void *, unsigned char);
    unsigned char slotCount = ((tBuffSlotCount)0x0068E630)(pAvatar, 0);
    for (int j = 0; j < 2; ++j)
    {
        char *slots = (char *)thisPtr[81 + j];
        if (!slots)
            continue;
        for (unsigned char k = 0; k < slotCount; ++k)
            SuppressMountCountdownText(slots + 1120 * k);
    }
}

// 0x00455B90: CPlayerProc::GetAnimationId
// Resolve the local dataset's MOUNTIDLE asset for the rider.
typedef int(__thiscall *t_sub_455B90)(void *thisPtr, unsigned int a2);
static t_sub_455B90 orig_sub_455B90 = nullptr;

typedef int(__thiscall *t_sub_456660)(void *, int);
static t_sub_456660 orig_sub_456660 = nullptr;

static int __fastcall hk_sub_456660(void *proc, void *edx, int motion)
{
    void *avatar = *(void **)0x027BB9A0;
    if (proc && avatar && *((void **)proc + 1) == avatar && motion == 0x40000002)
    {
        typedef void *(__thiscall *CurrentSkill)(void *);
        void *skill = ((CurrentSkill)0x00413E90)(avatar);
        if (IsMountSkillObject(skill))
        {
            // Resource category 7 retains AF222's MOUNTCALL from the source
            // assets. Remap only animation lookup; AF1F2 gameplay stays intact.
            int key = (*((unsigned char *)avatar + 16448) << 28) | 0x0F222FF0;
            typedef int(__thiscall *ResolveAnimation)(void *, unsigned char, int *);
            int animation = ((ResolveAnimation)0x004438F0)(avatar, 7, &key);
            MountNoLog("[MountSystem] MOUNTCALL: key=0x%08X loaded=%d", key, animation != 0);
            if (animation)
            {
                g_isMountSummoning = true;
                return animation;
            }
        }
    }
    return orig_sub_456660(proc, motion);
}

static int __fastcall hk_sub_455B90(void *thisPtr, void *edx, unsigned int motion)
{
    void *avatar = *(void **)0x027BB9A0;
    unsigned int keyBase = 0;
    if (thisPtr && avatar && *((void **)thisPtr + 1) == avatar && g_mountEquipObj)
    {
        if (g_mountRiderPhase != MountRiderPhase::None && avatar == g_mountTransitionOwner
            && *((unsigned int *)avatar + 2) == g_mountTransitionSerial && motion == 0x10000000)
            keyBase = g_mountRiderPhase == MountRiderPhase::MountOn ? 0x0221FFF0 : 0x0222FFF0;
        else if (g_isMountRiding && !g_isMountSummoning
            && (motion == 0x10000000 || motion == 0x10000001 || motion == 0))
            keyBase = 0x0220FFF0;
    }
    if (keyBase)
    {
        // Resolve actual local assets, without introducing unsupported 4.55 motions.
        int key = (*((unsigned char *)avatar + 16448) << 28) | keyBase;
        typedef int(__thiscall *ResolveAnimation)(void *, unsigned char, int *);
        int animation = ((ResolveAnimation)0x004438F0)(avatar, 0, &key);
        if (animation)
            return animation;
    }
    return orig_sub_455B90(thisPtr, motion);
}

// ─────────────────────────────────────────────────────────────────────────────
// 6. Phase 6: Conditional Mount Equip Stats & 3D Mesh / Animation / Particle Lifecycle
// ─────────────────────────────────────────────────────────────────────────────
// CloakItem record -> native CEquipObject mesh/ANI loaders.
static void *GetEquippedMountCItem()
{
    void *equipBoard = fn_sub_4F8FA0((void *)0x028A0128, 1u);
    if (!equipBoard)
        return nullptr;
    // Native CBoard lookup takes both pack and cell. 0x4F6470 is inside the
    // unrelated sub_4F63F0, not an equipment accessor.
    void *boardObj = fn_sub_4F6650(equipBoard, 0u, 15u);
    return boardObj ? fn_sub_41EEF0(boardObj) : nullptr;
}

typedef int(__thiscall *MountLinkUse)(void*, unsigned char, unsigned char);
static MountLinkUse g_originalMountLinkUse = nullptr;

// CLinkBoard::Use: native lookup uses a board-object ID. Slot15 is an
// additional equipment cell; resolve the linked CItem directly for this case.
static int __fastcall MountLinkUseHook(void* board, void*, unsigned char pack, unsigned char cell)
{
    void* object = fn_sub_4F6650(board, pack, cell);
    void* linkedItem = object ? fn_sub_41EEF0(object) : nullptr;
    if (linkedItem && IsMountItem(linkedItem) && linkedItem == GetEquippedMountCItem()) {
        void* equipment = fn_sub_4F8FA0((void*)0x028A0128, 1);
        if (equipment) {
            typedef int(__thiscall *Unequip)(void*, unsigned char);
            // Native auto-placement/full-bag checks and authoritative server
            // OffPart own removal, buff cancellation and mount cleanup.
            int result = ((Unequip)0x00471C70)(equipment, 15);
            MountNoLog("[MountSystem] Item-link mount unequip: serial=%u result=%d",
                (unsigned int)(unsigned short)fn_sub_40A8E0(linkedItem), result);
            return result;
        }
    }
    return g_originalMountLinkUse(board, pack, cell);
}

static void DestroyMountEquipObj()
{
    g_preparedMountItem = nullptr;
    if (g_mountEquipObj)
    {
        fn_sub_46F8E0(g_mountEquipObj);
        fn_sub_402780(g_mountEquipObj);
        free(g_mountEquipObj);
        g_mountEquipObj = nullptr;
    }
}

static void SpawnMountEquipObj(void *pCItem)
{
    DestroyMountEquipObj();
    void *pAvatar = *(void **)0x027BB9A0;
    if (!pAvatar || !pCItem)
        return;

    g_mountEquipObj = (char *)malloc(0x284);
    if (!g_mountEquipObj)
        return;
    memset(g_mountEquipObj, 0, 0x284);
    fn_sub_46FDA0(g_mountEquipObj);

    // 1. Bind owner CPlayer pointer at offset +588 (DWORD index 147), matching sub_457220
    *((void **)g_mountEquipObj + 147) = pAvatar;

    // 2. Create 3D Mesh & BBox via vtable+140 (sub_46FDE0 -> sub_46E260), matching sub_456FE0
    // Mount items reside in EDF Table 8 (CloakItem_fld). fn_sub_40FE40 returns KindClt (6 = Shield), not EDF Table ID!
    unsigned char tableCode = 8;
    uintptr_t row = fn_sub_404B70(pCItem);
    if (!row || SafeRead::IsBad((void *)row, 80))
    {
        DestroyMountEquipObj();
        return;
    }
    unsigned int itemIdx = *(unsigned int *)row;
    unsigned int modelDescriptor = *(unsigned int *)(row + 72);
    unsigned int raceSex = *((unsigned char *)pAvatar + 16448);
    if (!(*(int(__thiscall **)(char *, unsigned int, unsigned int))(*(uintptr_t *)g_mountEquipObj + 140))(
            g_mountEquipObj,
            tableCode,
            itemIdx | (raceSex << 28)))
    {
        MountNoLog("[MountSystem] SpawnMountEquipObj: mesh load failed item=%u model=0x%08X race=%u", itemIdx, modelDescriptor, raceSex);
        DestroyMountEquipObj();
        return;
    }

    // 3. Bind CItem* via vtable+144 (sub_46E450)
    (*(void(__thiscall **)(char *, void *))(*(uintptr_t *)g_mountEquipObj + 144))(g_mountEquipObj, pCItem);

    // The mount has its own ANI and no player bone resource. Do not copy the
    // character skeleton into it or reuse native Part 9's matrix storage.
    int mesh = *((int *)g_mountEquipObj + 149);
    g_mountFrameLogged = false;
    g_mountHasTravelSample = false;
    g_mountTravelling = false;
    g_mountRenderLogged = false;
    g_mountShadowLogged = false;
    g_mountAnimationState = 0;
    int animationLoaded = fn_sub_46F5B0(g_mountEquipObj, 0);
    MountNoLog("[MountSystem] Mount visual: item=%u model=0x%08X race=%u mesh=0x%08X ani=%d parts=%u flags=0x%08X",
        itemIdx, modelDescriptor, raceSex, mesh, animationLoaded,
        mesh ? *(unsigned int *)(mesh + 532) : 0, *((unsigned int *)g_mountEquipObj + 29));
    if (!mesh || !animationLoaded)
    {
        DestroyMountEquipObj();
        return;
    }
    // Match native equipment scale; standalone mount keeps its own animation matrices.
    *((float *)g_mountEquipObj + 60) = *((float *)pAvatar + 60);

    // Initial lighting state copy (+288, 0x44 bytes, matching sub_457770)
    memcpy(g_mountEquipObj + 288, (char *)pAvatar + 288, 0x44u);
    g_preparedMountItem = pCItem;

    // Keep +592 as the actual race/gender set by the native loader. It is also
    // used by the mount ANI/EFF lookups, not a mechanical/organic render switch.
}

static void RefreshMountAnimation(void *avatar)
{
    // CPlayer vtable+184 is SetMotion (sub_4500A0). Preserve the current
    // motion, including death/combat states; only re-resolve its animation.
    // sub_442ED0 instead sets status bits at +636 and must not receive a motion ID.
    if (avatar)
    {
        unsigned int motion = *((unsigned int *)avatar + 148);
        if (motion != 0x10000000 && motion != 0x10000001)
            return;
        typedef void(__thiscall *SetMotion)(void *, unsigned int, int);
        // a3=0 bypasses sub_4501E0's unchanged-motion early return.
        (*(SetMotion *)(*(uintptr_t *)avatar + 184))(avatar, motion, 0);
    }
}

static void SetMountAnimationLoop(void *object, bool enabled)
{
    // Object flag +116 bit256 controls animation looping. This is NOT the
    // character status bitmask at +636 (sub_442ED0 must never be used here).
    typedef void(__thiscall *SetFlag)(void *, int);
    (*(SetFlag *)(*(uintptr_t *)object + (enabled ? 52 : 56)))(object, 256);
}

static void CancelMountRiderTransition(void *avatar)
{
    if (g_mountRiderPhase == MountRiderPhase::None)
        return;
    if (avatar && avatar == g_mountTransitionOwner &&
        *((unsigned int *)avatar + 2) == g_mountTransitionSerial)
        SetMountAnimationLoop(avatar, g_mountSavedRiderLoop);
    if (g_mountEquipObj)
        SetMountAnimationLoop(g_mountEquipObj, g_mountSavedMeshLoop);
    g_mountRiderPhase = MountRiderPhase::None;
    g_mountTransitionOwner = nullptr;
    g_mountWaitForMeshAnimation = false;
}

static bool BeginMountRiderTransition(void *avatar, MountRiderPhase phase)
{
    if (!avatar || !g_mountEquipObj)
        return false;
    unsigned int motion = *((unsigned int *)avatar + 148);
    if (motion != 0x10000000 && motion != 0x10000001)
        return false;
    unsigned int key = (*((unsigned char *)avatar + 16448) << 28)
        | (phase == MountRiderPhase::MountOn ? 0x0221FFF0u : 0x0222FFF0u);
    typedef int(__thiscall *FindAnimation)(void *, unsigned int, unsigned int);
    void *cache = *(void **)0x027BB9C8;
    if (!cache || !((FindAnimation)0x005BE3F0)(cache, 0, key))
    {
        MountNoLog("[MountSystem] Rider transition asset missing: key=0x%08X", key);
        return false;
    }
    CancelMountRiderTransition(avatar);
    g_mountSavedRiderLoop = (*((unsigned int *)avatar + 29) & 256) != 0;
    g_mountSavedMeshLoop = (*((unsigned int *)g_mountEquipObj + 29) & 256) != 0;
    g_mountTransitionOwner = avatar;
    g_mountTransitionSerial = *((unsigned int *)avatar + 2);
    g_mountTransitionStarted = timeGetTime();
    g_mountRiderPhase = phase;
    typedef void(__thiscall *SetMotion)(void *, unsigned int, int);
    (*(SetMotion *)(*(uintptr_t *)avatar + 184))(avatar, 0x10000000, 0);
    SetMountAnimationLoop(avatar, false);
    int meshState = phase == MountRiderPhase::MountOn ? 4 : 5;
    int loaded = fn_sub_46F5B0(g_mountEquipObj, meshState);
    g_mountAnimationState = meshState;
    g_mountWaitForMeshAnimation = loaded && *((int *)g_mountEquipObj + 36) == meshState;
    if (g_mountWaitForMeshAnimation)
        SetMountAnimationLoop(g_mountEquipObj, false);
    MountNoLog("[MountSystem] %s started: key=0x%08X vehicle=%s loaded=%d",
        phase == MountRiderPhase::MountOn ? "MOUNTON" : "MOUNTOFF", key,
        meshState == 4 ? "USE" : "UNUSE", (int)g_mountWaitForMeshAnimation);
    return true;
}

static void ProcessMountRiderTransition(void *playerProc)
{
    if (g_mountRiderPhase == MountRiderPhase::None)
        return;
    void *avatar = *(void **)0x027BB9A0;
    if (!avatar || avatar != g_mountTransitionOwner ||
        *((unsigned int *)avatar + 2) != g_mountTransitionSerial)
    {
        CancelMountRiderTransition(nullptr);
        DestroyMountEquipObj();
        g_isMountRiding = false;
        g_mountStatsApplied = false;
        g_mountBuffCode = 0;
        return;
    }
    if (!playerProc || *((void **)playerProc + 1) != avatar)
        return;
    unsigned int motion = *((unsigned int *)avatar + 148);
    typedef int(__thiscall *IsPlaying)(void *);
    bool riderPlaying = ((IsPlaying)0x00406B00)((char *)avatar + 140) != 0;
    bool meshPlaying = g_mountWaitForMeshAnimation && g_mountEquipObj
        && ((IsPlaying)0x00406B00)(g_mountEquipObj + 140) != 0;
    bool interrupted = motion != 0x10000000;
    bool timedOut = (DWORD)(timeGetTime() - g_mountTransitionStarted) > 10000;
    if (!interrupted && !timedOut && (riderPlaying || meshPlaying))
        return;
    MountRiderPhase completed = g_mountRiderPhase;
    CancelMountRiderTransition(avatar);
    if (completed == MountRiderPhase::MountOff)
        DestroyMountEquipObj();
    else if (g_mountEquipObj)
    {
        fn_sub_46F5B0(g_mountEquipObj, 0);
        g_mountAnimationState = 0;
    }
    MountNoLog("[MountSystem] %s finished: interrupted=%d timeout=%d",
        completed == MountRiderPhase::MountOn ? "MOUNTON" : "MOUNTOFF", (int)interrupted, (int)timedOut);
    RefreshMountAnimation(avatar);
}

// ─────────────────────────────────────────────────────────────────────────────
// Rider Height Offset Calculation (CCR 4.55 Parity: sub_44B6E0)
// ─────────────────────────────────────────────────────────────────────────────
// In CCR 4.55 (RF_Online_455.bin.c line 179482, sub_44B6E0), mount saddle elevation
// is scaled per character race to ensure the rider's hips align with the mount saddle:
//   case 0: return 5.8f; // Bellato Pria
//   case 1: return 5.8f; // Bellato Wanita
//   case 2: return 5.0f; // Cora Pria
//   case 3: return 5.0f; // Cora Wanita
//   case 4: return 8.0f; // Accretia
//   default: return 8.0f;
static float GetMountHeightOffset(void *pAvatar)
{
    if (!pAvatar)
        return 8.0f;

    unsigned char raceSex = *((unsigned char *)pAvatar + 16448);
    switch (raceSex)
    {
    case 0: return 5.8f; // Bellato Pria
    case 1: return 5.8f; // Bellato Wanita
    case 2: return 5.0f; // Cora Pria
    case 3: return 5.0f; // Cora Wanita
    case 4: return 8.0f; // Accretia
    default: return 8.0f;
    }
}

static void StartMountRiding(unsigned short wBuffCode)
{
    void *pAvatar = *(void **)0x027BB9A0;
    void *pCItem = GetEquippedMountCItem();
    if (!pAvatar || !pCItem || !IsMountItem(pCItem))
        return;

    if (g_isMountRiding)
        return;
    CancelMountRiderTransition(pAvatar);
    // A new mount activation supersedes any queued reset from an earlier cancel.
    g_mountMovementResetOwner = nullptr;
    g_isMountRiding = true;
    g_mountBuffCode = wBuffCode;

    if (!g_mountStatsApplied)
    {
        float *pStat = fn_sub_418C70(pAvatar);
        if (pStat)
        {
            fn_sub_4461F0(pStat, pCItem, 1);
            g_mountStatsApplied = true;
        }
    }

    // Elevate local avatar to mount saddle height (CCR 4.55 parity: sub_46D9E0 line 198522)
    float fOffset = GetMountHeightOffset(pAvatar);
    typedef void(__thiscall *t_SetHeightY)(void *thisPtr, float newY, int a3);
    t_SetHeightY fn_SetHeightY = (t_SetHeightY)(*(uintptr_t *)(*(uintptr_t *)pAvatar + 72));
    float currentY = *((float *)pAvatar + 21);
    fn_SetHeightY(pAvatar, currentY + fOffset, 1);

    if (!g_mountEquipObj || g_preparedMountItem != pCItem)
        SpawnMountEquipObj(pCItem);

    if (!BeginMountRiderTransition(pAvatar, MountRiderPhase::MountOn))
        RefreshMountAnimation(pAvatar);
}

static void StopMountRiding(bool bRemoveStats, void *pExplicitCItem = nullptr)
{
    if (g_mountRiderPhase == MountRiderPhase::MountOff && bRemoveStats && !pExplicitCItem)
        return; // Duplicate native removal must not restart MOUNTOFF.
    if (!g_isMountRiding && !g_mountEquipObj && !g_mountStatsApplied)
        return;
    MountNoLog("[MountSystem] Stop riding: removeStats=%d", bRemoveStats);
    void *pAvatar = *(void **)0x027BB9A0;
    void *pCItem = pExplicitCItem ? pExplicitCItem : GetEquippedMountCItem();

    if (bRemoveStats && g_mountStatsApplied && pAvatar && pCItem)
    {
        float *pStat = fn_sub_418C70(pAvatar);
        if (pStat)
            fn_sub_4461F0(pStat, pCItem, 0);
    }
    g_mountStatsApplied = false;

    // Restore avatar vertical height if we were riding (CCR 4.55 parity: sub_46D9E0 line 198531)
    bool wasRiding = g_isMountRiding;
    g_isMountRiding = false;
    g_isMountSummoning = false;
    g_mountBuffCode = 0;

    if (wasRiding && pAvatar)
    {
        float fOffset = GetMountHeightOffset(pAvatar);
        typedef void(__thiscall *t_SetHeightY)(void *thisPtr, float newY, int a3);
        t_SetHeightY fn_SetHeightY = (t_SetHeightY)(*(uintptr_t *)(*(uintptr_t *)pAvatar + 72));
        float currentY = *((float *)pAvatar + 21);
        fn_SetHeightY(pAvatar, currentY - fOffset, 1);
    }

    CancelMountRiderTransition(pAvatar);
    if (!wasRiding || !bRemoveStats || pExplicitCItem ||
        !BeginMountRiderTransition(pAvatar, MountRiderPhase::MountOff))
    {
        DestroyMountEquipObj();
        RefreshMountAnimation(pAvatar);
    }
    if (!bRemoveStats)
        g_mountMovementResetOwner = nullptr;

    if (wasRiding && bRemoveStats && pAvatar)
    {
        // Effect removal calls this before the native buff list is compacted.
        // Defer the network/controller transition until the next player frame.
        g_mountMovementResetOwner = pAvatar;
        g_mountMovementResetSerial = *((unsigned int *)pAvatar + 2);
    }
}

static void ResetClientMountSessionState()
{
    CancelMountRiderTransition(nullptr);
    DestroyMountEquipObj();
    g_isMountRiding = false;
    g_isMountSummoning = false;
    g_mountStatsApplied = false;
    g_mountBuffCode = 0;
    g_mountMovementResetOwner = nullptr;
    g_mountMovementResetSerial = 0;
    g_hasPendingMountLinkBoard = false;
    memset(g_pendingMountLinkBoard, 0xFF, sizeof(g_pendingMountLinkBoard));
}

static void ProcessMountMovementReset(void *playerProc)
{
    if (!g_mountMovementResetOwner)
        return;
    void *avatar = *(void **)0x027BB9A0;
    if (!avatar || avatar != g_mountMovementResetOwner ||
        *((unsigned int *)avatar + 2) != g_mountMovementResetSerial)
    {
        g_mountMovementResetOwner = nullptr;
        return;
    }
    if (!playerProc || *((void **)playerProc + 1) != avatar)
        return;

    if (g_mountRiderPhase != MountRiderPhase::None)
        return; // Finish MOUNTOFF/UNUSE before the native stop rebinds idle.

    // Clear before calling native code: it may re-enter frame/effect callbacks.
    g_mountMovementResetOwner = nullptr;
    unsigned int motion = *((unsigned int *)avatar + 148);
    if (g_isMountRiding || g_isMountSummoning ||
        (motion != 0x10000000 && motion != 0x10000001))
        return;

    void *network = *(void **)0x027BB994;
    void *position = network ? (void *)fn_sub_553E80(network, 0) : nullptr;
    if (!position)
        return;

    // Native CNetMsgProcessor_Position::PositionMsg_PlayerStop_clzo clears
    // its active-move latch, sends the ground position if moving, and changes
    // locomotion to idle. A new WASD/click input can then start a fresh move.
    // Do not clear status flags or imitate a Cloak Booster cancellation.
    int wasMoving = *((int *)position + 3);
    typedef int(__thiscall *StopPosition)(void *, int);
    int sent = ((StopPosition)0x005A0790)(position, 1);
    MountNoLog("[MountSystem] Dismount movement reset: motion=0x%08X mode=%u moving=%d->%d stop=%d",
        motion, (unsigned int)*((unsigned char *)avatar + 614), wasMoving,
        *((int *)position + 3), sent);
}

// 0x0046E260 (2 args), 0x0046F9B0 (1 arg), 0x0046F690 (1 arg): CCR 4.55 Model Descriptor Race Normalization for Group 8 (Mount)
typedef int(__thiscall *t_sub_46E260)(void *thisPtr, unsigned char a2, unsigned int a3);
typedef int(__thiscall *t_sub_46F9B0)(void *thisPtr, int a2);
typedef void(__thiscall *t_sub_46F690)(void *thisPtr, int a2);

static t_sub_46E260 orig_sub_46E260 = nullptr;
static t_sub_46F9B0 orig_sub_46F9B0 = nullptr;
static t_sub_46F690 orig_sub_46F690 = nullptr;

static int __fastcall hk_sub_46E260(void *thisPtr, void *edx, unsigned char a2, unsigned int a3)
{
    // In sub_46E260 (line 191344), sub_46E4C0(thisPtr) is not set yet; it looks up the EDF row via sub_5DC080
    void *tblMgr = *(void **)0x027BB9D4;
    void *row = tblMgr ? fn_sub_5DC080(tblMgr, a2, a3 & 0xFFFFFFFu) : nullptr;
    if (row && !SafeRead::IsBad(row, 80))
    {
        unsigned int *pModel = (unsigned int *)((char *)row + 72);
        unsigned int origModel = *pModel;
        if (IsMountDescriptor(origModel) && !SafeRead::IsBadWrite(pModel, 4))
        {
            unsigned int raceSex = (a3 & 0xF0000000u) >> 28;
            if (raceSex > 4)
            {
                void *pAvatar = *(void **)0x027BB9A0;
                if (pAvatar)
                    raceSex = *((unsigned char *)pAvatar + 16448);
            }
            *pModel = (origModel & 0xFF0FFFFFu) | (raceSex << 20);
            int ret = orig_sub_46E260(thisPtr, a2, a3);
            *pModel = origModel;
            return ret;
        }
    }
    return orig_sub_46E260(thisPtr, a2, a3);
}

static int __fastcall hk_sub_46F9B0(void *thisPtr, void *edx, int a2)
{
    void *row = fn_sub_46E4C0(thisPtr);
    if (row && !SafeRead::IsBad(row, 80))
    {
        unsigned int *pModel = (unsigned int *)((char *)row + 72);
        unsigned int origModel = *pModel;
        if (IsMountDescriptor(origModel) && !SafeRead::IsBadWrite(pModel, 4))
        {
            unsigned int raceSex = *((unsigned char *)thisPtr + 592);
            if (raceSex > 4)
            {
                void *pAvatar = *(void **)0x027BB9A0;
                if (pAvatar)
                    raceSex = *((unsigned char *)pAvatar + 16448);
            }
            *pModel = (origModel & 0xFF0FFFFFu) | (raceSex << 20);
            int ret = orig_sub_46F9B0(thisPtr, a2);
            *pModel = origModel;
            return ret;
        }
    }
    return orig_sub_46F9B0(thisPtr, a2);
}

static void __fastcall hk_sub_46F690(void *thisPtr, void *edx, int a2)
{
    void *row = fn_sub_46E4C0(thisPtr);
    if (row && !SafeRead::IsBad(row, 80))
    {
        unsigned int *pModel = (unsigned int *)((char *)row + 72);
        unsigned int origModel = *pModel;
        if (IsMountDescriptor(origModel) && !SafeRead::IsBadWrite(pModel, 4))
        {
            unsigned int raceSex = *((unsigned char *)thisPtr + 592);
            if (raceSex > 4)
            {
                void *pAvatar = *(void **)0x027BB9A0;
                if (pAvatar)
                    raceSex = *((unsigned char *)pAvatar + 16448);
            }
            *pModel = (origModel & 0xFF0FFFFFu) | (raceSex << 20);
            orig_sub_46F690(thisPtr, a2);
            *pModel = origModel;
            return;
        }
    }
    orig_sub_46F690(thisPtr, a2);
}

// 0x004715F0 & 0x00471750: CEquipBoard::Add / Remove (Handle Slot 15 directly without reading byte_A9D24C[15])
typedef int(__thiscall *t_sub_4715F0)(void *thisPtr, unsigned char a2, unsigned char a3, void *a4);
typedef int(__thiscall *t_sub_471750)(void *thisPtr, unsigned char a2, unsigned char a3, void *a4);

static t_sub_4715F0 orig_sub_4715F0 = nullptr;
static t_sub_471750 orig_sub_471750 = nullptr;

static int __fastcall hk_sub_4715F0(void *thisPtr, void *edx, unsigned char a2, unsigned char a3, void *a4)
{
    if (a3 == 15)
    {
        if (!fn_sub_479200(thisPtr, a2, a3, (int)a4))
            return 0;

        void *pCItem = a4 ? fn_sub_41EEF0(a4) : nullptr;
        if (g_isMountRiding && pCItem)
        {
            void *pAvatar = *(void **)0x027BB9A0;
            if (pAvatar && !g_mountStatsApplied)
            {
                float *pStat = fn_sub_418C70(pAvatar);
                if (pStat)
                {
                    fn_sub_4461F0(pStat, pCItem, 1);
                    g_mountStatsApplied = true;
                }
            }
            SpawnMountEquipObj(pCItem);
        }

        if (a4)
        {
            int v7 = fn_sub_408510(a4);
            fn_sub_634100((char *)thisPtr + 36, 0x3325u, v7);
        }
        fn_sub_4723C0(thisPtr);
        hk_sub_48F650();
        return 1;
    }
    return orig_sub_4715F0(thisPtr, a2, a3, a4);
}

static int __fastcall hk_sub_471750(void *thisPtr, void *edx, unsigned char a2, unsigned char a3, void *a4)
{
    if (a3 == 15)
    {
        void *pSlot15CItem = a4 ? fn_sub_41EEF0(a4) : GetEquippedMountCItem();
        if (g_isMountRiding)
            StopMountRiding(true, pSlot15CItem);

        fn_sub_4793F0(thisPtr, a2, a3, (int)a4);
        fn_sub_4723C0(thisPtr);
        hk_sub_48F650();
        return 1;
    }
    return orig_sub_471750(thisPtr, a2, a3, a4);
}

// 0x0057F770 (AddEffect), 0x0057F850 (DelEffect), 0x0057D590 (CSFInvokeInfo::Invoke)
typedef int(__thiscall *t_sub_57F770)(void *thisPtr, int a2);
typedef void(__thiscall *t_sub_57F850)(void *thisPtr, unsigned short *a2);
typedef int(__thiscall *t_sub_57D590)(unsigned char *thisPtr);
typedef int(__thiscall *t_sub_44FEE0)(void *pPlayer, int part, int state);

static t_sub_57F770 orig_sub_57F770 = nullptr;
static t_sub_57F850 orig_sub_57F850 = nullptr;
static t_sub_57D590 orig_sub_57D590 = nullptr;
static t_sub_44FEE0 orig_sub_44FEE0 = nullptr;
static t_sub_44FEE0 fn_sub_44FEE0 = (t_sub_44FEE0)0x0044FEE0;

// 0x0044FEE0: CPlayer::SetPartState
// Part 8 is Cloak. State 4/5 triggers Jetpack flight stance and flame particles.
// When riding a Mount, suppress Cloak state 4/5 so booster animations/flames never execute!
static int __fastcall hk_sub_44FEE0(void *thisPtr, void *edx, int part, int state)
{
    if (part == 8 && (state == 4 || state == 5)
        && ((thisPtr == *(void **)0x027BB9A0 && g_isMountRiding) || thisPtr == g_mountInvokingCaster))
    {
        return 0; // Completely block Cloak flight stance/particles while mounted!
    }
    return orig_sub_44FEE0 ? orig_sub_44FEE0(thisPtr, part, state) : 0;
}

static void __fastcall hk_sub_57F850(void *thisPtr, void *edx, unsigned short *a2)
{
    if (a2)
    {
        unsigned short wCode = *a2;
        unsigned int effClass = (wCode >> 12) & 0xFu;
        unsigned int effIdx = wCode & 0xFFFu;
        if (effClass == 0 && IsMountSkillIndex(effIdx))
        {
            void *pAvatar = *(void **)0x027BB9A0;
            unsigned int dwSerial = *(unsigned int *)(a2 + 1);
            if (pAvatar && fn_sub_46F8B0(pAvatar, dwSerial))
            {
                StopMountRiding(true);
                // Remove buff icon from local player without triggering Cloak Slot 8 state 5
                fn_sub_4432C0(pAvatar, wCode, 1u, 0);
                return;
            }
        }
    }
    orig_sub_57F850(thisPtr, a2);
}

static int __fastcall hk_sub_57D590(unsigned char *thisPtr, void *edx)
{
    void *previousCaster = g_mountInvokingCaster;
    if (thisPtr && !thisPtr[0] && !thisPtr[1]
        && IsMountSkillIndex(*(unsigned int *)(thisPtr + 4)))
        g_mountInvokingCaster = *(void **)(thisPtr + 28);
    // Keep the native Skill type. The effect-list callback owns activation.
    int result = orig_sub_57D590(thisPtr);
    g_mountInvokingCaster = previousCaster;
    return result;
}

typedef void(__thiscall *t_sub_4449F0)(float *, unsigned char *, int);
static t_sub_4449F0 orig_sub_4449F0 = nullptr;

static void __fastcall hk_sub_4449F0(float *stats, void *edx, unsigned char *effect, int add)
{
    void *avatar = *(void **)0x027BB9A0;
    bool mount = avatar && stats == fn_sub_418C70(avatar) && IsMountSkillObject(effect);
    orig_sub_4449F0(stats, effect, add);
    if (mount)
    {
        if (add)
        {
            // If the avatar is currently casting MOUNTCALL (motion 0x40000002),
            // defer spawning the mount until MOUNTCALL finishes, matching CCR 4.55 behavior.
            unsigned int currentMotion = avatar ? *((unsigned int *)avatar + 148) : 0;
            if (g_isMountSummoning || currentMotion == 0x40000002)
            {
                g_isMountSummoning = true;
                g_mountBuffCode = 48;
                g_mountPreparationAttempted = false;
                MountNoLog("[MountSystem] MOUNTCALL in progress (motion=0x%08X); deferring mount spawn.", currentMotion);
            }
            else
            {
                StartMountRiding(48);
            }
        }
        else
        {
            g_isMountSummoning = false;
            StopMountRiding(true);
        }
    }
}

// 0x00454110 (CPlayerProc::FrameMove) & 0x00454350 (CPlayerProc::Render)
// Note: In 4.15 (lines 176867-177005 of RF_Online_415.bin.c), `thisPtr` is `CPlayerProc*`
// and `*((void **)thisPtr + 1)` (`*(_DWORD *)(this + 4)`) is the owner `CPlayer*`!
typedef void(__thiscall *t_sub_454110)(void *thisPtr);
typedef void(__thiscall *t_sub_454350)(void *thisPtr, int a2);

static t_sub_454110 orig_sub_454110 = nullptr;
static t_sub_454350 orig_sub_454350 = nullptr;

using PlayerShadow = int(__thiscall *)(void *);
using ShadowFraming = int(__cdecl *)(const float *, float *, float *);
static PlayerShadow originalPlayerShadow = nullptr;
static ShadowFraming originalShadowFraming = nullptr;

// Stage G Rev4: Single fast-path check for 500x/frame per-actor hooks when local mount system is idle.
static __forceinline bool IsMountRuntimeIdle() noexcept
{
    return !g_isMountRiding &&
           g_mountRiderPhase == MountRiderPhase::None &&
           !g_mountMovementResetOwner &&
           !g_isMountSummoning;
}

static bool HasMountShadow(const void *avatar)
{
    return avatar && g_mountEquipObj && (g_isMountRiding || g_mountRiderPhase == MountRiderPhase::MountOff)
        && avatar == *reinterpret_cast<void **>(0x027BB9A0)
        && avatar == *reinterpret_cast<void **>(g_mountEquipObj + 588)
        && *reinterpret_cast<void **>(g_mountEquipObj + 596);
}

// The player shadow camera and the terrain receiver share this scale. Only
// widen the local player's capture in sub_770D10, where wide fins can clip.
static int __cdecl MountShadowFraming(const float *bounds, float *scale, float *offset)
{
    const int result = originalShadowFraming(bounds, scale, offset);
    if (reinterpret_cast<uintptr_t>(_ReturnAddress()) != 0x00770F26 ||
        !HasMountShadow(*reinterpret_cast<void **>(0x027BB9A0)))
        return result;
    using LocalBounds = int(__thiscall *)(void *, float *, int);
    float box[7]{};
    if (reinterpret_cast<LocalBounds>(0x0075F8C0)(g_mountEquipObj, box, 1))
    {
        const float halfX = (std::max)(std::abs(box[0]), std::abs(box[3]));
        const float halfZ = (std::max)(std::abs(box[2]), std::abs(box[5]));
        const float radius = std::hypot(halfX, halfZ) * std::abs(*reinterpret_cast<float *>(g_mountEquipObj + 240));
        // sub_7716C0 projects about 37.8 world units per unit of scale.
        // Leave a margin for wing motion around the bind-pose bounds.
        if (std::isfinite(radius))
            *scale = (std::max)(*scale, radius / 16.0f);
    }
    return result;
}

static int __fastcall DrawMountedPlayerShadow(char *avatar, void *)
{
    const int result = originalPlayerShadow(avatar);
    if (IsMountRuntimeIdle() || !HasMountShadow(avatar))
        return result;
    void *renderer = *reinterpret_cast<void **>(0x027BB9B0);
    if (!renderer)
        return result;
    // Match sub_918900's scale, Z rotation and RF-to-world Y/Z swap.
    // sub_9188C0 accepts that matrix with a mount-to-rider translation and
    // draws the already posed mesh into the currently bound shadow target.
    const float scale = *reinterpret_cast<float *>(g_mountEquipObj + 240);
    const float radians = (180.0f - *reinterpret_cast<float *>(g_mountEquipObj + 108)) * 0.01745329252f;
    const float c = std::cos(radians) * scale;
    const float s = std::sin(radians) * scale;
    const float *mountPos = reinterpret_cast<float *>(g_mountEquipObj + 80);
    const float *riderPos = reinterpret_cast<float *>(avatar + 80);
    const float matrix[16] = {
        c, 0, s, 0, -s, 0, c, 0, 0, scale, 0, 0,
        mountPos[0]-riderPos[0], mountPos[1]-riderPos[1], mountPos[2]-riderPos[2], 1
    };
    using DrawShadowMesh = void(__thiscall *)(void *, void *, const float *);
    reinterpret_cast<DrawShadowMesh>(0x009188C0)(
        renderer, *reinterpret_cast<void **>(g_mountEquipObj + 596), matrix);
    if (!g_mountShadowLogged)
    {
        g_mountShadowLogged = true;
        Core::Log("[MountSystem] Local mount mesh submitted to player ground shadow.");
    }
    return result;
}

static int AdvanceMountVisual(char *object)
{
    // Match sub_4546F0: object update, then evaluate ANI at the current time.
    // +32 alone only updates movement/particles. +28 -> sub_470580 ->
    // sub_46F450/sub_75ED30 evaluates the mesh pose and submits it to the engine.
    if (g_mountRiderPhase != MountRiderPhase::None)
    {
        // sub_46FE20 would interpret USE/UNUSE as Cloak Booster transitions
        // and adjust the rider's height again. Keep only its base update here.
        typedef void(__thiscall *UpdateObject)(void *);
        ((UpdateObject)0x0046F4C0)(object);
    }
    else
        (*(void(__thiscall **)(char *))(*(uintptr_t *)object + 32))(object);
    return (*(int(__thiscall **)(char *, int))(*(uintptr_t *)object + 28))(object, -1);
}

static void __fastcall hk_sub_454110(void *thisPtr, void *edx)
{
    if (IsMountRuntimeIdle() && !g_mountRelogProbeArmed)
    {
        orig_sub_454110(thisPtr);
        return;
    }
    ProcessMountRiderTransition(thisPtr);
    ProcessMountMovementReset(thisPtr);
    orig_sub_454110(thisPtr);
    void *pAvatar = *(void **)0x027BB9A0;
    if (pAvatar && thisPtr && *((void **)thisPtr + 1) == pAvatar)
    {
        SampleMountRelogProbe(pAvatar);
        unsigned int currentMotion = *((unsigned int *)pAvatar + 148);

        if (g_isMountSummoning && g_mountBuffCode && currentMotion == 0x40000002 &&
            !g_mountEquipObj && !g_mountPreparationAttempted)
        {
            g_mountPreparationAttempted = true;
            void *item = GetEquippedMountCItem();
            if (item && IsMountItem(item))
            {
                SpawnMountEquipObj(item);
                if (g_mountEquipObj)
                {
                    fn_sub_46F5B0(g_mountEquipObj, 4);
                    fn_sub_46F5B0(g_mountEquipObj, 0);
                    int key = (*((unsigned char *)pAvatar + 16448) << 28) | 0x0221FFF0;
                    typedef int(__thiscall *ResolveAnimation)(void *, unsigned char, int *);
                    ((ResolveAnimation)0x004438F0)(pAvatar, 0, &key);
                    MountNoLog("[MountSystem] Mount resources prepared during MOUNTCALL.");
                }
            }
        }

        // CCR 4.55 Sequencing: If summon casting just finished and buff is confirmed, transition to riding!
        if (g_isMountSummoning && currentMotion != 0x40000002)
        {
            g_isMountSummoning = false;
            if (g_mountBuffCode)
            {
                MountNoLog("[MountSystem] MOUNTCALL completed (motion=0x%08X). Spawning mount & elevating rider.", currentMotion);
                StartMountRiding(g_mountBuffCode);
            }
            else
            {
                DestroyMountEquipObj();
                MountNoLog("[MountSystem] MOUNTCALL ended without active buff; ignoring spawn.");
            }
        }

        if ((g_isMountRiding || g_mountRiderPhase == MountRiderPhase::MountOff) && g_mountEquipObj)
        {
            int mountMesh = *((int *)g_mountEquipObj + 149);
            if (mountMesh)
            {
                // Mount ANI owns its matrices; native Part 9 belongs to other equipment.
                if (g_isMountRiding && !HasValidEquippedMount())
                {
                    StopMountRiding(true);
                    return;
                }
                *((float *)g_mountEquipObj + 60) = *((float *)pAvatar + 60);
                int state = currentMotion == 0x10000001 ? 6 : 0;
                if (g_mountRiderPhase == MountRiderPhase::None && state != g_mountAnimationState)
                {
                    fn_sub_46F5B0(g_mountEquipObj, state);
                    g_mountAnimationState = state;
                }

                // Sync Mount position & rotation with local CPlayer (matching sub_4546F0 lines 177092-177099)
                float *pPos = (float *)((char *)pAvatar + 80);
                SampleMountTravel(pPos);
                float fRot = *(float *)((char *)pAvatar + 108);

                // Place mount at ground level (Avatar Y - Saddle Height Offset)
                // matching CCR 4.55 line 181927 (flt_C0D7C0 = flt_C0D7B4 - v5)
                float mountPos[3];
                mountPos[0] = pPos[0];
                mountPos[1] = pPos[1] - (g_isMountRiding ? GetMountHeightOffset(pAvatar) : 0.0f);
                mountPos[2] = pPos[2];

                (*(void(__thiscall **)(char *, float *, int, int))(*(uintptr_t *)g_mountEquipObj + 76))(g_mountEquipObj, mountPos, 1, 0);
                (*(void(__thiscall **)(char *, float, float, float))(*(uintptr_t *)g_mountEquipObj + 88))(g_mountEquipObj, fRot, 0.0f, 12.0f);

            int posed = AdvanceMountVisual(g_mountEquipObj);

            // Copy lighting state from CPlayer (+288, 0x44 bytes, matching sub_457770)
            memcpy(g_mountEquipObj + 288, (char *)pAvatar + 288, 0x44u);

            // Solid pass uses the object's position/rotation (native sub_454110).
            int drawn = (*(int(__thiscall **)(char *))(*(uintptr_t *)g_mountEquipObj + 24))(g_mountEquipObj);
            // The alpha pass belongs to hk_sub_454350, which receives the real
            // render matrix. Passing 0 here reaches D3DXMatrixMultiply with null.

            if (!g_mountFrameLogged)
            {
                g_mountFrameLogged = true;
                MountNoLog("[MountSystem] Mesh frame: race=%u parts=%u data=0x%08X posed=%d draw=%d scale=%.3f pos=(%.2f,%.2f,%.2f)",
                    (unsigned int)*(unsigned char *)(g_mountEquipObj + 592),
                    *(unsigned int *)(mountMesh + 532), *(unsigned int *)(mountMesh + 260), posed, drawn,
                    *((float *)g_mountEquipObj + 60), mountPos[0], mountPos[1], mountPos[2]);
            }
        }
    }
    }
}

static void __fastcall hk_sub_454350(void *thisPtr, void *edx, int a2)
{
    orig_sub_454350(thisPtr, a2);
    if (IsMountRuntimeIdle())
        return;
    void *pAvatar = *(void **)0x027BB9A0;
    if (pAvatar && thisPtr && *((void **)thisPtr + 1) == pAvatar
        && (g_isMountRiding || g_mountRiderPhase == MountRiderPhase::MountOff) && g_mountEquipObj && a2)
    {
        int mountMesh = *((int *)g_mountEquipObj + 149);
        if (mountMesh)
        {
            // Copy lighting state from CPlayer (+288, 0x44 bytes, matching sub_457770)
            memcpy(g_mountEquipObj + 288, (char *)pAvatar + 288, 0x44u);
            // Render Mount 3D mesh & particle attachments (vtable+148 = sub_4701C0)
            int drawn = (*(int(__thiscall **)(char *, int))(*(uintptr_t *)g_mountEquipObj + 148))(g_mountEquipObj, a2);
            if (!g_mountRenderLogged)
            {
                g_mountRenderLogged = true;
                MountNoLog("[MountSystem] Mesh render: draw=%d flags=0x%08X", drawn,
                    *((unsigned int *)g_mountEquipObj + 29));
            }
        }
    }
}

// ─────────────────────────────────────────────────────────────────────────────
// Terrain Clamping & Vertical Height Offset Hook (CCR 4.55 Parity: sub_4429F0 / vtable+72)
// ─────────────────────────────────────────────────────────────────────────────
// In CCR 4.15 (RF_Online_415.bin.c line 167790, sub_4429F0), vtable+72 sets character Y position.
// When terrain follow (sub_760330) updates avatar height every frame, it passes a3 = 0.
// In CCR 4.55 (RF_Online_455.bin.c lines 616434, 616480, 616540), when mount mode is active (sub_407610 == 4),
// CCR adds sub_44B6E0 saddle offset to terrain surface Y so the avatar sits on the mount saddle
// and does not get clamped down to ground level when moving.
typedef float *(__thiscall *t_sub_4429F0)(float *thisPtr, float a2, int a3);
static t_sub_4429F0 orig_sub_4429F0 = nullptr;

static float *__fastcall hk_sub_4429F0(float *thisPtr, void *edx, float a2, int a3)
{
    if (IsMountRuntimeIdle())
        return orig_sub_4429F0(thisPtr, a2, a3);
    void *pAvatar = *(void **)0x027BB9A0;
    if (thisPtr && pAvatar && (void *)thisPtr == pAvatar && g_isMountRiding && !g_isMountSummoning)
    {
        // a3 == 0 is terrain clamp from sub_760330; add saddle elevation so character remains seated
        if (a3 == 0)
        {
            a2 += GetMountHeightOffset(pAvatar);
        }
    }
    return orig_sub_4429F0(thisPtr, a2, a3);
}

using KeyboardCollision = BOOL(__thiscall *)(void *, float *, float *, float *);
static KeyboardCollision orig_sub_8A2D90 = nullptr;

static BOOL __fastcall hk_sub_8A2D90(void *map, void *, float *start, float *target, float *result)
{
    // The two 4.15 keyboard controllers pass the local avatar's position and
    // alias the target and collision output. Mouse movement has other callers.
    const uintptr_t caller = reinterpret_cast<uintptr_t>(_ReturnAddress());
    if (g_isMountRiding && !g_isMountSummoning &&
        (caller == 0x0040EA41 || caller == 0x0040EDC6) && target == result)
    {
        const auto *avatar = *reinterpret_cast<unsigned char **>(0x027BB9A0);
        if (avatar && start == reinterpret_cast<const float *>(avatar + 0x50))
        {
            // Match the 4.55 keyboard lookahead (120 instead of 60). Feed the
            // clipped target to the native >2-unit check without clearing WASD.
            float origin[3] = {start[0], start[1], start[2]};
            float destination[3] = {
                start[0] + 2.0f * (target[0] - start[0]),
                target[1],
                start[2] + 2.0f * (target[2] - start[2])
            };
            float clipped[3] = {start[0], start[1], start[2]};
            const BOOL clear = orig_sub_8A2D90(map, origin, destination, clipped);
            std::memcpy(result, clear ? destination : clipped, sizeof(clipped));
            return TRUE;
        }
    }
    return orig_sub_8A2D90(map, start, target, result);
}

using AvatarMovementEffects = void(__cdecl *)(void *);
using PlayPositionalSound = void(__cdecl *)(void *, float *, int);
static AvatarMovementEffects orig_sub_7893A0 = nullptr;
static PlayPositionalSound orig_sub_76D2E0 = nullptr;
static thread_local bool g_muteRiderFootsteps = false;

static void __cdecl hk_sub_7893A0(void *avatar)
{
    if (IsMountRuntimeIdle())
    {
        orig_sub_7893A0(avatar);
        return;
    }
    const bool previous = g_muteRiderFootsteps;
    g_muteRiderFootsteps = g_isMountRiding && !g_isMountSummoning &&
        avatar && avatar == *reinterpret_cast<void **>(0x027BB9A0);
    orig_sub_7893A0(avatar);
    g_muteRiderFootsteps = previous;
}

static void __cdecl hk_sub_76D2E0(void *sound, float *position, int flags)
{
    if (IsMountRuntimeIdle())
    {
        orig_sub_76D2E0(sound, position, flags);
        return;
    }
    if (g_muteRiderFootsteps)
    {
        // All eight walk, run and splash footstep calls in sub_7893A0.
        // Keep the surrounding effects and any other positional audio native.
        switch (reinterpret_cast<uintptr_t>(_ReturnAddress()))
        {
        case 0x00789677:
        case 0x00789698:
        case 0x00789755:
        case 0x00789778:
        case 0x00789799:
        case 0x0078996C:
        case 0x0078998F:
        case 0x007899B0:
            return;
        }
    }
    orig_sub_76D2E0(sound, position, flags);
}

static bool InstallMountMovementHook(void *target, void *detour, void **original)
{
    const MH_STATUS created = MH_CreateHook(target, detour, original);
    if (created != MH_OK)
        return false;
    if (MH_EnableHook(target) == MH_OK)
        return true;
    MH_RemoveHook(target);
    return false;
}

// ─────────────────────────────────────────────────────────────────────────────
// ModMountSystem Lifecycle
// ─────────────────────────────────────────────────────────────────────────────
static void ApplyPendingMountLinks()
{
    if (!g_hasPendingMountLinkBoard || !g_hasAppliedMountState || !g_appliedMountState.equipped)
        return;
    if (!ItemLockProtocol::IsValidItemSerial(g_appliedMountState.itemSerial))
        return;

    void* equipBoard = fn_sub_4F8FA0((void*)0x028A0128, 1);
    void* linkBoard = fn_sub_4F8FA0((void*)0x028A0128, 6);
    if (!equipBoard || !linkBoard)
        return;

    void* slot15Obj = fn_sub_4F6650(equipBoard, 0, 15);
    if (!slot15Obj)
        return;
    void* slot15Item = fn_sub_41EEF0(slot15Obj);
    if (!slot15Item || !IsMountItem(slot15Item))
        return;

    uint16_t slot15Serial = (uint16_t)fn_sub_40A8E0(slot15Item);
    if ((slot15Serial & 0x0FFFu) != (g_appliedMountState.itemSerial & 0x0FFFu))
        return;

    bool anyAdded = false;
    const uint16_t targetKey = (uint16_t)((4u << 12) | (slot15Serial & 0x0FFFu));
    for (int i = 0; i < 50; ++i)
    {
        if (g_pendingMountLinkBoard[i] != targetKey)
            continue;
        unsigned char row = (unsigned char)(i / 10);
        unsigned char col = (unsigned char)(i % 10);
        if (!fn_sub_4F6650(linkBoard, row, col))
        {
            typedef int(__thiscall* AddBoardObj)(void*, unsigned char, unsigned char, void*);
            if ((*(AddBoardObj*)(*(uintptr_t*)linkBoard + 44))(linkBoard, row, col, slot15Obj))
                anyAdded = true;
        }
    }

    if (anyAdded)
    {
        ((void(__thiscall*)(void*))0x004FBA00)(linkBoard);
        Mods::ModItemLock::Get().SyncMountSlotLock();
    }
}

static void ApplyPendingMountState()
{
    if (!g_hasPendingMountState) return;
    void* avatar = *(void**)0x027BB9A0;
    // Native base download calls sub_44ED00, storing wZoneIndex at avatar+12.
    // avatar+8 is an object serial and cannot be compared with tbl_base.Serial.
    if (!avatar || !g_mountBaseDownloadReady || !g_mountWorldReady) return;
    if (*((uint32_t*)avatar+3) != g_pendingMountState.zoneIndex) {
        if (!g_mountRestoreWaitLogged) {
            g_mountRestoreWaitLogged = true;
            MountNoLog("[MountSystem] Slot restore waiting for zone: current=%u expected=%u",
                *((uint32_t*)avatar+3), g_pendingMountState.zoneIndex);
        }
        return;
    }
    const auto packet = g_pendingMountState;
    // Server AppointSerialStorageItem includes trunk/extended storage before
    // allocating this additional serial. The client download counter covers
    // only the downloaded native prefix and may never reach the mount serial.
    // Use the explicit server serial without changing the native counter; later
    // inventory/force/animus downloads must keep their original numbering.
    void* board = fn_sub_4F8FA0((void*)0x028A0128, 1);
    if (!board) return;
    g_hasPendingMountState = false;
    if (!packet.equipped) {
        void* old = fn_sub_4F6650(board, 0, 15);
        if (old) hk_sub_471750(board, nullptr, 0, 15, old);
        g_appliedMountState = packet;
        g_hasAppliedMountState = true;
        return;
    }
    if (packet.tableCode != 7 || packet.itemIndex == 65535 || packet.cashMethod > 2) return;
    void* existing = fn_sub_4F6650(board, 0, 15);
    if (existing) hk_sub_471750(board, nullptr, 0, 15, existing);
    typedef void*(__thiscall *CreateItem)(void*, char, char, int);
    unsigned char kind = *((unsigned char*)0x00AA4560 + packet.tableCode);
    // BE8E48 is the embedded CItem factory object, not a pointer variable.
    // Native callers load ECX with its address; dereferencing passes its vtable
    // as this and makes the factory's tree write into read-only image memory.
    void* item = ((CreateItem)0x0046BC60)((void*)0x00BE8E48, 0, (char)kind, packet.itemIndex);
    if (!item) { MountNoLog("[MountSystem] Restored item creation failed."); return; }
    typedef void(__thiscall *SetValue)(void*, int);
    (*(SetValue*)(*(uintptr_t*)item+4))(item, packet.itemSerial);
    (*(SetValue*)(*(uintptr_t*)item+8))(item, packet.itemSerial);
    (*(SetValue*)(*(uintptr_t*)item+76))(item, 1);
    ((void(__thiscall*)(void*, uint32_t))0x004276B0)(item, (uint32_t)packet.durability);
    ((void(__thiscall*)(void*, uint32_t))0x00465080)(item, packet.upgrade);
    if (packet.cashMethod)
        ((void(__thiscall*)(void*, unsigned char, uint32_t))0x00473530)(item, packet.cashMethod, packet.itemTime);
    // Same staging lifetime as native base download: sub_479200 calls virtual
    // +152 (sub_46DA10), which heap-clones 0x26C bytes and retains the item.
    // The board owns that clone; it never stores this temporary's address.
    alignas(4) char wrapper[620];
    ((void(__thiscall*)(void*))0x0046D650)(wrapper);
    ((void(__thiscall*)(void*, void*))0x0046E000)(wrapper, item);
    if (IsMountItem(item)) {
        int added = (*(int(__thiscall**)(void*, unsigned char, unsigned char, void*))(*(uintptr_t*)board+44))
            (board, 0, 15, wrapper);
        if (added) {
            g_appliedMountState = packet;
            g_hasAppliedMountState = true;
            ApplyPendingMountLinks();
            Mods::ModItemLock::Get().SyncMountSlotLock();
            MountNoLog("[MountSystem] Persistent slot restored: item=%u serial=%u", packet.itemIndex, packet.itemSerial);
        } else MountNoLog("[MountSystem] Persistent slot restore failed: item=%u", packet.itemIndex);
    }
    ((void(__thiscall*)(void*))0x0046D6F0)(wrapper);
}

ModMountSystem &ModMountSystem::Get()
{
    static ModMountSystem instance;
    return instance;
}

#define INSTALL_MOUNT_HOOK(addr, detour, orig)                                  \
    MH_CreateHook((LPVOID)(addr), (LPVOID)(detour), (LPVOID *)&(orig));         \
    MH_EnableHook((LPVOID)(addr))

void ModMountSystem::Init()
{
    static bool s_bInitialized = false;
    if (s_bInitialized)
        return;
    s_bInitialized = true;

    LoadMountEDFRecords();
    // Install the native base-download observer and extension receiver together.
    MH_STATUS baseCreate = MH_CreateHook((LPVOID)0x00554000, (LPVOID)MountZoneDispatchHook,
                                        (LPVOID*)&g_originalMountZoneDispatch);
    MH_STATUS extensionCreate = MH_CreateHook((LPVOID)0x00896FE0, (LPVOID)MountExtensionDispatchHook,
                                             (LPVOID*)&g_originalMountExtensionDispatch);
    MH_STATUS baseEnable = baseCreate == MH_OK ? MH_EnableHook((LPVOID)0x00554000) : baseCreate;
    MH_STATUS extensionEnable = extensionCreate == MH_OK ? MH_EnableHook((LPVOID)0x00896FE0) : extensionCreate;
    if (baseEnable != MH_OK || extensionEnable != MH_OK) {
        if (baseCreate == MH_OK) {
            MH_DisableHook((LPVOID)0x00554000);
            MH_RemoveHook((LPVOID)0x00554000);
        }
        if (extensionCreate == MH_OK) {
            MH_DisableHook((LPVOID)0x00896FE0);
            MH_RemoveHook((LPVOID)0x00896FE0);
        }
        MountNoLog("[MountSystem] Slot restore hooks failed: base=%d extension=%d", baseEnable, extensionEnable);
    } else MountNoLog("[MountSystem] Slot restore receivers installed (native base + extended game messages).");

    // 1. Icon Routing (item.spr Page 38)
    INSTALL_MOUNT_HOOK(0x00747400, hk_sub_747400, orig_sub_747400);

    // 2. CGUIEquipWindow 16th Slot (Slot 15)
    INSTALL_MOUNT_HOOK(0x00648380, hk_sub_648380, orig_sub_648380);
    INSTALL_MOUNT_HOOK(0x00648550, hk_sub_648550, orig_sub_648550);
    INSTALL_MOUNT_HOOK(0x00648680, hk_sub_648680, orig_sub_648680);
    INSTALL_MOUNT_HOOK(0x00648C90, hk_sub_648C90, orig_sub_648C90);
    INSTALL_MOUNT_HOOK(0x00648E70, hk_sub_648E70, orig_sub_648E70);
    INSTALL_MOUNT_HOOK(0x00648FC0, hk_sub_648FC0, orig_sub_648FC0);
    INSTALL_MOUNT_HOOK(0x00649150, hk_sub_649150, orig_sub_649150);
    INSTALL_MOUNT_HOOK(0x006491B0, hk_sub_6491B0, orig_sub_6491B0);
    INSTALL_MOUNT_HOOK(0x00649210, hk_sub_649210, orig_sub_649210);
    INSTALL_MOUNT_HOOK(0x006492A0, hk_sub_6492A0, orig_sub_6492A0);
    INSTALL_MOUNT_HOOK(0x00649330, hk_sub_649330, orig_sub_649330);
    INSTALL_MOUNT_HOOK(0x00649650, hk_sub_649650, orig_sub_649650);
    INSTALL_MOUNT_HOOK(0x00649890, hk_sub_649890, orig_sub_649890);
    INSTALL_MOUNT_HOOK(0x00649AD0, hk_sub_649AD0, orig_sub_649AD0);
    INSTALL_MOUNT_HOOK(0x00649E60, hk_sub_649E60, orig_sub_649E60);
    INSTALL_MOUNT_HOOK(0x00649EB0, hk_sub_649EB0, orig_sub_649EB0);
    INSTALL_MOUNT_HOOK(0x00649F00, hk_sub_649F00, orig_sub_649F00);

    // 3. CEquipBoard & CInvenBoard Routing
    INSTALL_MOUNT_HOOK(0x00470E30, hk_sub_470E30, orig_sub_470E30);
    INSTALL_MOUNT_HOOK(0x00472090, hk_sub_472090, orig_sub_472090);
    INSTALL_MOUNT_HOOK(0x004719E0, hk_sub_4719E0, orig_sub_4719E0);
    INSTALL_MOUNT_HOOK(0x00476900, hk_sub_476900, orig_sub_476900);
    INSTALL_MOUNT_HOOK(0x004FC570, MountLinkUseHook, g_originalMountLinkUse);

    // 4. Phase 5: Mount Skill (AF1F2) EXP Bar Hiding, Slot 15 Auto-Check, and Buff HUD Registration
    INSTALL_MOUNT_HOOK(0x0055D180, hk_sub_55D180, orig_sub_55D180);
    INSTALL_MOUNT_HOOK(0x0048F650, hk_sub_48F650, orig_sub_48F650);
    INSTALL_MOUNT_HOOK(0x00466E60, hk_sub_466E60, orig_sub_466E60);
    INSTALL_MOUNT_HOOK(0x004664B0, hk_sub_4664B0, orig_sub_4664B0);
    INSTALL_MOUNT_HOOK(0x006901E0, hk_sub_6901E0, orig_sub_6901E0);

    // 5. Phase 6: Conditional Mount Equip Stats, Avatar Seated Riding Anim & 3D Mount Mesh Lifecycle
    INSTALL_MOUNT_HOOK(0x00455B90, hk_sub_455B90, orig_sub_455B90);
    INSTALL_MOUNT_HOOK(0x00456660, hk_sub_456660, orig_sub_456660);
    INSTALL_MOUNT_HOOK(0x0046E260, hk_sub_46E260, orig_sub_46E260);
    INSTALL_MOUNT_HOOK(0x0046F9B0, hk_sub_46F9B0, orig_sub_46F9B0);
    INSTALL_MOUNT_HOOK(0x0046F690, hk_sub_46F690, orig_sub_46F690);
    INSTALL_MOUNT_HOOK(0x004715F0, hk_sub_4715F0, orig_sub_4715F0);
    INSTALL_MOUNT_HOOK(0x00471750, hk_sub_471750, orig_sub_471750);
    INSTALL_MOUNT_HOOK(0x004449F0, hk_sub_4449F0, orig_sub_4449F0);
    INSTALL_MOUNT_HOOK(0x0057F850, hk_sub_57F850, orig_sub_57F850);
    INSTALL_MOUNT_HOOK(0x0057D590, hk_sub_57D590, orig_sub_57D590);
    INSTALL_MOUNT_HOOK(0x0044FEE0, hk_sub_44FEE0, orig_sub_44FEE0);
    INSTALL_MOUNT_HOOK(0x00454110, hk_sub_454110, orig_sub_454110);
    INSTALL_MOUNT_HOOK(0x00454350, hk_sub_454350, orig_sub_454350);
    INSTALL_MOUNT_HOOK(0x009122A0, BindMountEffect, originalBindEquipmentEffect);
    INSTALL_MOUNT_HOOK(0x0044F690, DrawMountedPlayerShadow, originalPlayerShadow);
    INSTALL_MOUNT_HOOK(0x007718D0, MountShadowFraming, originalShadowFraming);
    INSTALL_MOUNT_HOOK(0x004429F0, hk_sub_4429F0, orig_sub_4429F0);

    if (GetFileAttributesA("Synaptix\\mount_relog_probe.flag") != INVALID_FILE_ATTRIBUTES &&
        !InstallMountMovementHook((LPVOID)0x00409480, (LPVOID)MountRelogMovementStep,
                                  (LPVOID *)&g_originalPlayerMovementStep))
        MountNoLog("[MountRelogProbe] Movement-step diagnostic hook failed.");
    if (GetFileAttributesA("Synaptix\\mount_relog_probe.flag") != INVALID_FILE_ATTRIBUTES &&
        !InstallMountMovementHook((LPVOID)0x00446280, (LPVOID)MountRelogMovementEffect,
                                  (LPVOID *)&g_originalMovementEffect))
        MountNoLog("[MountRelogProbe] Speed-effect diagnostic hook failed.");
    if (GetFileAttributesA("Synaptix\\mount_relog_probe.flag") != INVALID_FILE_ATTRIBUTES &&
        !InstallMountMovementHook((LPVOID)0x00445090, (LPVOID)MountRelogSkillMovementEffect,
                                  (LPVOID *)&g_originalSkillMovementEffect))
        MountNoLog("[MountRelogProbe] Skill speed diagnostic hook failed.");
    if (GetFileAttributesA("Synaptix\\mount_relog_probe.flag") != INVALID_FILE_ATTRIBUTES &&
        !InstallMountMovementHook((LPVOID)0x0059ED90, (LPVOID)MountRelogMoveRequest,
                                  (LPVOID *)&g_originalMountProbeMoveRequest))
        MountNoLog("[MountRelogProbe] Movement request diagnostic hook failed.");

    if (!InstallMountMovementHook((LPVOID)0x008A2D90, (LPVOID)hk_sub_8A2D90, (LPVOID *)&orig_sub_8A2D90))
        MountNoLog("[MountSystem] Mounted keyboard collision hook failed.");
    if (InstallMountMovementHook((LPVOID)0x0076D2E0, (LPVOID)hk_sub_76D2E0, (LPVOID *)&orig_sub_76D2E0))
    {
        if (!InstallMountMovementHook((LPVOID)0x007893A0, (LPVOID)hk_sub_7893A0, (LPVOID *)&orig_sub_7893A0))
        {
            MH_RemoveHook((LPVOID)0x0076D2E0);
            MountNoLog("[MountSystem] Rider movement effects hook failed.");
        }
    }
    else
        MountNoLog("[MountSystem] Rider footstep sound hook failed.");

    MountNoLog("[MountSystem] Native Slot 15 + Phase 5/6 (Skill AF1F2 Auto-Check, Conditional Stats & 3D Mount Mesh) initialized.");
}

void ModMountSystem::Shutdown()
{
    StopMountRiding(false);
    FreeSlot15();
}

void ModMountSystem::OnEquipWindowInit(void *pEquipWindow) {}
void ModMountSystem::OnEquipWindowDestroy() {}
void ModMountSystem::OnSlotDraw(void *pSlot, int a2) {}
bool ModMountSystem::HandleWndProc(HWND hWnd, UINT uMsg, WPARAM wParam, LPARAM lParam) { return false; }
void ModMountSystem::OnServerEquipMount(unsigned char tableCode, int itemIndex, int visual) {}
void ModMountSystem::OnServerUnequipMount() {}

} // namespace Mods
