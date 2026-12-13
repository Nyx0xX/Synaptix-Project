#pragma once
#include "core/Globals.h"
#include <map>

namespace Synaptix {
// Native Incremental Stat Parameter
struct _cont_param_list {
    int m_nContParamCode;
    int m_nContParamIndex;
    float m_fContValue[7];
};

// Shadow slots storage
struct ShadowBuff {
    unsigned char m_byContCode;    // 0 = Harmful, 1 = Help
    unsigned char m_byEffectCode;  // Category (0=Skill, 1=Force, etc)
    unsigned short m_wEffectIndex; 
    unsigned char m_byLv;
    unsigned short m_wDurSec;
    unsigned int m_dwStartSec;
    unsigned int m_dwEffSerial;    // For FIFO age tracking
    bool m_bExist;
};

struct ShadowData {
    ShadowBuff h_slots[5]; // Help (8-12)
    ShadowBuff d_slots[5]; // Harmful (8-12)
    unsigned int h_serial;
    unsigned int d_serial;
};

class SynaptixContEffect {
public:
    static void Install();
    
    // Core Engine Logic
    static void OnLogin(void* pPlayer);
    static void OnLogout(void* pPlayer);

    // Shadow Buff Operations
    static bool AddBuff(void* pPlayer, unsigned char byContCode, unsigned char byEffectCode, unsigned short wEffectIndex, unsigned char byLv, unsigned short wDurSec);
    static bool RemoveBuff(void* pPlayer, unsigned char byContCode, unsigned short wListIndex);
    static void UpdateShadowBuffs(void* pPlayer);
    static void GetBuffList(void* pPlayer, lua_State* L); 

    // Lua API Registration
    static void Register(lua_State* L);

    // Internal storage
    static std::map<void*, ShadowData> g_ShadowMap;

private:
    static void ApplyShadowEffect(void* pPlayer, ShadowBuff* pBuff, bool bApply);
    static void* GetEffectFld(unsigned char byEffectCode, unsigned short wEffectIndex);
};
} // namespace Synaptix
