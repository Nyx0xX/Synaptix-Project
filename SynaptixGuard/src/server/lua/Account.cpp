#include "lua/Account.h"
#include "core/Core.h"
#include <iostream>

void SynaptixAccount::Init() {
  SynaptixLog("[AUTH] SynaptixAccount Module Initialized.");
}

bool SynaptixAccount::VerifyUser(const char *szID, const char *szPW,
                                 int &outGrade) {
  // [TODO] Connect to SQL Server
  // For now: Hardcoded Test Accounts

  std::string id = szID;
  std::string pw = szPW;

  // 1. Admin
  if (id == "admin" && pw == "123456") {
    outGrade = 2; // GM
    SynaptixLog("[AUTH] Login Success: Admin User.");
    return true;
  }

  // 2. Normal User
  if (id == "user" && pw == "123456") {
    outGrade = 0; // Normal
    SynaptixLog("[AUTH] Login Success: Normal User.");
    return true;
  }

  SynaptixLog("[AUTH] Login Failed: Invalid Credentials.");
  return false;
}

bool SynaptixAccount::CheckBanStatus(const char *szID) {
  // [TODO] SQL Check
  return false; // Not banned
}

std::string SynaptixAccount::GetHash(const char *szPW) {
  // [TODO] Implement MD5 or SHA256
  return std::string(szPW);
}
