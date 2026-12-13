# Database & RF Online AoP 4.15 Integration

## Dual-Store Architecture

The Platform API separates web platform state from RF Online game server state:

1. **Platform Store (`platform.sqlite`)**:
   - `platform_users`: Account credentials (PBKDF2-SHA512, 100,000 iterations), linked `account_serial`, Cash/Vote points, Premium expiry, ban status, and Discord ID.
   - `auth_sessions` & `password_recovery_tokens`: Hashed bearer/cookie tokens with revocation timestamps.
   - `staff_role_assignments`: Maps `account_id` to `administrator | developer | game_master | customer_support | content_manager`.
   - `news_dispatches`: Full News CMS table with `status` (`DRAFT | PUBLISHED | ARCHIVED`), `pinned`, `tags_json`, `view_count`, `updated_at`, and `created_by`.
   - `support_tickets` & `support_messages`: Tracks player tickets with Discord Bridge metadata (`character_name`, `discord_channel_id`, `discord_channel_name`, `linked_discord_user_id`) and deduplicated message sync (`discord_message_id`, `source`).
   - `store_products`, `store_orders` (`status`: `PENDING`, `DELIVERED`, `FAILED`, `REFUNDED`, `REFUND_FAILED`), `coupons`, `coupon_redemptions`, `item_distributions`, `notifications`, `firewall_ip_blocks`, `platform_settings`.
   - `audit_logs`: Tamper-evident administrative action log chained via SHA-256 (`prev_hash`, `entry_hash`).
   - `idempotency_keys`: Reservation rows (`status_code = 0`) and cached `2xx` responses for mutating endpoints (`Idempotency-Key` header); pruned after 7 days.
   - SQLite connections use WAL, `busy_timeout = 5000` and (file databases) `synchronous = NORMAL`. `npm run backup:db --workspace=@reforged-faith/platform-api` writes a `VACUUM INTO` snapshot to `../backups`.

2. **Game Database (`RF_GAME_DRIVER`)**:
   - **`sandbox` (default)**: Uses an isolated SQLite mirror (empty unless `SEED_DEV_DATA=true` outside production; see Security guide) seeded with realistic RF AoP 4.15 accounts and 5 character archetypes (`BELMALE`, `BELFEMALE`, `CORMALE`, `CORFEMALE`, `ACCRETIA`).
   - **`mssql`**: Connects directly to SQL Server (`RF_User`, `RF_WORLD`, `BILLING`). Live writes remain blocked unless `RF_ALLOW_LIVE_WRITES=true`.
   - **`synaptix`**: Live SQL Server (`RF_User`, `RF_WORLD`, `BILLING`) paired with the Synaptix AuthServer HTTP API (`SYNAPTIX_AUTH_API_URL`) for registration, login/lobby cleanup (also used to verify the current password on password change), Fireguard PIN resets, GM announcements, and IP blocklist sync. Without `RF_MSSQL_PASSWORD` the driver falls back to one `sqlcmd` process per query; configure a least-privilege SQL login for pooled connections.

## RF AoP 4.15 Binary & Schema Mappings

### Race Codes (`RaceCode`)
| Code | Enum | Faction |
| :--- | :--- | :--- |
| `0` | `BELMALE` | Bellato |
| `1` | `BELFEMALE` | Bellato |
| `2` | `CORMALE` | Cora |
| `3` | `CORFEMALE` | Cora |
| `4` | `ACCRETIA` | Accretia |

### 16-Slot Paperdoll, Inventory & Account Trunk
- **Base Equipment (`tbl_base.EK0..EK7`, slots `0..7`)**: Upper Armor (`0`), Lower Armor (`1`), Gloves (`2`), Shoes (`3`), Helmet (`4`), Shield (`5`), Weapon (`6`), Cloak (`7`).
- **General Accessories (`tbl_general.EK0..EK5`, slots `8..13`)**: Left Ring (`8`), Right Ring (`9`), Left Amulet (`10`), Right Amulet (`11`), Ammo 1 (`12`), Ammo 2 (`13`).
- **Supplement (`tbl_supplement.EK6`, slot `14`)**: `Ammo 3` (e.g., Purse Charger).
- **MountSystem (`RF_WORLD.dbo.tbl_Synaptix_DB_ModMountSystem`, slot `15`)**: Equipped Mount (`TableCode`, `ItemIndex`, `Upgrade`), resolved via `IsMountDescriptor` to Sprite 39 (`/assets/item-sprites/item-1-39.png`).
- **5-Bag Inventory (`tbl_inven`)**: 100 slots (`K0..K99`, `D0..D99`, `U0..U99`).
- **Account Trunk (`tbl_AccountTrunk`)**: 100 shared storage slots plus race-scoped currency (`Dalant0..2` / `Gold0..2`).
- **Unsigned Currency (`decodeUnsignedDword`)**: Signed 32-bit SQL `INT` currency columns over `2,147,483,647` are decoded with `>>> 0` into full unsigned 32-bit `DWORD` values (`0..4,294,967,295`).
- **Item Delivery (`tbl_ItemCharge`)**: Staff item distributions and Web Store deliveries enqueue rows into `tbl_ItemCharge` for in-game Cash Shop / NPC retrieval without requiring character logoff.

### Talic Upgrade Encoding (`TalicType 0..13`)
Each 32-bit `U` (`dwLv`) value encodes up to 7 socket slots (4 bits per socket + upper 4-bit slot count, default `0x0FFFFFFF`). Values `0..13` map to Keen (`0`), Destruction (`1`), Darkness (`2`), Chaos (`3`), Hatred (`4`), Favor (`5`), Wisdom (`6`), Sacred Fire (`7`), Belief (`8`), Guard (`9`), Glory (`10`), Grace (`11`), Mercy (`12`), and Restoration/Ignorant (`13`) Talics, rendered using native sprite PNGs (`/assets/talics/talic-0.png .. talic-13.png`).

### Catalog & Sprite Compilation (`compile_game_catalog.py`)
- Compiles `72,831` items, `165` classes, `60` maps, and `39` category sprite mappings directly from binary `Item.edf`, `NDItem.edf`, and Server `*.dat` files.
- Extracts `ItemGrade` (`0..11`) at byte offset `152` for equipment tables `1..10`; non-equipment items default to Grade `0`.
- Syncs all `40` RGBA sprite sheets from Synaptix Studio (`item_sheets/manifest.json`) into `public/assets/item-sprites/` (with binary `item.spr` fallback) and crops `14` Talic icons from sheet `8` (`item-1-9.png`).
