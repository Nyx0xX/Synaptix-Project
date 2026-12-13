pub mod autodetect;
pub mod codec;
pub mod format;
pub mod item_atlas;
pub mod ops;

pub use autodetect::{detect_layout, GridLayout};
pub use codec::{decode_rgba, encode_full, patch_subrect_rgba};
pub use format::{ContainerKind, D3dFormat, SprSection, SpriteDocument, SpriteEntry, SpriteError};
pub use item_atlas::{
    compare_icon_slot_equal, extract_icon_rgba, open_item_spr_lazy, parse_model_hex,
    patch_item_icons, resolve_item_icon_sheet, resolve_slot_in_doc, IconPatchResult, ItemIconSlot,
};
pub use ops::{
    batch_export_cells, build_dds_header, create_blank_sprite, expand_atlas_height,
    export_contact_sheet_png, export_png, import_png_resized,
};
