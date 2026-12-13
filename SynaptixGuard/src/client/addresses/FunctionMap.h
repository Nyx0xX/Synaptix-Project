/**
 * ============================================================================
 * SYNAPTIX CLIENT - CONFIRMED FUNCTION MAP (v4.15 AoP)
 * ============================================================================
 * 
 * DAFTAR FUNGSI YANG TELAH DIKONFIRMASI MELALUI RUNTIME TEST & FORENSIK SNIFFER.
 * Gunakan file ini sebagai referensi utama pengembangan Hook karena RF_Online.bin
 * tidak memiliki simbol (PDB) resmi.
 * 
 * Update Terakhir: 2026-04-12
 * Status: VERIFIED IN-GAME
 */

#pragma once

// --- [ LOGIC & DATA ] ---

/**
 * @address 0x005F6680
 * @name    GetGradeColor
 * @param   unsigned char grade (1-10)
 * @return  D3DCOLOR (ARGB)
 * @desc    Mengonversi grade EDF menjadi warna visual resmi.
 */
#define RVA_GET_GRADE_COLOR 0x005F6680

/**
 * @address 0x0067D420
 * @name    UpdateItemInfoWindow
 * @desc    Dipanggil saat item ditambahkan ke jendela list (Inventory/Bank).
 */
#define RVA_UPDATE_ITEM_INFO 0x0067D420


// --- [ UI & RENDERER ] ---

/**
 * @address 0x00628100
 * @name    TooltipPreparer
 * @desc    Dipanggil tepat sebelum tooltip muncul. Bagus untuk reset state.
 */
#define RVA_TOOLTIP_PREPARER 0x00628100

/**
 * @address 0x0060C8B0
 * @name    TooltipRenderLoop
 * @desc    Fungsi pengulangan (loop) yang menggambar tooltip setiap frame.
 */
#define RVA_TOOLTIP_RENDER_LOOP 0x0060C8B0

/**
 * @address 0x005FB660
 * @name    CGUIItem::Draw
 * @desc    Fungsi renderer utama untuk ikon item di tas dan equipment.
 */
#define RVA_CGUIITEM_DRAW 0x005FB660

/**
 * @address 0x00632800
 * @name    SetBorderColor
 * @desc    Fungsi setter pointer untuk warna bingkai jendela UI.
 */
#define RVA_SET_BORDER_COLOR 0x00632800


// --- [ ENGINE PRIMITIVES ] ---

/**
 * @address 0x008B9700
 * @name    DrawRect
 * @desc    Paling dasar. Menggambar kotak/bingkai dengan satu warna solid.
 */
#define RVA_DRAW_RECT 0x008B9700

/**
 * @address 0x00479420
 * @name    DrawSprite4V
 * @desc    Renderer sprite tingkat rendah dengan dukungan 4 vertex color (Gradien).
 */
#define RVA_DRAW_SPRITE_4V 0x00479420


// --- [ GLOBAL POINTERS ] ---

/**
 * @address 0x027BB9AC
 * @name    ppGUIManager
 * @desc    Pointer global ke instance utama GUIManager Engine.
 */
#define ADDR_GUIMANAGER_PTR 0x027BB9AC
