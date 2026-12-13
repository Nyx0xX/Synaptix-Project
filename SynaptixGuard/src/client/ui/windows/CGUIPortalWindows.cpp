#include "ui/windows/CGUIPortalWindows.h"

namespace UI { namespace Windows { namespace CGUIPortalWindows {

void DrawBackdrop(ImDrawList* d, const Params& p) {
    DrawStandardBackdrop(d, p.chrome);
}

void DrawFrame(ImDrawList* d, const Params& p, ImFont* font) {
    DrawStandardFrame(d, p.chrome, font);
}

} } }
