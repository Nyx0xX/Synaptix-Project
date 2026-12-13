# ADR 0004: Shared Header-Only Protocol Contract

## Context
Previously, client and server duplicated packet definitions or reached across project boundaries using brittle relative paths (`#include "../../Synaptix_Core/..."`). This created cross-project coupling and made independent compilation fragile.

## Decision
1. Establish a single, header-only contract under `src/shared/protocol/`.
2. Consolidate packet headers into `Protocol.h` with compile-time layout verification:
   ```cpp
   static_assert(sizeof(SynPacketHeader) == 8, "SynPacketHeader must be exactly 8 bytes");
   ```
3. Use strongly typed opcodes via `enum class Opcode : uint16_t` in `Opcodes.h`.
4. Define string constants in `ModNames.h` to enforce single-source-of-truth parity for all ModConfig keys.
5. Add `src/shared` to default project include paths via `Directory.Build.props`.

## Consequences
- **Positive:** Complete elimination of cross-project relative includes, compile-time packet alignment safety, synchronized wire protocol.
- **Negative:** Any change to wire structs requires re-running verification across both client and server projects.
