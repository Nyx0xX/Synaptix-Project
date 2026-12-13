#include "Globals.h"

// Config
bool g_bConfigShowButton = true;
bool g_bConfigDraggable = true;
int g_ConfigDefaultX = 100;
int g_ConfigDefaultY = 100;
bool g_bConfigForceHideStart = false;
bool g_bEnableCooldownTimer = true;
bool g_bEnableBorderGradeIcon = true;
bool g_bEnableBorderGradeTooltip = true;
bool g_bEnableMapLimitPatch = true;

// Diagnostic logging master switch — ON for debugging BorderGradeIcon NPC Shop
// flow. Set to false for release builds to avoid log spam.
bool g_bEnableLog = true;

// Network
std::atomic<SOCKET> g_GameSocket{ INVALID_SOCKET };
bool g_bHookVerified = false;

// System
bool g_bInitialized = false;
HMODULE g_hModule = nullptr;
HWND g_hGameWindow = nullptr;
WNDPROC g_oWndProc = nullptr;
bool g_ShowMenu = true;

// Mods
void *g_pOreWindow = nullptr;
CreditsData g_CreditsData;
char g_SessionToken[64] = {0};

// Layout Init (Screen-Relative)
float g_pingPosX = 0.0f;
float g_pingPosY = 0.0f;
float g_pingWidth = 0.0f;
float g_pingHeight = 0.0f;

// Map Loading State
volatile bool g_bMapLoading = false;
