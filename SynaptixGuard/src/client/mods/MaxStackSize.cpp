#include "mods/MaxStackSize.h"
#include "core/Logger.h"
#include "MinHook.h"
#include <windows.h>
#include <stdio.h>

namespace Mods {

static uint8_t s_MaxStack = 200; // Default: 200 (Matches RF Online 4.55 official version)
static uint32_t s_MaxStack32 = 200;

static uintptr_t s_RetStoreBuy1 = 0;
static uintptr_t s_RetStoreBuy2 = 0;
static uintptr_t s_RetStoreBuy3 = 0;
static uintptr_t s_RetConfirmBuyOk = 0;
static uintptr_t s_RetConfirmBuyCancel = 0;
static uintptr_t s_RetInvenMergeLess = 0;
static uintptr_t s_RetInvenMergeMore = 0;
static uintptr_t s_RetBagMergeLess = 0;
static uintptr_t s_RetBagMergeMore = 0;
static uintptr_t s_RetSliderMax = 0;
static uintptr_t s_RetSliderRatioFull = 0;
static uintptr_t s_RetSliderRatioPart = 0;

// Safety detours: prevents client crash when store/board interaction queries an empty or NULL item slot
__declspec(naked) static void SafeSub47B820() {
  __asm {
    test ecx, ecx
    jz ret_zero
    mov eax, dword ptr [ecx + 10h]
    test eax, eax
    jz ret_zero
    push ebp
    mov ebp, esp
    sub esp, 44h
    push ebx
    push esi
    push edi
    mov dword ptr [ebp - 4], ecx
    mov ecx, dword ptr [ebp - 4]
    mov eax, 0x00404B70
    call eax
    test eax, eax
    jz ret_zero_cleanup
    mov eax, dword ptr [eax + 78h]
    pop edi
    pop esi
    pop ebx
    mov esp, ebp
    pop ebp
    ret
ret_zero_cleanup:
    pop edi
    pop esi
    pop ebx
    mov esp, ebp
    pop ebp
ret_zero:
    xor eax, eax
    ret
  }
}

__declspec(naked) static void SafeSub4632C0() {
  __asm {
    test ecx, ecx
    jz ret_false
    mov eax, dword ptr [ecx + 10h]
    test eax, eax
    jz ret_false
    push ebp
    mov ebp, esp
    sub esp, 4Ch
    push ebx
    push esi
    push edi
    mov dword ptr [ebp - 4], ecx
    mov ecx, dword ptr [ebp - 4]
    mov eax, 0x00404B70
    call eax
    test eax, eax
    jz ret_false_cleanup
    movzx eax, byte ptr [eax + 58h]
    cmp eax, 1
    jl ret_false_cleanup
    cmp eax, 8
    jg ret_false_cleanup
    pop edi
    pop esi
    pop ebx
    mov esp, ebp
    pop ebp
    mov eax, 1
    ret
ret_false_cleanup:
    pop edi
    pop esi
    pop ebx
    mov esp, ebp
    pop ebp
ret_false:
    xor eax, eax
    ret
  }
}

__declspec(naked) static void TrampolineStoreBuy1() {
  __asm {
    mov eax, dword ptr [ebp-1Ch]
    cmp eax, s_MaxStack32
    jbe done1
    mov eax, s_MaxStack32
    mov dword ptr [ebp-1Ch], eax
done1:
    jmp [s_RetStoreBuy1]
  }
}

__declspec(naked) static void TrampolineStoreBuy2() {
  __asm {
    mov eax, dword ptr [ebp-2Ch]
    cmp eax, s_MaxStack32
    jbe done2
    mov eax, s_MaxStack32
    mov dword ptr [ebp-2Ch], eax
done2:
    jmp [s_RetStoreBuy2]
  }
}

__declspec(naked) static void TrampolineStoreBuy3() {
  __asm {
    mov eax, dword ptr [ebp-44h]
    cmp eax, s_MaxStack32
    jbe done3
    mov eax, s_MaxStack32
    mov dword ptr [ebp-44h], eax
done3:
    jmp [s_RetStoreBuy3]
  }
}

__declspec(naked) static void TrampolineConfirmBuy() {
  __asm {
    cmp ecx, s_MaxStack32
    ja cancel_buy
    jmp [s_RetConfirmBuyOk]
cancel_buy:
    jmp [s_RetConfirmBuyCancel]
  }
}


__declspec(naked) static void TrampolineInvenMerge() {
  __asm {
    cmp esi, s_MaxStack32
    jbe inven_merge_jbe
    jmp [s_RetInvenMergeMore]
inven_merge_jbe:
    jmp [s_RetInvenMergeLess]
  }
}

__declspec(naked) static void TrampolineBagMerge() {
  __asm {
    cmp esi, s_MaxStack32
    jbe bag_merge_jbe
    jmp [s_RetBagMergeMore]
bag_merge_jbe:
    jmp [s_RetBagMergeLess]
  }
}


__declspec(naked) static void TrampolineSliderMax() {
  __asm {
    mov eax, dword ptr [ebp-8]
    cmp eax, s_MaxStack32
    jb done_slider
    mov eax, s_MaxStack32
    mov dword ptr [ebp-8], eax
done_slider:
    jmp [s_RetSliderMax]
  }
}

__declspec(naked) static void TrampolineSliderRatio() {
  __asm {
    mov eax, dword ptr [ebp-8]
    cmp eax, s_MaxStack32
    jb slider_ratio_jb
    jmp [s_RetSliderRatioFull]
slider_ratio_jb:
    jmp [s_RetSliderRatioPart]
  }
}

static bool PatchMemory(uintptr_t addr, const void *data, size_t size) {
  if (!addr || !data || size == 0) return false;
  DWORD oldProtect;
  if (VirtualProtect((LPVOID)addr, size, PAGE_EXECUTE_READWRITE, &oldProtect)) {
    memcpy((void *)addr, data, size);
    VirtualProtect((LPVOID)addr, size, oldProtect, &oldProtect);
    FlushInstructionCache(GetCurrentProcess(), (LPCVOID)addr, size);
    return true;
  }
  return false;
}

static void WriteJmpWithNops(uintptr_t from, uintptr_t to, size_t totalLen) {
  if (totalLen < 5 || totalLen > 32) return;
  uint8_t buf[32];
  memset(buf, 0x90, totalLen);
  buf[0] = 0xE9;
  uint32_t rel = (uint32_t)(to - (from + 5));
  memcpy(&buf[1], &rel, 4);
  PatchMemory(from, buf, totalLen);
}

static void InstallSafetyPatches(uintptr_t base) {
  static bool s_Installed = false;
  if (s_Installed || !base) return;
  s_Installed = true;

  WriteJmpWithNops(base + (0x0047B820 - 0x00400000), (uintptr_t)SafeSub47B820, 5);
  WriteJmpWithNops(base + (0x004632C0 - 0x00400000), (uintptr_t)SafeSub4632C0, 5);
  // Core::Log("[MaxStackSize] Installed Store / Item Slot Safety Detours (sub_47B820 & sub_4632C0)\n");
}

uint8_t ModMaxStackSize::GetMaxStack() {
  return s_MaxStack;
}

void ModMaxStackSize::ApplyMaxStack(uint8_t cap) {
  if (cap < 1) cap = 99;
  s_MaxStack = cap;
  s_MaxStack32 = (uint32_t)cap;

  uintptr_t base = (uintptr_t)GetModuleHandle(NULL);
  if (!base) return;

  InstallSafetyPatches(base);

  uint32_t cap32 = (uint32_t)cap;

  // 1. Universal Board Set Item (sub_4F5D20 @ 0x004F5D3B, 5 bytes)
  // CMP AL, cap (3C <cap>); JBE 0x4F5D44 (76 05); NOP (90)
  uint8_t patchBoard[5] = { 0x3C, cap, 0x76, 0x05, 0x90 };
  PatchMemory(base + (0x004F5D3B - 0x00400000), patchBoard, sizeof(patchBoard));

  // 2. Store Buy Affordable Clamp (sub_4A7BA0 @ 0x004A7ED6, 13 bytes)
  s_RetStoreBuy1 = base + (0x004A7EE3 - 0x00400000);
  WriteJmpWithNops(base + (0x004A7ED6 - 0x00400000), (uintptr_t)TrampolineStoreBuy1, 13);

  // 3. Secondary Store Buy Clamp 1 (sub_4B7B40 @ 0x004B7F5D, 13 bytes)
  s_RetStoreBuy2 = base + (0x004B7F6A - 0x00400000);
  WriteJmpWithNops(base + (0x004B7F5D - 0x00400000), (uintptr_t)TrampolineStoreBuy2, 13);

  // 4. Secondary Store Buy Clamp 2 (sub_4B7B40 @ 0x004B80DF, 13 bytes)
  s_RetStoreBuy3 = base + (0x004B80EC - 0x00400000);
  WriteJmpWithNops(base + (0x004B80DF - 0x00400000), (uintptr_t)TrampolineStoreBuy3, 13);

  // 5. Quantity Dialog Init Clamp (sub_482130 @ 0x00482197, 9 bytes)
  uint8_t patchDlgInit[9] = { 0x3C, cap, 0x76, 0x05, 0xC6, 0x45, 0xE7, cap, 0x90 };
  PatchMemory(base + (0x00482197 - 0x00400000), patchDlgInit, sizeof(patchDlgInit));

  // 6. Quantity Dialog Max Limit Immediate (sub_482130 @ 0x00482247, 4 bytes)
  PatchMemory(base + (0x00482247 - 0x00400000), &cap32, sizeof(cap32));

  // 7. Quantity Spin Limit Immediates (sub_482310 @ 0x004823F0 and 0x00482406, 4 bytes each)
  PatchMemory(base + (0x004823F0 - 0x00400000), &cap32, sizeof(cap32));
  PatchMemory(base + (0x00482406 - 0x00400000), &cap32, sizeof(cap32));

  // 8. Inventory Drag-Merge Clamp (sub_4F4900 @ 0x004F497F, 5 bytes)
  uint8_t patchInvenMergeOld[5] = { 0x3C, cap, 0x72, 0x15, 0x90 };
  PatchMemory(base + (0x004F497F - 0x00400000), patchInvenMergeOld, sizeof(patchInvenMergeOld));

  // 9. Inventory Drag-Merge Remainder Immediate Operands
  PatchMemory(base + (0x004F49A4 - 0x00400000), &cap32, sizeof(cap32));
  PatchMemory(base + (0x004F49E3 - 0x00400000), &cap32, sizeof(cap32));

  // 10. Trunk Drag-Merge Clamp (sub_503600 @ 0x0050367F, 5 bytes)
  uint8_t patchTrunkMerge[5] = { 0x3C, cap, 0x72, 0x15, 0x90 };
  PatchMemory(base + (0x0050367F - 0x00400000), patchTrunkMerge, sizeof(patchTrunkMerge));

  // 11. Trunk Drag-Merge Remainder Immediate Operands
  PatchMemory(base + (0x005036A4 - 0x00400000), &cap32, sizeof(cap32));
  PatchMemory(base + (0x005036E3 - 0x00400000), &cap32, sizeof(cap32));

  // 12. Store Confirm Buy (sub_47BD00 @ 0x0047BD65, 5 bytes)
  // Replaces cmp ecx, 63h; ja 0x47BD96 with dynamic clamp check against s_MaxStack32
  s_RetConfirmBuyOk = base + (0x0047BD6A - 0x00400000);
  s_RetConfirmBuyCancel = base + (0x0047BD96 - 0x00400000);
  WriteJmpWithNops(base + (0x0047BD65 - 0x00400000), (uintptr_t)TrampolineConfirmBuy, 5);

  // 13. Inventory Board Full Check (sub_479890 @ 0x004798B2, 5 bytes)
  // Replaces signed cmp ecx, 63h; jge +7 with unsigned cmp cl, cap; jae +7
  uint8_t patchInvenFull[5] = { 0x80, 0xF9, cap, 0x73, 0x07 };
  PatchMemory(base + (0x004798B2 - 0x00400000), patchInvenFull, sizeof(patchInvenFull));

  // 14. Inventory Board Drag-Merge Stacking (sub_479C70 @ 0x00479C99, 5 bytes & 0x00479CAA, 4 bytes)
  s_RetInvenMergeLess = base + (0x00479CB3 - 0x00400000);
  s_RetInvenMergeMore = base + (0x00479C9E - 0x00400000);
  WriteJmpWithNops(base + (0x00479C99 - 0x00400000), (uintptr_t)TrampolineInvenMerge, 5);
  PatchMemory(base + (0x00479CAA - 0x00400000), &cap32, sizeof(cap32));

  // 15. Bag Board Full Check (sub_485630 @ 0x0048564C, 5 bytes)
  // Replaces signed cmp ecx, 63h; jge +7 with unsigned cmp cl, cap; jae +7
  uint8_t patchBagFull[5] = { 0x80, 0xF9, cap, 0x73, 0x07 };
  PatchMemory(base + (0x0048564C - 0x00400000), patchBagFull, sizeof(patchBagFull));

  // 16. Bag Board Drag-Merge Stacking (sub_485830 @ 0x0048585D, 5 bytes & 0x0048586E, 4 bytes)
  s_RetBagMergeLess = base + (0x00485877 - 0x00400000);
  s_RetBagMergeMore = base + (0x00485862 - 0x00400000);
  WriteJmpWithNops(base + (0x0048585D - 0x00400000), (uintptr_t)TrampolineBagMerge, 5);
  PatchMemory(base + (0x0048586E - 0x00400000), &cap32, sizeof(cap32));

  // 17. Bag Move/Merge Validation Check (sub_52ACE0 @ 0x0052AD1C, 5 bytes)
  // Replaces signed cmp ecx, 63h; jle +0Ah with unsigned cmp cl, cap; jbe +0Ah
  uint8_t patchBagMoveMerge[5] = { 0x80, 0xF9, cap, 0x76, 0x0A };
  PatchMemory(base + (0x0052AD1C - 0x00400000), patchBagMoveMerge, sizeof(patchBagMoveMerge));

  // 18. Quantity Dialog Direct Text Input Edit (sub_482310 @ 0x00482515, 9 bytes)
  uint8_t patchDlgInput[9] = { 0x3C, cap, 0x76, 0x05, 0xC6, 0x45, 0xE7, cap, 0x90 };
  PatchMemory(base + (0x00482515 - 0x00400000), patchDlgInput, sizeof(patchDlgInput));

  // 19. Quantity Slider Bar Range Max (sub_48C5E0 @ 0x0048C5FE, 13 bytes)
  s_RetSliderMax = base + (0x0048C60B - 0x00400000);
  WriteJmpWithNops(base + (0x0048C5FE - 0x00400000), (uintptr_t)TrampolineSliderMax, 13);

  // 20. Quantity Slider Bar Ratio (sub_48C5E0 @ 0x0048C61A, 6 bytes)
  s_RetSliderRatioFull = base + (0x0048C620 - 0x00400000);
  s_RetSliderRatioPart = base + (0x0048C62A - 0x00400000);
  WriteJmpWithNops(base + (0x0048C61A - 0x00400000), (uintptr_t)TrampolineSliderRatio, 6);

  (void)cap;
  // Core::Log("[MaxStackSize] Applied Client MaxStackSize clamp = %u (across 20 UI/inventory/bag/store points)\n", cap);
}

void ModMaxStackSize::Init() {
  uintptr_t base = (uintptr_t)GetModuleHandle(NULL);
  if (base) {
    InstallSafetyPatches(base);
  }

  ApplyMaxStack(s_MaxStack);
}

void ModMaxStackSize::OnPacket(unsigned short opcode, const char *data, int size) {
  // Opcode 1101: S2C_SEND_MAX_STACK_CONFIG (Opcode::MaxStackConfigReply)
  if (opcode == 1101 && data && size >= (int)sizeof(uint8_t)) {
    uint8_t serverCap = *(const uint8_t *)data;
    if (serverCap >= 1) {
      ApplyMaxStack(serverCap);
    }
  }
}

} // namespace Mods
