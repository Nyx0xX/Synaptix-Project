#include "ui/windows/CGUIBattleWindows.h"

namespace UI { namespace Windows { namespace CGUIBattleWindows {

void DrawBackdrop(ImDrawList* d, const Params& p) {
    DrawStandardBackdrop(d, p.chrome);
}

void DrawFrame(ImDrawList* d, const Params& p, ImFont* font) {
    DrawStandardFrame(d, p.chrome, font);
}

} } }
