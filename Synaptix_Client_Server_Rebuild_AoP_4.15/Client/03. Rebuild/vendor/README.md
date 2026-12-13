# vendor

Unmodified copies of files from sibling projects (currently none).

Rules:

- Copy only what the project owner approved (`SynaptixGuard\src\shared\renderer\` and `SynaptixGuard\src\shared\protocol\`).
- Never edit a vendored file.
- Record source path + sync date + SHA-256 per file in a `SYNC.md` next to the copy.
- Keep the original relative layout so its own `#include "renderer/..."` lines resolve.
