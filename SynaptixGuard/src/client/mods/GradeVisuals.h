#pragma once
#include "core/Globals.h"
#include <d3d9.h>
#include <vector>

namespace Mods {
class GradeVisuals {
public:
    static GradeVisuals& Get() {
        static GradeVisuals instance;
        return instance;
    }

    // Initialize the mod
    void Init();

    // Mengambil warna grade dari tabel native 0x5F6680
    D3DCOLOR GetGradeColor(BYTE byGrade);

    // Menggambar border dengan efek solid/gradient (pCustomMgr = context manager)
    void DrawGradientBorder(void* pCustomMgr, int x, int y, int width, int height, D3DCOLOR color);

    // Mengubah warna border jendela (misal tooltip)
    void SetBorderColor(void* pWindow, D3DCOLOR color);

    // Menggambar border gradien pada objek UI item
    void DrawBorder(void* pUIObject, int nGrade);

    // Batched border + padlock overlay rendering (single DrawPrimitiveUP per frame)
    struct QueuedBorder {
        int x, y, w, h;
        BYTE grade;
    };
    struct QueuedPadlock {
        int x, y, w, h;
        bool isUnlocking;
    };
    void QueueBorder(int x, int y, int w, int h, BYTE byGrade);
    void QueuePadlockBadge(int x, int y, int w, int h, bool isUnlocking);
    void FlushBorders();

    // [NEW] Set & Get active grade for rendering
    void SetActiveGrade(int nGrade) { m_nActiveGrade = nGrade; }
    int GetActiveGrade() { return m_nActiveGrade; }

private:
    GradeVisuals() : m_nActiveGrade(0) {
        m_queuedBorders.reserve(512);
        m_queuedPadlocks.reserve(128);
    }
    int m_nActiveGrade;
    std::vector<QueuedBorder> m_queuedBorders;
    std::vector<QueuedPadlock> m_queuedPadlocks;
};
}
