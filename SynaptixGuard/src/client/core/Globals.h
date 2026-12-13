#pragma once

// =============================================================
// CRITICAL: winsock2.h MUST be included BEFORE windows.h
// This file MUST be included FIRST in every .cpp file
// =============================================================
#define WIN32_LEAN_AND_MEAN
#define _WINSOCK_DEPRECATED_NO_WARNINGS
#define _CRT_SECURE_NO_WARNINGS

// Winsock FIRST
#include <winsock2.h>
#include <ws2tcpip.h>

// Windows SECOND
#include <windows.h>
#include <atomic>

// Config (from server packet 0xFFFD)
extern bool g_bConfigShowButton;
extern bool g_bConfigDraggable;
extern int g_ConfigDefaultX;
extern int g_ConfigDefaultY;
extern bool g_bConfigForceHideStart;
extern bool g_bEnableCooldownTimer;
extern bool g_bEnableBorderGradeIcon;
extern bool g_bEnableBorderGradeTooltip;
extern bool g_bEnableMapLimitPatch;

// Diagnostic logging master switch. OFF by default: the client writes NO log
// file/console output in normal use. Flip to true (here, or at runtime) only
// while debugging — every Core::Log call is gated on this.
extern bool g_bEnableLog;

// Session
extern char g_SessionToken[64];

// Network State
extern std::atomic<SOCKET> g_GameSocket;
extern bool g_bHookVerified;
extern bool g_bInitialized;

// Window / Input
extern HMODULE g_hModule;
extern HWND g_hGameWindow;
extern WNDPROC g_oWndProc;
extern bool g_ShowMenu;

// Ore Window Pointer
extern void *g_pOreWindow;

// Credits Data
struct CreditsData {
  char Version[32];
  char Contributors[256];
};
// Layout Tracking (Screen-Relative)
extern float g_pingPosX;
extern float g_pingPosY;
extern float g_pingWidth;
extern float g_pingHeight;

// Layout Configuration Constants (Synaptix Standards)
static const float g_layoutMarginX = 16.0f;
static const float g_layoutMarginY = 12.0f;
static const float g_layoutGap = 8.0f;

// Map Loading State
// Set to TRUE by StartAddress hook (loading thread) when map transition begins
// Read by OnEndScene to hide overlays during loading
extern volatile bool g_bMapLoading;
