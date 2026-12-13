# Synaptix Database Encyclopedia

Purpose:
- Document RF Online database meaning in business language and technical language.
- Separate native RF schema knowledge from Synaptix custom schema knowledge.
- Reduce repeated reverse engineering on the same table or column.

## Scope

Primary database focus:
- `RF_WORLD`
- Synaptix custom extension tables used by server logic, Lua persistence, or launcher integration

## RF_WORLD

### `tbl_userinterface`

Purpose:
- Stores UI state and continuous effect state for a character.

Important areas:
- `LB0` - `LB49`
  Link board / shortcut slots.
- `DCF0` - `DCF7`
  Native damage continuous effect slots.
- `HCF0` - `HCF7`
  Native help continuous effect slots.

Important note:
- Native RF separates damage and help effects by array axis and column family.
- Do not treat `EffectCode` alone as the damage/help owner.

## Native SFCont Key Format

Continuous effect records use a packed 32-bit `dwKey`.

Bit layout:
- `0-11`
  Remaining duration.
- `12-15`
  Stored level value.
- `16-25`
  Effect index.
- `26-27`
  Effect code.
- `28-31`
  Order field.

Native formula:

```cpp
dwKey = 0;
dwKey |= (Order << 28);
dwKey |= (EffectCode << 26);
dwKey |= (EffectIndex << 16);
dwKey |= (Level << 12);
dwKey |= LeftTime;
```

Critical interpretation rules:
- Native DB save/load still depends on slot position in `m_List[byContCode][slot]`.
- The top `Order` field is part of the key, but it is not a full replacement for slot ownership.
- Native insert path stores `level` as `m_byLv - 1`.
- Native load path restores `level` as `stored + 1`.

## Synaptix Custom Tables

### `tbl_Synaptix_DB_ModContEffect`

Purpose:
- Shadow persistence table for extended continuous effect slots beyond the native 8-slot RF limit.

Columns:
- `Serial`
  Character serial key.
- `HCF8` - `HCF12`
  Synaptix shadow help slots.
- `DCF8` - `DCF12`
  Synaptix shadow damage slots.
- `UpdateDate`
  Last write timestamp.

Design warning:
- Any system writing to this table must preserve:
  - `byContCode`
  - native level encoding convention
  - effect identity
  - clear slot ownership rules

## Synaptix Documentation Rules For Database Work

Every custom SQL file should document:
- target database
- table owner
- related module
- source logic file
- whether schema is native-compatible or Synaptix-only
- rollback note

Every persistence module should document:
- write path
- load path
- key encoding
- slot ownership model
- risk if native behavior changes

## Planned Expansion Areas

Recommended future encyclopedia sections:
- `RF_USER`
- account and auth tables
- launcher-side tables
- audit and logging tables
- economy tables
- item mall tables
- character progression tables

## Verification Policy

Confidence tiers:
- `Confirmed`
  Verified by code, export, or runtime behavior.
- `Inferred`
  Strongly supported, but not yet proven end-to-end.
- `Unverified`
  Historical note only, must not drive a risky change.
