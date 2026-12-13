#pragma once
#include <string>
#include <vector>
#include <windows.h>


// =============================================================
// SYNAPTIX ACCOUNT & LOGIN PROTOCOL
// =============================================================

// RF Online Packet Headers
#define CMD_LOGIN_REQ 0x03
#define CMD_LOGIN_ACK 0x03 // Same opcode, direction differs
#define CMD_SERVER_REQ 0x05
#define CMD_SERVER_ACK 0x04

#pragma pack(push, 1)

// -------------------------------------------------------------
// PACKET: Login Request (Client -> Server)
// -------------------------------------------------------------
struct PACKET_LOGIN_REQ {
  BYTE byType;     // 0x03
  char szID[25];   // Account ID
  char szPW[25];   // Password (Usually Plain or MD5)
  DWORD dwVersion; // Client ID/Version
};

// -------------------------------------------------------------
// PACKET: Login Acknowledge (Server -> Client)
// -------------------------------------------------------------
struct PACKET_LOGIN_ACK {
  BYTE byType;    // 0x03
  BYTE byResult;  // 0 = Fail, 1 = OK, ...
  char szMsg[64]; // Error Message or Welcome
  DWORD dwKey[4]; // Session Key / Encryption Key
  BYTE byRight;   // GM Grade (0=User, 2=GM, 7=Admin)
  bool bPrem;     // Premium Service?
};

// -------------------------------------------------------------
// PACKET: Server List Response (Server -> Client)
// -------------------------------------------------------------
struct SERVER_INFO {
  DWORD dwIP;      // IP Address (Integer)
  WORD wPort;      // Port (10001, 27780, etc)
  BYTE byType;     // 0=Normal, 1=Novice, ...
  WORD wMaxUser;   // Max Capacity
  WORD wCurUser;   // Current Online
  char szName[33]; // Server Name "Synaptix-HQ"
};

struct PACKET_SERVER_LIST {
  BYTE byType;        // 0x04
  BYTE byServerCount; // How many servers?
                      // Followed by SERVER_INFO array
};

#pragma pack(pop)

// =============================================================
// LOGIC CLASS
// =============================================================
class SynaptixAccount {
public:
  static void Init();

  // Auth Logic
  static bool VerifyUser(const char *szID, const char *szPW, int &outGrade);
  static bool CheckBanStatus(const char *szID);

  // Helpers
  static std::string GetHash(const char *szPW);
};
