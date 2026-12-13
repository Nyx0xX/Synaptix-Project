/**
 * SYNAPTIX CLIENT - CATEGORIZED SYMBOLS
 * Kategori: GLOBAL (Engine Pointers & State)
 */

#pragma once

// Pointer Global ke GUIManager
// IDA Name: dword_27BB9AC
#define ADDR_GUIMANAGER_PTR 0x027BB9AC

// Game State (int*). Values: 6=InGame, 9=Lobby, 10=Credits, 16/17=CharCreate.
// IDA Name: dword_FEF950
#define ADDR_GAME_STATE 0x00FEF950

// GetString — __thiscall(this, stringID) -> const char*.
// IDA Name: sub_5DE430. Returns localized string by ID from the string table.
#define RVA_GET_STRING 0x005DE430

// CAnimus::GetGrade — __thiscall(this) -> char (rank 0..3).
// IDA Name: sub_45A330. Hooked by AnimusRank mod.
#define RVA_ANIMUS_GET_GRADE 0x0045A330

// CAnimus::GetLevel — __thiscall(this) -> unsigned char.
// IDA Name: sub_45A2F0.
#define RVA_ANIMUS_GET_LEVEL 0x0045A2F0

// Credits native logic entry. IDA Name: sub_751970.
// Hooked to replace staff.txt with custom credits UI.
#define RVA_CREDITS_LOGIC 0x00751970

// CUIWindow::SetShow — __thiscall(this, bShow). IDA Name: sub_6324F0.
#define RVA_UIWINDOW_SETSHOW 0x006324F0

// Universal map-change trigger. IDA Name: sub_4FA1A0.
// Called from all map-change paths (button, portal, scroll).
#define RVA_MAP_CHANGE_TRIGGER 0x004FA1A0
