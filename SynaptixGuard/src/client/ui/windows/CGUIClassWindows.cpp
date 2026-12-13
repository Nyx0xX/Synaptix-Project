#include "ui/windows/CGUIClassWindows.h"

namespace UI { namespace Windows { namespace CGUIClassWindows {

void DrawBackdrop(ImDrawList* d, const Params& p) {
    DrawStandardBackdrop(d, p.chrome);
}

void DrawFrame(ImDrawList* d, const Params& p, ImFont* font) {
    DrawStandardFrame(d, p.chrome, font);
}

} } }
