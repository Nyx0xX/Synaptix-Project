//! Clean-room binary **BSP v39 (`CBsp::LoadBsp` @ `0x140442E50`)** + **EBP v20 (`CBsp::LoadExtBsp` @ `0x140444600`)**
//! + **R3M v1.1 (`LoadIndependenceR3M` @ `0x1404492D0`)** spatial collision & raycast engine.
//!
//! Enforces:
//! - Sequential stream parsing by `size` from byte `684` (BSP) and byte `388` (EBP), immune to
//!   shipped `Dungeon00.bsp` corrupt stored offsets.
//! - `.r3m` layer-0 flag bit `0x11` (`0x20000`) non-collidable face masking (`Attr |= 0x40`).
//! - Animated object `object_id` (`_READ_ANI_OBJECT` `88B` + `Track`) `t = 0.0` world transform
//!   (`ConvAniObject` @ `0x140464FA0`, `GetObjectMatrix` @ `0x140464E50`, `GetMatrixFrom3DSMAXMatrix` @ `0x14042F9B0`).
//! - Strict `±23.0` (`SERVER_Y_SNAP_ABLE`) dual-leaf probe + `+0.01` outward edge-normal tolerance
//!   in `GetNextYposForServer` (`0x140425D70`) -> `GetYposInLeafUseEdgeNormal` (`0x140429C90`).
//! - `+16.0` eye-height 3D vertical quad clipping in `GetPathCrossPoint` (`0x1404519D0`) -> `EdgeTest` (`0x140451730`).

use thiserror::Error;
use zs_data::{DataError, MatrixInvert, IDENTITY_MAT4};

use crate::path_find::PathCross;
use crate::{
    CollisionLevel, EBP_EYE_HEIGHT_OFFSET, SERVER_EDGE_NORMAL_TOLERANCE, SERVER_Y_SNAP_ABLE,
};

pub const BSP_HEADER_SIZE: usize = 684;
pub const BSP_VERSION_V39: u32 = 39;
pub const EBP_HEADER_SIZE: usize = 388;
pub const EBP_VERSION_V20: u32 = 20;
pub const FACE_ATTR_NO_COLLISION: u8 = 0x40;
pub const R3M_FLAG_NO_COLLISION_BIT: u32 = 1 << 17;

#[derive(Debug, Error)]
pub enum WorldError {
    #[error("data error: {0}")]
    Data(#[from] DataError),
    #[error("invalid BSP header in `{map}`: version={version} (expected 39), len={len}")]
    InvalidBspHeader {
        map: String,
        version: u32,
        len: usize,
    },
    #[error("truncated BSP v39 stream in `{map}` at section `{section}`: need {needed} B, len {actual} B")]
    TruncatedBspStream {
        map: String,
        section: &'static str,
        needed: usize,
        actual: usize,
    },
    #[error("invalid EBP header in `{map}`: version={version} (expected 20), len={len}")]
    InvalidEbpHeader {
        map: String,
        version: u32,
        len: usize,
    },
    #[error("truncated EBP v20 stream in `{map}` at section `{section}`: need {needed} B, len {actual} B")]
    TruncatedEbpStream {
        map: String,
        section: &'static str,
        needed: usize,
        actual: usize,
    },
    #[error("EBP leaf parity mismatch in `{map}`: BSP mLeafNum={bsp_leaves}, EBP CFLeaf={ebp_leaves}")]
    EbpLeafParityMismatch {
        map: String,
        bsp_leaves: usize,
        ebp_leaves: usize,
    },
}

/// Native: `struct _ENTRY` (`sizeof == 8`) @ `.h:20470`
#[derive(Debug, Clone, Copy, Default, PartialEq, Eq)]
pub struct _ENTRY {
    pub offset: u32,
    pub size: u32,
}

/// Native: `struct _BSP_NODE` (`sizeof == 24`, `0x18`) @ `.h:20455`
#[derive(Debug, Clone, Copy, Default, PartialEq)]
pub struct _BSP_NODE {
    pub f_normal_id: u32,
    pub d: f32,
    pub front: i16,
    pub back: i16,
    pub bb_min: [i16; 3],
    pub bb_max: [i16; 3],
}

/// Native: `struct _BSP_LEAF` (`sizeof == 25`, `0x19`) @ `.h:20464`
#[derive(Debug, Clone, Copy, Default, PartialEq, Eq)]
pub struct _BSP_LEAF {
    pub r#type: u8,
    pub face_num: u16,
    pub face_start_id: u32,
    pub m_group_num: u16,
    pub m_group_start_id: u32,
    pub bb_min: [i16; 3],
    pub bb_max: [i16; 3],
}

/// Native: `struct _BSP_C_FACE` (`sizeof == 24`, `0x18`) @ `.c:568621-568628`
#[derive(Debug, Clone, Copy, Default, PartialEq)]
pub struct _BSP_C_FACE {
    pub Attr: u8,
    pub VNum: u16,
    pub VStartId: u32,
    pub MatGIndex: u16,
    pub Normal: [f32; 4],
}

/// Native: `struct _TOOL_COL_LINE` (`sizeof == 16`, `0x10`) @ `.c:574350`
#[derive(Debug, Clone, Copy, Default, PartialEq)]
pub struct _TOOL_COL_LINE {
    pub attr: u32,
    pub start_v: u16,
    pub end_v: u16,
    pub height: f32,
    pub front: u16,
    pub back: u16,
}

/// Walls on a straight line.
#[derive(Debug, Default)]
struct WallScan {
    /// Unless a wall seen from behind is nearer.
    nearest_front: Option<([f32; 3], usize)>,
    last_line: Option<usize>,
    front: usize,
    back: usize,
}

/// Native: `struct _TOOL_COL_LEAF` (`sizeof == 6`) @ `.c:574419`
#[derive(Debug, Clone, Copy, Default, PartialEq, Eq)]
pub struct _TOOL_COL_LEAF {
    pub start_id: u32,
    pub line_num: u16,
}

#[derive(Debug, Clone, Copy, Default)]
struct _BSP_READ_FACE {
    v_num: u16,
    v_start_id: u32,
}

#[derive(Debug, Clone, Copy, Default)]
struct _BSP_READ_M_GROUP {
    attr: u16,
    face_num: u16,
    face_start_id: u32,
    mtl_id: i16,
    pos: [f32; 3],
    scale: f32,
    object_id: u16,
}

#[derive(Debug, Clone)]
struct ParsedAniObject {
    parent: u16,
    pos: [f32; 3],
    quat: [f32; 4],
    s_matrix: [[f32; 4]; 4],
    pos_track0: Option<[f32; 3]>,
    rot_track0: Option<[f32; 4]>,
    scale_track0: Option<([f32; 3], [f32; 4])>,
}

/// Fast header + root-AABB + leaf-count summary for `--check-config` without allocating face buffers.
#[derive(Debug, Clone, Copy, PartialEq, Eq)]
pub struct BspManifestSummary {
    pub bb_min: [i16; 3],
    pub bb_max: [i16; 3],
    pub node_count: usize,
    pub leaf_count: usize,
    pub face_count: usize,
    pub ebp_line_count: usize,
}

/// Native: `class CBsp` (`LoadBsp` @ `0x140442E50`, `LoadExtBsp` @ `0x140444600`).
/// Thread-safe (`Send + Sync`) immutable collision representation shareable via `Arc<CBsp>`
/// Horizontal invisible floor patch registered by `wall_edits::apply` (e.g. Crag Mine `SectorRMPlug`).
#[derive(Debug, Clone, Copy, PartialEq)]
pub struct FloorPatch {
    pub name: &'static str,
    pub y: f32,
    pub x_min: f32,
    pub x_max: f32,
    pub z_min: f32,
    pub z_max: f32,
}

impl FloorPatch {
    #[inline]
    pub fn contains_xz(&self, x: f32, z: f32) -> bool {
        x >= self.x_min && x <= self.x_max && z >= self.z_min && z <= self.z_max
    }
}

/// across channel maps (`_ch2`, `_ch3`) that reference identical `.bsp`/`.ebp` binaries.
#[derive(Debug, Clone)]
pub struct CBsp {
    pub m_bLoaded: bool,
    pub m_bLoadedEbp: bool,
    pub bb_min: [i16; 3],
    pub bb_max: [i16; 3],
    pub mCNNormal: Vec<[f32; 3]>,
    pub mCFaceId: Vec<u32>,
    pub mNode: Vec<_BSP_NODE>,
    pub mLeaf: Vec<_BSP_LEAF>,
    pub mCVertex: Vec<[f32; 3]>,
    pub mCVertexId: Vec<u32>,
    pub mCFace: Vec<_BSP_C_FACE>,
    /// Outward-tested inward edge planes (`[nx, ny, nz, d]`) indexed by `face.VStartId + edge_idx`.
    pub mCNEdgeNormal: Vec<[f32; 4]>,
    pub mCFVertex: Vec<[f32; 3]>,
    pub mCFLine: Vec<_TOOL_COL_LINE>,
    pub mCFLineId: Vec<u16>,
    pub mCFLeaf: Vec<_TOOL_COL_LEAF>,
    pub mCFNormal: Vec<[f32; 4]>,
    /// Mean direction of the walls at a corner.
    pub mCFVNormal: Vec<[f32; 3]>,
    /// Invisible floor patches applied in-memory without mutating `.bsp` files.
    pub extra_floors: Vec<FloorPatch>,
}

impl Default for CBsp {
    /// Lightweight default bounds (`[-500..500]`, `11x11 = 121` sectors) for synthetic unit-test maps.
    fn default() -> Self {
        Self {
            m_bLoaded: false,
            m_bLoadedEbp: false,
            bb_min: [-500, -500, -500],
            bb_max: [500, 500, 500],
            mCNNormal: Vec::new(),
            mCFaceId: Vec::new(),
            mNode: Vec::new(),
            mLeaf: Vec::new(),
            mCVertex: Vec::new(),
            mCVertexId: Vec::new(),
            mCFace: Vec::new(),
            mCNEdgeNormal: Vec::new(),
            mCFVertex: Vec::new(),
            mCFLine: Vec::new(),
            mCFLineId: Vec::new(),
            mCFLeaf: Vec::new(),
            mCFNormal: Vec::new(),
            mCFVNormal: Vec::new(),
            extra_floors: Vec::new(),
        }
    }
}

impl CBsp {
    #[inline]
    fn read_u16(b: &[u8], off: usize) -> u16 {
        u16::from_le_bytes([b[off], b[off + 1]])
    }

    #[inline]
    fn read_i16(b: &[u8], off: usize) -> i16 {
        i16::from_le_bytes([b[off], b[off + 1]])
    }

    #[inline]
    fn read_u32(b: &[u8], off: usize) -> u32 {
        u32::from_le_bytes([b[off], b[off + 1], b[off + 2], b[off + 3]])
    }

    #[inline]
    fn read_i32(b: &[u8], off: usize) -> i32 {
        i32::from_le_bytes([b[off], b[off + 1], b[off + 2], b[off + 3]])
    }

    #[inline]
    fn read_f32(b: &[u8], off: usize) -> f32 {
        f32::from_le_bytes([b[off], b[off + 1], b[off + 2], b[off + 3]])
    }

    /// Validates BSP v39 + EBP v20 headers, sequential section lengths, leaf parity, and extracts
    /// root `mNode[1].bb_min/bb_max` in `< 50 us` without allocating collision face arrays.
    pub fn inspect_manifest_headers(
        map_name: &str,
        bsp_bytes: &[u8],
        ebp_bytes: &[u8],
    ) -> Result<BspManifestSummary, WorldError> {
        if bsp_bytes.len() < BSP_HEADER_SIZE {
            return Err(WorldError::InvalidBspHeader {
                map: map_name.to_string(),
                version: 0,
                len: bsp_bytes.len(),
            });
        }
        let ver = Self::read_u32(bsp_bytes, 0);
        if ver != BSP_VERSION_V39 {
            return Err(WorldError::InvalidBspHeader {
                map: map_name.to_string(),
                version: ver,
                len: bsp_bytes.len(),
            });
        }

        let mut pairs = [_ENTRY::default(); 85];
        for (i, slot) in pairs.iter_mut().enumerate() {
            let off = 4 + i * 8;
            slot.offset = Self::read_u32(bsp_bytes, off);
            slot.size = Self::read_u32(bsp_bytes, off + 4);
        }

        let seq_needed: usize = pairs[0..=52]
            .iter()
            .fold(BSP_HEADER_SIZE, |acc, e| acc.saturating_add(e.size as usize));
        if bsp_bytes.len() < seq_needed {
            return Err(WorldError::TruncatedBspStream {
                map: map_name.to_string(),
                section: "ReadMatGroup(0..=52)",
                needed: seq_needed,
                actual: bsp_bytes.len(),
            });
        }

        let node_off = BSP_HEADER_SIZE + (pairs[0].size as usize) + (pairs[1].size as usize);
        let node_count = (pairs[2].size as usize) / 24;
        let leaf_count = (pairs[3].size as usize) / 25;
        let face_count = (pairs[49].size as usize) / 6;

        let (bb_min, bb_max) = if node_count > 1 {
            let n1 = node_off + 24; // root is mNode[1] (`.c:168111-168112`)
            (
                [
                    Self::read_i16(bsp_bytes, n1 + 12),
                    Self::read_i16(bsp_bytes, n1 + 14),
                    Self::read_i16(bsp_bytes, n1 + 16),
                ],
                [
                    Self::read_i16(bsp_bytes, n1 + 18),
                    Self::read_i16(bsp_bytes, n1 + 20),
                    Self::read_i16(bsp_bytes, n1 + 22),
                ],
            )
        } else {
            ([-500, -500, -500], [500, 500, 500])
        };

        if ebp_bytes.len() < EBP_HEADER_SIZE {
            return Err(WorldError::InvalidEbpHeader {
                map: map_name.to_string(),
                version: 0,
                len: ebp_bytes.len(),
            });
        }
        let ever = Self::read_u32(ebp_bytes, 0);
        if ever != EBP_VERSION_V20 {
            return Err(WorldError::InvalidEbpHeader {
                map: map_name.to_string(),
                version: ever,
                len: ebp_bytes.len(),
            });
        }
        let mut epairs = [_ENTRY::default(); 48];
        for (i, slot) in epairs.iter_mut().enumerate() {
            let off = 4 + i * 8;
            slot.offset = Self::read_u32(ebp_bytes, off);
            slot.size = Self::read_u32(ebp_bytes, off + 4);
        }
        let ebp_needed: usize = epairs[0..=3]
            .iter()
            .fold(EBP_HEADER_SIZE, |acc, e| acc.saturating_add(e.size as usize));
        if ebp_bytes.len() < ebp_needed {
            return Err(WorldError::TruncatedEbpStream {
                map: map_name.to_string(),
                section: "CFLeaf(0..=3)",
                needed: ebp_needed,
                actual: ebp_bytes.len(),
            });
        }
        let ebp_leaves = (epairs[3].size as usize) / 6;
        if ebp_leaves != 0 && ebp_leaves != leaf_count {
            return Err(WorldError::EbpLeafParityMismatch {
                map: map_name.to_string(),
                bsp_leaves: leaf_count,
                ebp_leaves,
            });
        }

        Ok(BspManifestSummary {
            bb_min,
            bb_max,
            node_count,
            leaf_count,
            face_count,
            ebp_line_count: (epairs[1].size as usize) / 16,
        })
    }

    /// Parses `<map>.r3m` (`LoadIndependenceR3M` @ `0x1404492D0`, `.c:577476-577555`) and returns
    /// per-material `no_collision` flags (`(m_Layer[0].m_dwFlag & (1 << 17)) != 0`).
    pub fn parse_r3m_no_collision_flags(r3m_bytes: &[u8]) -> Vec<bool> {
        if r3m_bytes.len() < 8 {
            return Vec::new();
        }
        let ver = Self::read_f32(r3m_bytes, 0);
        if (ver - 1.1).abs() > 1e-3 {
            return Vec::new();
        }
        let mat_num = Self::read_i32(r3m_bytes, 4);
        if mat_num <= 0 || mat_num > 4096 {
            return Vec::new();
        }
        let count = mat_num as usize;
        let mut out = Vec::with_capacity(count);
        let mut cursor = 8usize;

        for _ in 0..count {
            if cursor + 144 > r3m_bytes.len() {
                break;
            }
            let layer_num = Self::read_i32(r3m_bytes, cursor).max(0) as usize;
            cursor += 144;
            let layers_bytes = layer_num.saturating_mul(46);
            if cursor + layers_bytes > r3m_bytes.len() {
                break;
            }
            let no_col = if layer_num > 0 {
                // `_ONE_LAYER::m_dwFlag` sits at byte +14..+18 inside each 46-byte layer (`.h:20105`).
                let layer0_flag = Self::read_u32(r3m_bytes, cursor + 14);
                (layer0_flag & R3M_FLAG_NO_COLLISION_BIT) != 0
            } else {
                false
            };
            out.push(no_col);
            cursor += layers_bytes;
        }

        out
    }

    /// Native: `CBsp::LoadBsp` @ `0x140442E50` (`.c:573351-573608`) +
    /// `CBsp::ReadDynamicDataFillVertexBuffer` (`IsServerMode` branch @ `.c:569233-569255`).
    pub fn LoadBsp_FromBytes(
        map_name: &str,
        bsp_bytes: &[u8],
        r3m_bytes: Option<&[u8]>,
    ) -> Result<Self, WorldError> {
        if bsp_bytes.len() < BSP_HEADER_SIZE {
            return Err(WorldError::InvalidBspHeader {
                map: map_name.to_string(),
                version: 0,
                len: bsp_bytes.len(),
            });
        }
        let ver = Self::read_u32(bsp_bytes, 0);
        if ver != BSP_VERSION_V39 {
            return Err(WorldError::InvalidBspHeader {
                map: map_name.to_string(),
                version: ver,
                len: bsp_bytes.len(),
            });
        }

        let mut pairs = [_ENTRY::default(); 85];
        for (i, slot) in pairs.iter_mut().enumerate() {
            let off = 4 + i * 8;
            slot.offset = Self::read_u32(bsp_bytes, off);
            slot.size = Self::read_u32(bsp_bytes, off + 4);
        }

        let mut cursor = BSP_HEADER_SIZE;
        let mut take_slice = |pair_idx: usize, name: &'static str| -> Result<&[u8], WorldError> {
            let sz = pairs[pair_idx].size as usize;
            let end = cursor.saturating_add(sz);
            if end > bsp_bytes.len() {
                return Err(WorldError::TruncatedBspStream {
                    map: map_name.to_string(),
                    section: name,
                    needed: end,
                    actual: bsp_bytes.len(),
                });
            }
            let s = &bsp_bytes[cursor..end];
            cursor = end;
            Ok(s)
        };

        // Sequential pairs 0..=7
        let s_cplanes = take_slice(0, "CPlanes")?;
        let s_cface_id = take_slice(1, "CFaceId")?;
        let s_node = take_slice(2, "Node")?;
        let s_leaf = take_slice(3, "Leaf")?;
        let _s_mat_in_leaf = take_slice(4, "MatListInLeaf")?;
        let s_object = take_slice(5, "Object")?;
        let s_track = take_slice(6, "Track")?;
        let _s_event_obj = take_slice(7, "EventObjectID")?;

        // Pairs 8..=42: ReadSpare[0..34]
        for idx in 8..=42 {
            let _ = take_slice(idx, "ReadSpare")?;
        }

        // Pairs 43..=52: Dynamic geometry stream
        let s_bvert = take_slice(43, "BVertex")?;
        let s_wvert = take_slice(44, "WVertex")?;
        let s_fvert = take_slice(45, "FVertex")?;
        let _s_vcolor = take_slice(46, "VertexColor")?;
        let _s_uv = take_slice(47, "UV")?;
        let _s_lgt_uv = take_slice(48, "LgtUV")?;
        let s_face = take_slice(49, "Face")?;
        let s_face_id = take_slice(50, "FaceId")?;
        let s_vertex_id = take_slice(51, "VertexId")?;
        let s_mat_group = take_slice(52, "ReadMatGroup")?;

        // Parse CPlanes (`12 B` each)
        let plane_cnt = s_cplanes.len() / 12;
        let mut mCNNormal = Vec::with_capacity(plane_cnt);
        for i in 0..plane_cnt {
            let o = i * 12;
            mCNNormal.push([
                Self::read_f32(s_cplanes, o),
                Self::read_f32(s_cplanes, o + 4),
                Self::read_f32(s_cplanes, o + 8),
            ]);
        }

        // Parse CFaceId (`4 B` each)
        let cfid_cnt = s_cface_id.len() / 4;
        let mut mCFaceId = Vec::with_capacity(cfid_cnt);
        for i in 0..cfid_cnt {
            mCFaceId.push(Self::read_u32(s_cface_id, i * 4));
        }

        // Parse Node (`24 B` each)
        let node_cnt = s_node.len() / 24;
        let mut mNode = Vec::with_capacity(node_cnt);
        for i in 0..node_cnt {
            let o = i * 24;
            mNode.push(_BSP_NODE {
                f_normal_id: Self::read_u32(s_node, o),
                d: Self::read_f32(s_node, o + 4),
                front: Self::read_i16(s_node, o + 8),
                back: Self::read_i16(s_node, o + 10),
                bb_min: [
                    Self::read_i16(s_node, o + 12),
                    Self::read_i16(s_node, o + 14),
                    Self::read_i16(s_node, o + 16),
                ],
                bb_max: [
                    Self::read_i16(s_node, o + 18),
                    Self::read_i16(s_node, o + 20),
                    Self::read_i16(s_node, o + 22),
                ],
            });
        }

        // Parse Leaf (`25 B` each)
        let leaf_cnt = s_leaf.len() / 25;
        let mut mLeaf = Vec::with_capacity(leaf_cnt);
        for i in 0..leaf_cnt {
            let o = i * 25;
            mLeaf.push(_BSP_LEAF {
                r#type: s_leaf[o],
                face_num: Self::read_u16(s_leaf, o + 1),
                face_start_id: Self::read_u32(s_leaf, o + 3),
                m_group_num: Self::read_u16(s_leaf, o + 7),
                m_group_start_id: Self::read_u32(s_leaf, o + 9),
                bb_min: [
                    Self::read_i16(s_leaf, o + 13),
                    Self::read_i16(s_leaf, o + 15),
                    Self::read_i16(s_leaf, o + 17),
                ],
                bb_max: [
                    Self::read_i16(s_leaf, o + 19),
                    Self::read_i16(s_leaf, o + 21),
                    Self::read_i16(s_leaf, o + 23),
                ],
            });
        }

        let (bb_min, bb_max) = if let Some(root) = mNode.get(1) {
            (root.bb_min, root.bb_max)
        } else {
            ([-500, -500, -500], [500, 500, 500])
        };

        // Parse animated objects (`88 B` each) & precompute `t = 0.0` world matrices (`ConvAniObject` + `GetObjectMatrix`)
        let obj_matrices = Self::build_object_t0_matrices(s_object, s_track);

        // Parse temporary Face (`6 B`), FaceId (`4 B`), VertexId (`4 B`), ReadMatGroup (`42 B`)
        let face_cnt = s_face.len() / 6;
        let mut read_faces = Vec::with_capacity(face_cnt);
        for i in 0..face_cnt {
            let o = i * 6;
            read_faces.push(_BSP_READ_FACE {
                v_num: Self::read_u16(s_face, o),
                v_start_id: Self::read_u32(s_face, o + 2),
            });
        }

        let fid_cnt = s_face_id.len() / 4;
        let mut face_ids = Vec::with_capacity(fid_cnt);
        for i in 0..fid_cnt {
            face_ids.push(Self::read_u32(s_face_id, i * 4));
        }

        let vid_cnt = s_vertex_id.len() / 4;
        let mut vertex_ids = Vec::with_capacity(vid_cnt);
        for i in 0..vid_cnt {
            vertex_ids.push(Self::read_u32(s_vertex_id, i * 4));
        }

        let mg_cnt = s_mat_group.len() / 42;
        let mut mat_groups = Vec::with_capacity(mg_cnt);
        for i in 0..mg_cnt {
            let o = i * 42;
            mat_groups.push(_BSP_READ_M_GROUP {
                attr: Self::read_u16(s_mat_group, o),
                face_num: Self::read_u16(s_mat_group, o + 2),
                face_start_id: Self::read_u32(s_mat_group, o + 4),
                mtl_id: Self::read_i16(s_mat_group, o + 8),
                pos: [
                    Self::read_f32(s_mat_group, o + 24),
                    Self::read_f32(s_mat_group, o + 28),
                    Self::read_f32(s_mat_group, o + 32),
                ],
                scale: Self::read_f32(s_mat_group, o + 36),
                object_id: Self::read_u16(s_mat_group, o + 40),
            });
        }

        let r3m_no_col = r3m_bytes
            .map(Self::parse_r3m_no_collision_flags)
            .unwrap_or_default();

        // `CBsp::OnlyStoreCollisionStructure` @ `0x14043B3C0` (`.c:568484-568712`)
        let bvert_cnt = s_bvert.len() / 3;
        let wvert_cnt = s_wvert.len() / 6;
        let fvert_cnt = s_fvert.len() / 12;
        let total_verts = bvert_cnt + wvert_cnt + fvert_cnt;

        let mut mCVertex = vec![[0.0f32; 3]; total_verts];
        let mut mCVertexId = Vec::with_capacity(vid_cnt);
        let mut mCFace = vec![_BSP_C_FACE::default(); face_cnt];

        for (mg_idx, mg) in mat_groups.iter().enumerate() {
            let v_mode = if (mg.attr & 0x8000) != 0 {
                1u8 // BVertex (i8[3])
            } else if (mg.attr & 0x4000) != 0 {
                2u8 // WVertex (i16[3])
            } else {
                4u8 // FVertex (f32[3])
            };
            let v_base_offset = if v_mode == 2 { bvert_cnt } else { 0 };
            let obj_mat = if mg.object_id > 0 {
                obj_matrices.get(usize::from(mg.object_id - 1))
            } else {
                None
            };
            let mat_no_col = if mg.mtl_id >= 0 {
                r3m_no_col
                    .get(mg.mtl_id as usize)
                    .copied()
                    .unwrap_or(false)
            } else {
                false
            };

            let f_count = usize::from(mg.face_num);
            let f_start = mg.face_start_id as usize;
            for f_off in 0..f_count {
                let Some(&face_idx_u32) = face_ids.get(f_start + f_off) else {
                    break;
                };
                let face_idx = face_idx_u32 as usize;
                let Some(&rf) = read_faces.get(face_idx) else {
                    continue;
                };

                let c_vstart = mCVertexId.len() as u32;
                let v_num = usize::from(rf.v_num);
                let orig_vstart = rf.v_start_id as usize;

                for vi in 0..v_num {
                    let raw_vid = vertex_ids.get(orig_vstart + vi).copied().unwrap_or(0) as usize;
                    let local_pt = match v_mode {
                        1 => {
                            let bo = raw_vid * 3;
                            if bo + 3 <= s_bvert.len() {
                                [
                                    (f32::from(s_bvert[bo] as i8) / 127.0) * mg.scale + mg.pos[0],
                                    (f32::from(s_bvert[bo + 1] as i8) / 127.0) * mg.scale
                                        + mg.pos[1],
                                    (f32::from(s_bvert[bo + 2] as i8) / 127.0) * mg.scale
                                        + mg.pos[2],
                                ]
                            } else {
                                [0.0; 3]
                            }
                        }
                        2 => {
                            let wo = raw_vid * 6;
                            if wo + 6 <= s_wvert.len() {
                                [
                                    (f32::from(Self::read_i16(s_wvert, wo)) / 32767.0) * mg.scale
                                        + mg.pos[0],
                                    (f32::from(Self::read_i16(s_wvert, wo + 2)) / 32767.0)
                                        * mg.scale
                                        + mg.pos[1],
                                    (f32::from(Self::read_i16(s_wvert, wo + 4)) / 32767.0)
                                        * mg.scale
                                        + mg.pos[2],
                                ]
                            } else {
                                [0.0; 3]
                            }
                        }
                        _ => {
                            let fo = raw_vid * 12;
                            if fo + 12 <= s_fvert.len() {
                                [
                                    Self::read_f32(s_fvert, fo),
                                    Self::read_f32(s_fvert, fo + 4),
                                    Self::read_f32(s_fvert, fo + 8),
                                ]
                            } else {
                                [0.0; 3]
                            }
                        }
                    };

                    let world_pt = match obj_mat {
                        Some(m) => transform_point_mat4(local_pt, m),
                        None => local_pt,
                    };
                    let dst_vid = v_base_offset + raw_vid;
                    if let Some(slot) = mCVertex.get_mut(dst_vid) {
                        *slot = world_pt;
                    }
                    mCVertexId.push(dst_vid as u32);
                }

                let mut attr = if mat_no_col {
                    FACE_ATTR_NO_COLLISION
                } else {
                    0u8
                };
                let normal = if v_num >= 3 {
                    let i0 = mCVertexId[c_vstart as usize] as usize;
                    let i1 = mCVertexId[c_vstart as usize + 1] as usize;
                    let i2 = mCVertexId[c_vstart as usize + 2] as usize;
                    let p0 = mCVertex.get(i0).copied().unwrap_or([0.0; 3]);
                    let p1 = mCVertex.get(i1).copied().unwrap_or([0.0; 3]);
                    let p2 = mCVertex.get(i2).copied().unwrap_or([0.0; 3]);
                    match GetNormal_Checked(p0, p1, p2) {
                        Some(n) => n,
                        None => {
                            attr |= FACE_ATTR_NO_COLLISION;
                            [0.0, 0.0, 1.0, 0.0]
                        }
                    }
                } else {
                    attr |= FACE_ATTR_NO_COLLISION;
                    [0.0, 0.0, 1.0, 0.0]
                };

                mCFace[face_idx] = _BSP_C_FACE {
                    Attr: attr,
                    VNum: rf.v_num,
                    VStartId: c_vstart,
                    MatGIndex: mg_idx as u16,
                    Normal: normal,
                };
            }
        }

        let mut bsp = Self {
            m_bLoaded: true,
            m_bLoadedEbp: false,
            bb_min,
            bb_max,
            mCNNormal,
            mCFaceId,
            mNode,
            mLeaf,
            mCVertex,
            mCVertexId,
            mCFace,
            mCNEdgeNormal: Vec::new(),
            mCFVertex: Vec::new(),
            mCFLine: Vec::new(),
            mCFLineId: Vec::new(),
            mCFLeaf: Vec::new(),
            mCFNormal: Vec::new(),
            mCFVNormal: Vec::new(),
            extra_floors: Vec::new(),
        };
        bsp.MakeEdgeNormal();
        Ok(bsp)
    }

    fn build_object_t0_matrices(s_object: &[u8], s_track: &[u8]) -> Vec<[[f32; 4]; 4]> {
        let obj_cnt = s_object.len() / 88;
        if obj_cnt == 0 {
            return Vec::new();
        }
        let mut parsed = Vec::with_capacity(obj_cnt);
        for i in 0..obj_cnt {
            let o = i * 88;
            let mut parent = Self::read_u16(s_object, o + 2);
            if usize::from(parent) >= obj_cnt {
                parent = 0; // Native `.c:573599-573600` cycle guard
            }
            let pos_cnt = Self::read_i32(s_object, o + 8).max(0) as usize;
            let rot_cnt = Self::read_i32(s_object, o + 12).max(0) as usize;
            let scale_cnt = Self::read_i32(s_object, o + 16).max(0) as usize;

            let scale = [
                Self::read_f32(s_object, o + 20),
                Self::read_f32(s_object, o + 24),
                Self::read_f32(s_object, o + 28),
            ];
            let scale_quat = [
                Self::read_f32(s_object, o + 32),
                Self::read_f32(s_object, o + 36),
                Self::read_f32(s_object, o + 40),
                Self::read_f32(s_object, o + 44),
            ];
            let pos = [
                Self::read_f32(s_object, o + 48),
                Self::read_f32(s_object, o + 52),
                Self::read_f32(s_object, o + 56),
            ];
            let quat = [
                Self::read_f32(s_object, o + 60),
                Self::read_f32(s_object, o + 64),
                Self::read_f32(s_object, o + 68),
                Self::read_f32(s_object, o + 72),
            ];
            let rot_off = Self::read_i32(s_object, o + 76).max(0) as usize;
            let scale_off = Self::read_i32(s_object, o + 80).max(0) as usize;
            let pos_off = Self::read_i32(s_object, o + 84).max(0) as usize;

            let s_matrix = build_scale_axis_matrix(scale, scale_quat);

            let pos_track0 = if pos_cnt > 0 && pos_off + 16 <= s_track.len() {
                Some([
                    Self::read_f32(s_track, pos_off + 4),
                    Self::read_f32(s_track, pos_off + 8),
                    Self::read_f32(s_track, pos_off + 12),
                ])
            } else {
                None
            };
            let rot_track0 = if rot_cnt > 0 && rot_off + 20 <= s_track.len() {
                Some([
                    Self::read_f32(s_track, rot_off + 4),
                    Self::read_f32(s_track, rot_off + 8),
                    Self::read_f32(s_track, rot_off + 12),
                    Self::read_f32(s_track, rot_off + 16),
                ])
            } else {
                None
            };
            let scale_track0 = if scale_cnt > 0 && scale_off + 32 <= s_track.len() {
                Some((
                    [
                        Self::read_f32(s_track, scale_off + 4),
                        Self::read_f32(s_track, scale_off + 8),
                        Self::read_f32(s_track, scale_off + 12),
                    ],
                    [
                        Self::read_f32(s_track, scale_off + 16),
                        Self::read_f32(s_track, scale_off + 20),
                        Self::read_f32(s_track, scale_off + 24),
                        Self::read_f32(s_track, scale_off + 28),
                    ],
                ))
            } else {
                None
            };

            parsed.push(ParsedAniObject {
                parent,
                pos,
                quat,
                s_matrix,
                pos_track0,
                rot_track0,
                scale_track0,
            });
        }

        let mut out = Vec::with_capacity(obj_cnt);
        for idx in 0..obj_cnt {
            let mut chain = Vec::new();
            let mut cur = idx;
            for _ in 0..16 {
                chain.push(cur);
                let p = parsed[cur].parent;
                if p == 0 || usize::from(p - 1) >= obj_cnt || usize::from(p - 1) == cur {
                    break;
                }
                cur = usize::from(p - 1);
            }
            let mut world = IDENTITY_MAT4;
            for &node_idx in chain.iter().rev() {
                let local = eval_ani_matrix_t0(&parsed[node_idx]);
                world = MatrixMultiply(&world, &local);
            }
            GetMatrixFrom3DSMAXMatrix(&mut world);
            out.push(world);
        }
        out
    }

    /// Native: `CBsp::MakeEdgeNormal` @ `0x14043B930` (RVA `0x43B930`, `.c:568716-568912`).
    /// Precomputes inward-pointing unit edge planes `[nx, ny, nz, d]` for every collision face edge.
    pub fn MakeEdgeNormal(&mut self) {
        self.mCNEdgeNormal = vec![[0.0, 0.0, 1.0, 0.0]; self.mCVertexId.len()];

        for face in &self.mCFace {
            let v_num = usize::from(face.VNum);
            if v_num == 0 {
                continue;
            }
            let v_start = face.VStartId as usize;
            if v_start + v_num > self.mCVertexId.len() {
                continue;
            }

            let mut cx = 0.0f32;
            let mut cy = 0.0f32;
            let mut cz = 0.0f32;
            for k in 0..v_num {
                let vid = self.mCVertexId[v_start + k] as usize;
                let p = self.mCVertex[vid];
                cx += p[0];
                cy += p[1];
                cz += p[2];
            }
            let inv = 1.0 / (v_num as f32);
            let centroid = [cx * inv, cy * inv, cz * inv];

            for k in 0..v_num {
                let vid_a = self.mCVertexId[v_start + k] as usize;
                let vid_b = self.mCVertexId[v_start + ((k + 1) % v_num)] as usize;
                let pa = self.mCVertex[vid_a];
                let pb = self.mCVertex[vid_b];

                let ex = pb[0] - pa[0];
                let ey = pb[1] - pa[1];
                let ez = pb[2] - pa[2];
                let len_sq = ex * ex + ey * ey + ez * ez;
                if len_sq == 0.0 {
                    self.mCNEdgeNormal[v_start + k] = [0.0, 0.0, 1.0, 0.0];
                    continue;
                }

                // Orthogonal projection from edge line `pa -> pb` toward face centroid (`.c:568865-568886`)
                let t = ((pa[0] - centroid[0]) * ex
                    + (pa[1] - centroid[1]) * ey
                    + (pa[2] - centroid[2]) * ez)
                    / len_sq;
                let ix = centroid[0] - (pa[0] - t * ex);
                let iy = centroid[1] - (pa[1] - t * ey);
                let iz = centroid[2] - (pa[2] - t * ez);

                if ix.abs() >= 0.01 || iy.abs() >= 0.01 || iz.abs() >= 0.01 {
                    let ilen = (ix * ix + iy * iy + iz * iz).sqrt();
                    let nx = ix / ilen;
                    let ny = iy / ilen;
                    let nz = iz / ilen;
                    let d = nx * pb[0] + ny * pb[1] + nz * pb[2];
                    self.mCNEdgeNormal[v_start + k] = [nx, ny, nz, d];
                } else {
                    self.mCNEdgeNormal[v_start + k] = [0.0, 0.0, 1.0, 0.0];
                }
            }
        }
    }

    /// Native: `CBsp::LoadExtBsp` @ `0x140444600` (RVA `0x444600`, `.c:574281-574487`).
    /// Consumes EBP v20 sections sequentially from byte `388` and runs `SetCFNormal`.
    pub fn LoadExtBsp_FromBytes(
        &mut self,
        map_name: &str,
        ebp_bytes: &[u8],
    ) -> Result<(), WorldError> {
        if ebp_bytes.len() < EBP_HEADER_SIZE {
            return Err(WorldError::InvalidEbpHeader {
                map: map_name.to_string(),
                version: 0,
                len: ebp_bytes.len(),
            });
        }
        let ver = Self::read_u32(ebp_bytes, 0);
        if ver != EBP_VERSION_V20 {
            return Err(WorldError::InvalidEbpHeader {
                map: map_name.to_string(),
                version: ver,
                len: ebp_bytes.len(),
            });
        }

        let mut pairs = [_ENTRY::default(); 48];
        for (i, slot) in pairs.iter_mut().enumerate() {
            let off = 4 + i * 8;
            slot.offset = Self::read_u32(ebp_bytes, off);
            slot.size = Self::read_u32(ebp_bytes, off + 4);
        }

        let mut cursor = EBP_HEADER_SIZE;
        let mut take_slice = |pair_idx: usize, name: &'static str| -> Result<&[u8], WorldError> {
            let sz = pairs[pair_idx].size as usize;
            let end = cursor.saturating_add(sz);
            if end > ebp_bytes.len() {
                return Err(WorldError::TruncatedEbpStream {
                    map: map_name.to_string(),
                    section: name,
                    needed: end,
                    actual: ebp_bytes.len(),
                });
            }
            let s = &ebp_bytes[cursor..end];
            cursor = end;
            Ok(s)
        };

        let s_cfvert = take_slice(0, "CFVertex")?;
        let s_cfline = take_slice(1, "CFLine")?;
        let s_cfline_id = take_slice(2, "CFLineId")?;
        let s_cfleaf = take_slice(3, "CFLeaf")?;

        let cfleaf_cnt = s_cfleaf.len() / 6;
        if cfleaf_cnt != 0 && !self.mLeaf.is_empty() && cfleaf_cnt != self.mLeaf.len() {
            return Err(WorldError::EbpLeafParityMismatch {
                map: map_name.to_string(),
                bsp_leaves: self.mLeaf.len(),
                ebp_leaves: cfleaf_cnt,
            });
        }

        let v_cnt = s_cfvert.len() / 12;
        self.mCFVertex = Vec::with_capacity(v_cnt);
        for i in 0..v_cnt {
            let o = i * 12;
            self.mCFVertex.push([
                Self::read_f32(s_cfvert, o),
                Self::read_f32(s_cfvert, o + 4),
                Self::read_f32(s_cfvert, o + 8),
            ]);
        }

        let l_cnt = s_cfline.len() / 16;
        self.mCFLine = Vec::with_capacity(l_cnt);
        for i in 0..l_cnt {
            let o = i * 16;
            self.mCFLine.push(_TOOL_COL_LINE {
                attr: Self::read_u32(s_cfline, o),
                start_v: Self::read_u16(s_cfline, o + 4),
                end_v: Self::read_u16(s_cfline, o + 6),
                height: Self::read_f32(s_cfline, o + 8),
                front: Self::read_u16(s_cfline, o + 12),
                back: Self::read_u16(s_cfline, o + 14),
            });
        }

        let lid_cnt = s_cfline_id.len() / 2;
        self.mCFLineId = Vec::with_capacity(lid_cnt);
        for i in 0..lid_cnt {
            self.mCFLineId.push(Self::read_u16(s_cfline_id, i * 2));
        }

        self.mCFLeaf = Vec::with_capacity(cfleaf_cnt);
        for i in 0..cfleaf_cnt {
            let o = i * 6;
            self.mCFLeaf.push(_TOOL_COL_LEAF {
                start_id: Self::read_u32(s_cfleaf, o),
                line_num: Self::read_u16(s_cfleaf, o + 4),
            });
        }

        self.SetCFNormal();
        self.m_bLoadedEbp = true;
        Ok(())
    }

    /// Native: `CBsp::SetCFNormal` @ `0x14043DA00` (RVA `0x43DA00`, `.c:570042-570127`).
    pub fn SetCFNormal(&mut self) {
        self.mCFNormal = Vec::with_capacity(self.mCFLine.len());
        for line in &self.mCFLine {
            let p_start = self
                .mCFVertex
                .get(usize::from(line.start_v))
                .copied()
                .unwrap_or([0.0; 3]);
            let p_end = self
                .mCFVertex
                .get(usize::from(line.end_v))
                .copied()
                .unwrap_or([0.0; 3]);
            let p_end_top = [p_end[0], p_end[1] + line.height, p_end[2]];
            let n = GetNormal_Checked(p_start, p_end_top, p_end).unwrap_or([0.0, 0.0, 1.0, 0.0]);
            self.mCFNormal.push(n);
        }
        // The first line and the first vertex are never used.
        self.mCFVNormal = vec![[0.0; 3]; self.mCFVertex.len()];
        for (line, n) in self.mCFLine.iter().zip(&self.mCFNormal).skip(1) {
            for v in [line.start_v, line.end_v] {
                if let Some(sum) = self.mCFVNormal.get_mut(usize::from(v)) {
                    (0..3).for_each(|i| sum[i] += n[i]);
                }
            }
        }
        for n in &mut self.mCFVNormal {
            let len = dot3(*n, *n).sqrt();
            if len > 0.0 {
                n.iter_mut().for_each(|x| *x /= len);
            }
        }
    }

    /// Native: `CBsp::IsLoaded` @ `0x140457B20` (RVA `0x457B20`, `.c:586444-586449`)
    #[inline]
    pub fn IsLoaded(&self) -> bool {
        self.m_bLoaded
    }

    /// Native: `CBsp::GetLeafNum` @ `0x140440330` (`.c:571669-571678`) +
    /// `CBsp::SearchNode` @ `0x140440230` (`.c:571618-571668`).
    pub fn GetLeafNum(&self, pos: [f32; 3]) -> i16 {
        if self.mNode.len() <= 1 {
            return -1;
        }
        let mut found: i16 = -1;
        self.search_node_rec(1, pos, &mut found, 0);
        found
    }

    fn search_node_rec(&self, node_idx: i16, pos: [f32; 3], found: &mut i16, depth: usize) {
        if node_idx <= 0 || depth > 256 {
            return;
        }
        let Some(node) = self.mNode.get(node_idx as usize) else {
            return;
        };
        let Some(&normal) = self.mCNNormal.get(node.f_normal_id as usize) else {
            return;
        };
        let dist = dot3(normal, pos) - node.d;
        let (primary, secondary) = if dist < 0.0 {
            (node.back, node.front)
        } else {
            (node.front, node.back)
        };

        if primary >= 0 {
            self.search_node_rec(primary, pos, found, depth + 1);
        } else {
            *found = -1 - primary;
        }

        // Exact native fallback when `mTempSearchOk <= 0` (leaf 0 = solid void! `.c:571638, 571653`)
        if *found <= 0 {
            if secondary >= 0 {
                self.search_node_rec(secondary, pos, found, depth + 1);
            } else {
                *found = -1 - secondary;
            }
        }
    }

    /// Native: `CBsp::GetLeafList` @ `0x140441170` + `WalkNodeForLeafList` @ `0x140440FB0` (`.c:572165-572260`).
    pub fn GetLeafList(&self, p1: [f32; 3], p2: [f32; 3], max_leaves: usize) -> Vec<i16> {
        let mut out = Vec::new();
        if self.mNode.len() > 1 && max_leaves > 0 {
            self.walk_node_leaf_list(1, p1, p2, max_leaves, &mut out, 0);
        }
        out
    }

    fn walk_node_leaf_list(
        &self,
        node_idx: i16,
        a: [f32; 3],
        b: [f32; 3],
        cap: usize,
        out: &mut Vec<i16>,
        depth: usize,
    ) {
        if node_idx <= 0 || out.len() >= cap || depth > 256 {
            return;
        }
        let Some(node) = self.mNode.get(node_idx as usize) else {
            return;
        };
        let Some(&normal) = self.mCNNormal.get(node.f_normal_id as usize) else {
            return;
        };
        let d1 = dot3(normal, a) - node.d;
        let d2 = dot3(normal, b) - node.d;

        if (d1 > 0.0 || d2 <= 0.0) && (d2 > 0.0 || d1 <= 0.0) {
            self.sub_leaf_list(d1, node, a, b, cap, out, depth + 1);
        } else {
            let denom = d1 - d2;
            let t = if denom.abs() > f32::EPSILON {
                d1 / denom
            } else {
                0.5
            };
            let mid = [
                a[0] + (b[0] - a[0]) * t,
                a[1] + (b[1] - a[1]) * t,
                a[2] + (b[2] - a[2]) * t,
            ];
            self.sub_leaf_list(d1, node, a, mid, cap, out, depth + 1);
            self.sub_leaf_list(d2, node, mid, b, cap, out, depth + 1);
        }
    }

    #[allow(clippy::too_many_arguments)]
    fn sub_leaf_list(
        &self,
        side: f32,
        node: &_BSP_NODE,
        a: [f32; 3],
        b: [f32; 3],
        cap: usize,
        out: &mut Vec<i16>,
        depth: usize,
    ) {
        if out.len() >= cap {
            return;
        }
        let child = if side >= 0.0 { node.front } else { node.back };
        if child < 0 {
            out.push(-1 - child);
        } else {
            self.walk_node_leaf_list(child, a, b, cap, out, depth);
        }
    }

    fn point_inside_face_cross(&self, face: &_BSP_C_FACE, cross: [f32; 3]) -> bool {
        let v_num = usize::from(face.VNum);
        if v_num < 3 {
            return false;
        }
        let v_start = face.VStartId as usize;
        if v_start + v_num > self.mCVertexId.len() {
            return false;
        }
        let face_n = [face.Normal[0], face.Normal[1], face.Normal[2]];
        for k in 0..v_num {
            let v_curr = self.mCVertex[self.mCVertexId[v_start + k] as usize];
            let v_next = self.mCVertex[self.mCVertexId[v_start + ((k + 1) % v_num)] as usize];
            if !CheckEdge(v_curr, v_next, cross, face_n) {
                return false;
            }
        }
        true
    }

    /// Native: `CBsp::GetYposInLeaf` @ `0x140429180` (RVA `0x429180`, `.c:557701-557843`).
    pub fn GetYposInLeaf(
        &self,
        ray_top: [f32; 3],
        ray_bot: [f32; 3],
        able: f32,
        cur_y: f32,
        leaf_num: i32,
    ) -> f32 {
        let mut best_y = -32_000.0f32;
        if leaf_num < 0 {
            return best_y;
        }
        let Some(leaf) = self.mLeaf.get(leaf_num as usize) else {
            return best_y;
        };
        let f_start = leaf.face_start_id as usize;
        let f_count = usize::from(leaf.face_num);

        for i in 0..f_count {
            let Some(&fid) = self.mCFaceId.get(f_start + i) else {
                break;
            };
            let Some(face) = self.mCFace.get(fid as usize) else {
                continue;
            };
            if (face.Attr & FACE_ATTR_NO_COLLISION) != 0 {
                continue;
            }
            let Some(cross) = GetPlaneCrossPoint_FrontDown(ray_top, ray_bot, face.Normal) else {
                continue;
            };
            if self.point_inside_face_cross(face, cross)
                && cross[1] > best_y
                && (cur_y + able) > cross[1]
                && cross[1] > (cur_y - able)
            {
                best_y = cross[1];
            }
        }
        best_y
    }

    /// Native: `CBsp::GetBestYposInLeaf` @ `0x140429540` (RVA `0x429540`, `.c:557856-558008`).
    pub fn GetBestYposInLeaf(
        &self,
        ray_top: [f32; 3],
        ray_bot: [f32; 3],
        band_size: f32,
        cur_y: f32,
        leaf_num: i32,
    ) -> f32 {
        let mut best_y = -32_000.0f32;
        let mut best_band = 10_000u32;
        if leaf_num < 0 {
            return best_y;
        }
        let Some(leaf) = self.mLeaf.get(leaf_num as usize) else {
            return best_y;
        };
        let f_start = leaf.face_start_id as usize;
        let f_count = usize::from(leaf.face_num);

        for i in 0..f_count {
            let Some(&fid) = self.mCFaceId.get(f_start + i) else {
                break;
            };
            let Some(face) = self.mCFace.get(fid as usize) else {
                continue;
            };
            if (face.Attr & FACE_ATTR_NO_COLLISION) != 0 {
                continue;
            }
            let Some(cross) = GetPlaneCrossPoint_FrontDown(ray_top, ray_bot, face.Normal) else {
                continue;
            };
            if self.point_inside_face_cross(face, cross) {
                let rank = CollisionLevel(cur_y, band_size, cross[1]);
                if rank < best_band || (rank == best_band && cross[1] > best_y) {
                    best_band = rank;
                    best_y = cross[1];
                }
            }
        }
        best_y
    }

    /// Native: `CBsp::GetYposInLeafUseEdgeNormal` @ `0x140429C90` (RVA `0x429C90`, `.c:558152-558232`).
    /// Uses precomputed `mCNEdgeNormal` with `+0.01` outward seam tolerance (`> -0.01`).
    pub fn GetYposInLeafUseEdgeNormal(
        &self,
        ray_top: [f32; 3],
        ray_bot: [f32; 3],
        able: f32,
        cur_y: f32,
        leaf_num: i32,
    ) -> f32 {
        if self.mCNEdgeNormal.is_empty() {
            return -32_000.0;
        }
        let mut best_y = -32_000.0f32;
        if leaf_num < 0 {
            return best_y;
        }
        let Some(leaf) = self.mLeaf.get(leaf_num as usize) else {
            return best_y;
        };
        let f_start = leaf.face_start_id as usize;
        let f_count = usize::from(leaf.face_num);

        for i in 0..f_count {
            let Some(&fid) = self.mCFaceId.get(f_start + i) else {
                break;
            };
            let Some(face) = self.mCFace.get(fid as usize) else {
                continue;
            };
            if (face.Attr & FACE_ATTR_NO_COLLISION) != 0 {
                continue;
            }
            let Some(cross) = GetPlaneCrossPoint_FrontDown(ray_top, ray_bot, face.Normal) else {
                continue;
            };

            let v_num = usize::from(face.VNum);
            let v_start = face.VStartId as usize;
            if v_num == 0 || v_start + v_num > self.mCNEdgeNormal.len() {
                continue;
            }

            let mut inside = true;
            for k in 0..v_num {
                let en = self.mCNEdgeNormal[v_start + k];
                let signed_dist =
                    cross[0] * en[0] + cross[1] * en[1] + cross[2] * en[2] - en[3];
                if signed_dist <= -SERVER_EDGE_NORMAL_TOLERANCE {
                    inside = false;
                    break;
                }
            }

            if inside
                && cross[1] > best_y
                && (cur_y + able) > cross[1]
                && cross[1] > (cur_y - able)
            {
                best_y = cross[1];
            }
        }
        best_y
    }

    /// Native: `CLevel::GetNextYposForServer` @ `0x140425D70` (RVA `0x425D70`, `.c:555837-555901`).
    /// Logged in `docs/SYMBOL_CONCORDANCE.md` (`CBsp::GetNextYposForServer`).
    /// Probes leaves at `(next_pos.x, cur_pos.y - 23.0, next_pos.z)` and `(next_pos.x, cur_pos.y + 23.0, next_pos.z)`
    /// with ray `cur_pos.y ± 9999.0` and strict `able = 23.0`.
    pub fn GetNextYposForServer(&self, cur_pos: [f32; 3], next_pos: [f32; 3]) -> Option<f32> {
        if !self.m_bLoaded || self.mNode.len() <= 1 {
            return if (next_pos[1] - cur_pos[1]).abs() <= SERVER_Y_SNAP_ABLE {
                Some(next_pos[1])
            } else {
                None
            };
        }

        let base_y = cur_pos[1];
        let leaf_low = self.GetLeafNum([next_pos[0], base_y - SERVER_Y_SNAP_ABLE, next_pos[2]]);
        let leaf_high = self.GetLeafNum([next_pos[0], base_y + SERVER_Y_SNAP_ABLE, next_pos[2]]);

        let ray_top = [next_pos[0], base_y + 9_999.0, next_pos[2]];
        let ray_bot = [next_pos[0], base_y - 9_999.0, next_pos[2]];

        let mut found = false;
        let mut best_y = -100_000.0f32;

        let leaves = if leaf_low == leaf_high {
            [Some(leaf_low), None]
        } else {
            [Some(leaf_low), Some(leaf_high)]
        };

        for leaf in leaves.into_iter().flatten() {
            let y = self.GetYposInLeafUseEdgeNormal(
                ray_top,
                ray_bot,
                SERVER_Y_SNAP_ABLE,
                base_y,
                i32::from(leaf),
            );
            if y != -32_000.0 && y > best_y {
                found = true;
                best_y = y;
            }
        }

        for patch in &self.extra_floors {
            if patch.contains_xz(next_pos[0], next_pos[2])
                && (base_y + SERVER_Y_SNAP_ABLE) > patch.y
                && patch.y > (base_y - SERVER_Y_SNAP_ABLE)
                && patch.y > best_y
            {
                found = true;
                best_y = patch.y;
            }
        }

        if found {
            Some(best_y)
        } else {
            None
        }
    }

    /// Native: `CBsp::GetFirstYpos` @ `0x14042A440` (RVA `0x42A440`, `.c:558443-558626`).
    pub fn GetFirstYpos(&self, pos: [f32; 3], range: i32) -> f32 {
        if !self.m_bLoaded || self.mNode.len() <= 1 {
            return pos[1];
        }
        let find_lowest = range == -1;
        let mut best_y = if find_lowest { 32_000.0f32 } else { -32_000.0f32 };
        let ray_top = [pos[0], 30_000.0, pos[2]];
        let ray_bot = [pos[0], -30_000.0, pos[2]];
        let leaves = self.GetLeafList(ray_top, ray_bot, 32_000);

        for leaf_idx in leaves {
            let Some(leaf) = self.mLeaf.get(leaf_idx as usize) else {
                continue;
            };
            let f_start = leaf.face_start_id as usize;
            for i in 0..usize::from(leaf.face_num) {
                let Some(&fid) = self.mCFaceId.get(f_start + i) else {
                    break;
                };
                let Some(face) = self.mCFace.get(fid as usize) else {
                    continue;
                };
                if (face.Attr & FACE_ATTR_NO_COLLISION) != 0 {
                    continue;
                }
                let Some(cross) = GetPlaneCrossPoint_FrontDown(ray_top, ray_bot, face.Normal)
                else {
                    continue;
                };
                if self.point_inside_face_cross(face, cross) {
                    if find_lowest {
                        if cross[1] < best_y {
                            best_y = cross[1];
                        }
                    } else if cross[1] > best_y {
                        best_y = cross[1];
                    }
                }
            }
        }

        for patch in &self.extra_floors {
            if patch.contains_xz(pos[0], pos[2]) {
                if find_lowest {
                    if patch.y < best_y {
                        best_y = patch.y;
                    }
                } else if patch.y > best_y {
                    best_y = patch.y;
                }
            }
        }

        if best_y.abs() == 32_000.0 {
            65_535.0
        } else {
            best_y
        }
    }

    /// Native: `CBsp::GetFirstYpos` (`int16` AABB overload) @ `0x14042A8C0` (`.c:558627-558798`)
    /// Logged in `docs/SYMBOL_CONCORDANCE.md` (`CBsp::GetFirstYpos_BoundsI16`).
    pub fn GetFirstYpos_BoundsI16(&self, pos: [f32; 3], min: [i16; 3], max: [i16; 3]) -> f32 {
        if !self.m_bLoaded || self.mNode.len() <= 1 {
            return pos[1].clamp(f32::from(min[1]), f32::from(max[1]));
        }
        let max_y = f32::from(max[1]);
        let min_y = f32::from(min[1]);
        let ray_top = [pos[0], max_y, pos[2]];
        let ray_bot = [pos[0], min_y, pos[2]];
        let leaves = self.GetLeafList(ray_top, ray_bot, 32_000);
        let mut best_y = -65_535.0f32;

        for leaf_idx in leaves {
            let Some(leaf) = self.mLeaf.get(leaf_idx as usize) else {
                continue;
            };
            let f_start = leaf.face_start_id as usize;
            for i in 0..usize::from(leaf.face_num) {
                let Some(&fid) = self.mCFaceId.get(f_start + i) else {
                    break;
                };
                let Some(face) = self.mCFace.get(fid as usize) else {
                    continue;
                };
                if (face.Attr & FACE_ATTR_NO_COLLISION) != 0 {
                    continue;
                }
                let Some(cross) = GetPlaneCrossPoint_FrontDown(ray_top, ray_bot, face.Normal)
                else {
                    continue;
                };
                if self.point_inside_face_cross(face, cross)
                    && max_y > cross[1]
                    && cross[1] > min_y
                    && cross[1] > best_y
                {
                    best_y = cross[1];
                }
            }
        }
        best_y
    }

    /// Native: `CBsp::GetFirstYpos` (`float` AABB overload) @ `0x14042C320` (`.c:559839-559853`)
    /// Logged in `docs/SYMBOL_CONCORDANCE.md` (`CBsp::GetFirstYpos_BoundsF32`).
    pub fn GetFirstYpos_BoundsF32(&self, pos: [f32; 3], min: [f32; 3], max: [f32; 3]) -> f32 {
        if !self.m_bLoaded || self.mNode.len() <= 1 {
            return pos[1].clamp(min[1], max[1]);
        }
        let min_i16 = [min[0] as i16, min[1] as i16, min[2] as i16];
        let max_i16 = [max[0] as i16, max[1] as i16, max[2] as i16];
        self.GetFirstYpos_BoundsI16(pos, min_i16, max_i16)
    }

    /// The floor of the storey that `pos` is in: the highest one from 150 units below to 60 above.
    /// [`Self::GetFirstYpos`] gives the roof or the mountain when something is above.
    pub fn floor_near(&self, pos: [f32; 3]) -> Option<f32> {
        let y = self.GetFirstYpos_BoundsF32(
            pos,
            [pos[0], pos[1] - 150.0, pos[2]],
            [pos[0], pos[1] + 60.0, pos[2]],
        );
        (y > -60_000.0).then_some(y)
    }

    /// Native: `CBsp::EdgeTest` @ `0x140451730` (RVA `0x451730`, `.c:582527-582588`).
    /// Clips `cross` against all 4 3D edges of the vertical EBP wall quad `[start_bot, start_top, end_top, end_bot]`.
    pub fn EdgeTest(&self, cross: [f32; 3], line_idx: usize) -> bool {
        let Some(line) = self.mCFLine.get(line_idx) else {
            return false;
        };
        let Some(&n4) = self.mCFNormal.get(line_idx) else {
            return false;
        };
        let Some(&p_start) = self.mCFVertex.get(usize::from(line.start_v)) else {
            return false;
        };
        let Some(&p_end) = self.mCFVertex.get(usize::from(line.end_v)) else {
            return false;
        };

        let n = [n4[0], n4[1], n4[2]];
        let start_top = [p_start[0], p_start[1] + line.height, p_start[2]];
        let end_top = [p_end[0], p_end[1] + line.height, p_end[2]];

        CheckEdgeEpsilon(p_start, start_top, cross, n)
            && CheckEdgeEpsilon(start_top, end_top, cross, n)
            && CheckEdgeEpsilon(end_top, p_end, cross, n)
            && CheckEdgeEpsilon(p_end, p_start, cross, n)
    }

    /// Native: `CBsp::GetPathCrossPoint` @ `0x1404519D0` (RVA `0x4519D0`, `.c:582596-582903`).
    /// Shifts `from.y` and `to.y` by `+16.0` (`EBP_EYE_HEIGHT_OFFSET`) and tests 3D vertical EBP quads
    /// in traversed BSP leaves, returning `Some((hit_world_pos, hit_line_index))` on obstruction.
    pub fn GetPathCrossPoint(
        &self,
        from: [f32; 3],
        to: [f32; 3],
        skip_line_a: usize,
        skip_line_b: usize,
    ) -> Option<([f32; 3], usize)> {
        let scan = self.cross_walls(from, to, skip_line_a, skip_line_b);
        let (cross, line) = scan.nearest_front?;
        Some(([cross[0], cross[1] - EBP_EYE_HEIGHT_OFFSET, cross[2]], line))
    }

    /// The same with the whole native result, for the search of a way around.
    pub fn path_cross(&self, from: [f32; 3], to: [f32; 3], skip_a: usize, skip_b: usize) -> PathCross {
        let scan = self.cross_walls(from, to, skip_a, skip_b);
        let (front, back) = (scan.front, scan.back);
        let Some((cross, _)) = scan.nearest_front else {
            let code = if (skip_a != 0 || skip_b != 0) && back > 0 { 2 } else { 0 };
            return PathCross { code, pos: to, line: scan.last_line };
        };
        // `sub_140451470`: two units back.
        let d: [f32; 3] = std::array::from_fn(|i| from[i] - to[i]);
        let len = (d[0] * d[0] + d[1] * d[1] + d[2] * d[2]).sqrt().max(f32::EPSILON);
        let pos: [f32; 3] = std::array::from_fn(|i| cross[i] + d[i] / len * 2.0);
        let before = |line: usize| {
            self.mCFNormal.get(line).is_some_and(|n| dot3(pos, [n[0], n[1], n[2]]) - n[3] >= 0.0)
        };
        let code = if front > back {
            3
        } else if (skip_a == 0 && skip_b == 0) || before(skip_a) || before(skip_b) {
            1
        } else {
            2
        };
        PathCross { code, pos, line: scan.last_line }
    }

    fn cross_walls(&self, from: [f32; 3], to: [f32; 3], skip_line_a: usize, skip_line_b: usize) -> WallScan {
        let mut scan = WallScan::default();
        if self.mCFLine.len() < 2 || self.mCFLeaf.is_empty() {
            return scan;
        }
        let a = [from[0], from[1] + EBP_EYE_HEIGHT_OFFSET, from[2]];
        let b = [to[0], to[1] + EBP_EYE_HEIGHT_OFFSET, to[2]];
        let mut nearest_dist = 100_000.0f32;
        // A wall may be in several leaves but counts once.
        let mut seen: Vec<usize> = Vec::new();

        for leaf_idx in self.GetLeafList(a, b, 32_000) {
            let Some(cf_leaf) = self.mCFLeaf.get(leaf_idx as usize) else {
                continue;
            };
            if cf_leaf.line_num == 0 {
                continue;
            }
            let l_start = cf_leaf.start_id as usize;
            for k in 0..usize::from(cf_leaf.line_num) {
                let Some(&lid_u16) = self.mCFLineId.get(l_start + k) else {
                    break;
                };
                let lid = usize::from(lid_u16);
                if (skip_line_a != 0 && lid == skip_line_a)
                    || (skip_line_b != 0 && lid == skip_line_b)
                {
                    continue;
                }
                let Some(&n4) = self.mCFNormal.get(lid) else {
                    continue;
                };

                let d_from = a[0] * n4[0] + a[1] * n4[1] + a[2] * n4[2] - n4[3];
                let d_to = b[0] * n4[0] + b[1] * n4[1] + b[2] * n4[2] - n4[3];

                if (d_from > 0.0 && d_to > 0.0) || (d_from < -0.01 && d_to < -0.01) {
                    continue;
                }

                let back_to_front = if d_from <= -0.01 || d_to > 0.0 {
                    if d_from >= 0.0 || d_to <= 0.0 {
                        if d_from > -0.01 && d_to > -0.01 {
                            continue;
                        }
                        d_from < -0.01 && d_to > -0.01
                    } else {
                        true
                    }
                } else {
                    false
                };

                let denom = d_from - d_to;
                if denom.abs() <= f32::EPSILON {
                    continue;
                }
                let t = d_from / denom;
                let cross = [
                    a[0] + (b[0] - a[0]) * t,
                    a[1] + (b[1] - a[1]) * t,
                    a[2] + (b[2] - a[2]) * t,
                ];

                if seen.contains(&lid) || !self.EdgeTest(cross, lid) {
                    continue;
                }
                seen.push(lid);
                if back_to_front {
                    scan.back += 1;
                } else {
                    scan.front += 1;
                }
                let d: [f32; 3] = std::array::from_fn(|i| cross[i] - a[i]);
                let dist = (d[0] * d[0] + d[1] * d[1] + d[2] * d[2]).sqrt();
                if dist < nearest_dist {
                    nearest_dist = dist;
                    if back_to_front {
                        scan.nearest_front = None;
                    } else {
                        scan.nearest_front = Some((cross, lid));
                        scan.last_line = Some(lid);
                    }
                }
            }
        }
        scan
    }

    /// Native: `CBsp::CanYouGoThere` @ `0x14042C3A0` (RVA `0x42C3A0`, `.c:559854-559859`).
    pub fn CanYouGoThere(&self, from: [f32; 3], to: [f32; 3]) -> bool {
        let [x, y, z] = to;
        let in_bounds = x >= f32::from(self.bb_min[0])
            && x <= f32::from(self.bb_max[0])
            && y >= f32::from(self.bb_min[1])
            && y <= f32::from(self.bb_max[1])
            && z >= f32::from(self.bb_min[2])
            && z <= f32::from(self.bb_max[2]);
        if !in_bounds {
            return false;
        }
        if !self.m_bLoaded || !self.m_bLoadedEbp {
            return true;
        }
        self.GetPathCrossPoint(from, to, 0, 0).is_none()
    }
}

#[inline]
fn dot3(a: [f32; 3], b: [f32; 3]) -> f32 {
    a[0] * b[0] + a[1] * b[1] + a[2] * b[2]
}

/// Native: `sub_140427DD0` @ `0x140427DD0` (`.c:556999-557004`): `a2 x a1`.
#[inline]
fn r3_cross_rev(a1: [f32; 3], a2: [f32; 3]) -> [f32; 3] {
    [
        a2[2] * a1[1] - a2[1] * a1[2],
        a2[0] * a1[2] - a1[0] * a2[2],
        a1[0] * a2[1] - a2[0] * a1[1],
    ]
}

/// Native: `CheckEdge` @ `0x140427E30` (`.c:557007-557028`)
#[inline]
pub fn CheckEdge(v_curr: [f32; 3], v_next: [f32; 3], pt: [f32; 3], normal: [f32; 3]) -> bool {
    let edge_rev = [
        v_curr[0] - v_next[0],
        v_curr[1] - v_next[1],
        v_curr[2] - v_next[2],
    ];
    let outward = r3_cross_rev(normal, edge_rev);
    let rel = [pt[0] - v_next[0], pt[1] - v_next[1], pt[2] - v_next[2]];
    dot3(rel, outward) <= 0.0
}

/// Native: `CheckEdgeEpsilon` @ `0x140427EE0` (`.c:557033-557054`)
#[inline]
pub fn CheckEdgeEpsilon(
    v_curr: [f32; 3],
    v_next: [f32; 3],
    pt: [f32; 3],
    normal: [f32; 3],
) -> bool {
    let edge_rev = [
        v_curr[0] - v_next[0],
        v_curr[1] - v_next[1],
        v_curr[2] - v_next[2],
    ];
    let outward = r3_cross_rev(normal, edge_rev);
    let rel = [pt[0] - v_next[0], pt[1] - v_next[1], pt[2] - v_next[2]];
    dot3(rel, outward) <= 0.01
}

/// Native: `GetPlaneCrossPoint` (front-to-back downward overload) @ `0x1404280A0` (`.c:557082-557101`).
#[inline]
pub fn GetPlaneCrossPoint_FrontDown(
    a1: [f32; 3],
    a2: [f32; 3],
    plane: [f32; 4],
) -> Option<[f32; 3]> {
    let d1 = plane[0] * a1[0] + plane[1] * a1[1] + plane[2] * a1[2] - plane[3];
    let d2 = plane[0] * a2[0] + plane[1] * a2[1] + plane[2] * a2[2] - plane[3];
    if (d1 < 0.0 && d2 > 0.0) || (d1 >= 0.0 && d2 >= 0.0) || (d1 < 0.0 && d2 < 0.0) {
        return None;
    }
    let denom = d1 - d2;
    if denom.abs() <= f32::EPSILON {
        return None;
    }
    let t = d1 / denom;
    Some([
        a1[0] + (a2[0] - a1[0]) * t,
        a1[1] + (a2[1] - a1[1]) * t,
        a1[2] + (a2[2] - a1[2]) * t,
    ])
}

/// Native: `GetNormal` @ `0x14042FFF0` (`.c:562485-562521`), returning `None` for degenerate triangles.
pub fn GetNormal_Checked(p0: [f32; 3], p1: [f32; 3], p2: [f32; 3]) -> Option<[f32; 4]> {
    let ax = p1[0] - p0[0];
    let ay = p1[1] - p0[1];
    let az = p1[2] - p0[2];
    let bx = p2[0] - p0[0];
    let by = p2[1] - p0[1];
    let bz = p2[2] - p0[2];

    let nx = bz * ay - az * by;
    let ny = bx * az - ax * bz;
    let nz = by * ax - ay * bx;
    let len = (nx * nx + ny * ny + nz * nz).sqrt();
    if len <= f32::EPSILON || !len.is_finite() {
        return None;
    }
    let ux = nx / len;
    let uy = ny / len;
    let uz = nz / len;
    let d = ux * p0[0] + uy * p0[1] + uz * p0[2];
    if !ux.is_finite() || !uy.is_finite() || !uz.is_finite() || !d.is_finite() {
        return None;
    }
    Some([ux, uy, uz, d])
}

#[inline]
fn transform_point_mat4(pt: [f32; 3], m: &[[f32; 4]; 4]) -> [f32; 3] {
    [
        pt[0] * m[0][0] + pt[1] * m[1][0] + pt[2] * m[2][0] + m[3][0],
        pt[0] * m[0][1] + pt[1] * m[1][1] + pt[2] * m[2][1] + m[3][1],
        pt[0] * m[0][2] + pt[1] * m[1][2] + pt[2] * m[2][2] + m[3][2],
    ]
}

/// Native: `MatrixMultiply` @ `0x14042FA00` (`.c:562213-562253`)
pub fn MatrixMultiply(a: &[[f32; 4]; 4], b: &[[f32; 4]; 4]) -> [[f32; 4]; 4] {
    let mut out = [[0.0f32; 4]; 4];
    for (r, out_row) in out.iter_mut().enumerate() {
        for (c, cell) in out_row.iter_mut().enumerate() {
            *cell = a[r][0] * b[0][c]
                + a[r][1] * b[1][c]
                + a[r][2] * b[2][c]
                + a[r][3] * b[3][c];
        }
    }
    out
}

/// Native: `MatrixFromQuaternion` @ `0x14042F240` (`.c:562007-562027`)
pub fn MatrixFromQuaternion(x: f32, y: f32, z: f32, w: f32) -> [[f32; 4]; 4] {
    [
        [
            1.0 - (z * z + y * y) * 2.0,
            (x * y - z * w) * 2.0,
            (y * w + x * z) * 2.0,
            0.0,
        ],
        [
            (z * w + x * y) * 2.0,
            1.0 - (z * z + x * x) * 2.0,
            (y * z - x * w) * 2.0,
            0.0,
        ],
        [
            (x * z - y * w) * 2.0,
            (x * w + y * z) * 2.0,
            1.0 - (y * y + x * x) * 2.0,
            0.0,
        ],
        [0.0, 0.0, 0.0, 1.0],
    ]
}

fn build_scale_axis_matrix(scale: [f32; 3], q: [f32; 4]) -> [[f32; 4]; 4] {
    let mut s = IDENTITY_MAT4;
    s[0][0] = scale[0];
    s[1][1] = scale[1];
    s[2][2] = scale[2];
    let rot = MatrixFromQuaternion(q[0], q[1], q[2], q[3]);
    let inv = MatrixInvert(&rot).unwrap_or(IDENTITY_MAT4);
    let tmp = MatrixMultiply(&s, &inv);
    MatrixMultiply(&rot, &tmp)
}

fn eval_ani_matrix_t0(obj: &ParsedAniObject) -> [[f32; 4]; 4] {
    let q = obj.rot_track0.unwrap_or(obj.quat);
    let mut m = MatrixFromQuaternion(q[0], q[1], q[2], q[3]);
    let sm = match obj.scale_track0 {
        Some((sc, sq)) => build_scale_axis_matrix(sc, sq),
        None => obj.s_matrix,
    };
    m = MatrixMultiply(&m, &sm);
    let p = obj.pos_track0.unwrap_or(obj.pos);
    m[3][0] = p[0];
    m[3][1] = p[1];
    m[3][2] = p[2];
    m
}

/// Native: `GetMatrixFrom3DSMAXMatrix` @ `0x14042F9B0` (`.c:562187-562212`).
/// Converts 3ds Max Z-up affine matrix into R3Engine / RF Online Y-up coordinate space.
pub fn GetMatrixFrom3DSMAXMatrix(m: &mut [[f32; 4]; 4]) {
    m[0].swap(1, 2);
    let m11 = m[1][1];
    let m12 = m[1][2];
    let m21 = m[2][1];
    let m22 = m[2][2];
    m[1][1] = m22;
    m[1][2] = m21;
    m[2][1] = m12;
    m[2][2] = m11;
    m[3].swap(1, 2);
}
