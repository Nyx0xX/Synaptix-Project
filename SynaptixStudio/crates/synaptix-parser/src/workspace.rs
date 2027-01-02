//! Pure-Rust workspace, role detection, subject catalog, cross-file
//! transactions, row families, and relation-driven linked editing.

use std::collections::{HashMap, HashSet, VecDeque};
use std::path::{Path, PathBuf};

use crate::doc::{Document, Focus, Table};
use crate::layout::Layout;
use crate::links::{self, CellLinks, Docs, LinkSet};
use crate::schema::Registry;

const DATA_EXTENSIONS: &[&str] = &["edf", "dat"];
const DEFAULT_LOCALE: &str = "en-ph";

type DocTableRef = (PathBuf, usize);
type FamilyDocs = (
    Option<DocTableRef>,
    Option<DocTableRef>,
    Vec<DocTableRef>,
    Vec<DocTableRef>,
);

pub const SUBJECTS: &[(&str, &str)] = &[
    ("item", "Items"),
    ("character", "Characters & monsters"),
    ("playercharacter", "Player classes"),
    ("skillforce", "Skills & force"),
    ("quest", "Quests"),
    ("store", "Stores"),
    ("itemcombine", "Crafting & combine"),
    ("itempremium", "Premium items"),
    ("itemseteffect", "Set effects"),
    ("itemtimer", "Timed items"),
    ("map", "Maps & portals"),
    ("itemcash", "Cash shop items"),
    ("eventship", "Event ship"),
    ("msgevent", "Event messages"),
    ("resource", "Models & animations"),
    ("hint", "Hints"),
    ("uihelp", "UI help"),
    ("gamedata", "Transport ship"),
];

#[derive(Debug, Clone, Default)]
pub struct Roles {
    pub client: Option<PathBuf>,
    pub server: Option<PathBuf>,
    pub map: Option<PathBuf>,
}

#[derive(Debug, Clone)]
pub struct WsFile {
    pub path: PathBuf,
    pub label: String,
    pub size: u64,
    pub linked: bool,
    pub error: Option<String>,
}

#[derive(Debug, Clone)]
pub struct PairChip {
    pub tag: String,
    pub text: String,
    pub key: String,
    pub path: Option<PathBuf>,
    pub missing: bool,
}

#[derive(Debug, Clone)]
pub struct CatalogTable {
    pub doc_path: PathBuf,
    pub table_idx: usize,
    pub name: String,
    pub row_count: usize,
    pub note: String,
    pub is_raw: bool,
    pub pairs: Vec<PairChip>,
    pub missing_server_count: usize,
}

#[derive(Debug, Clone)]
pub struct SubjectGroup {
    pub title: String,
    pub tables: Vec<CatalogTable>,
    pub server_only_files: Vec<WsFile>,
}

#[derive(Debug, Clone)]
pub struct WriteRuleInfo {
    pub rule: usize,
    pub formula: String,
    pub kind: String,
    pub sources: Vec<(String, String, String)>,
    pub verified: bool,
    pub agree: u32,
    pub rows: u32,
    pub expected: Option<String>,
    pub holds: Option<bool>,
    pub error: Option<String>,
}

#[derive(Debug, Clone, Default)]
pub struct CellRelations {
    pub writes: Vec<WriteRuleInfo>,
    pub feeds: Vec<CellLinks>,
}

#[derive(Debug, Clone, Default)]
pub struct SyncTablePlan {
    pub table_idx: usize,
    pub table_name: String,
    pub changed_cells: usize,
}

#[derive(Debug, Clone, Default)]
pub struct SyncPlan {
    pub doc_path: PathBuf,
    pub tables: Vec<SyncTablePlan>,
    pub total_cells: usize,
}

#[derive(Debug, Clone)]
pub struct AppliedEdit {
    pub key: String,
    pub doc_path: PathBuf,
    pub table_name: String,
    pub file_row: usize,
    pub col: usize,
    pub value: String,
}

#[derive(Debug, Clone, Default)]
pub struct PropagateReport {
    pub applied: Vec<AppliedEdit>,
    pub closed_keys: Vec<String>,
    pub touched_paths: Vec<PathBuf>,
}

#[derive(Debug, Clone, Default)]
pub struct EditResult {
    pub changed: bool,
    pub propagated: PropagateReport,
}

#[derive(Debug, Clone)]
struct CrossTx {
    docs: Vec<PathBuf>,
}

pub fn norm_path(p: &Path) -> PathBuf {
    std::fs::canonicalize(p).unwrap_or_else(|_| p.to_path_buf())
}

pub fn same_path(a: &Path, b: &Path) -> bool {
    let na = norm_path(a).to_string_lossy().to_ascii_lowercase();
    let nb = norm_path(b).to_string_lossy().to_ascii_lowercase();
    na.trim_end_matches(['\\', '/']) == nb.trim_end_matches(['\\', '/'])
}

fn is_client_dir(d: &Path) -> bool {
    if d.join("Item.edf").is_file() {
        return true;
    }
    std::fs::read_dir(d)
        .map(|rd| {
            rd.flatten()
                .filter(|e| e.path().extension().is_some_and(|x| x.eq_ignore_ascii_case("edf")))
                .take(3)
                .count()
                >= 3
        })
        .unwrap_or(false)
}

fn is_server_dir(d: &Path) -> bool {
    let Ok(rd) = std::fs::read_dir(d) else {
        return false;
    };
    let dats: Vec<PathBuf> = rd
        .flatten()
        .map(|e| e.path())
        .filter(|p| p.extension().is_some_and(|x| x.eq_ignore_ascii_case("dat")))
        .take(40)
        .collect();
    dats.len() >= 10
        && dats.iter().any(|p| {
            let name = p.file_name().and_then(|n| n.to_str()).unwrap_or("");
            let lower = name.to_ascii_lowercase();
            lower.ends_with("_str.dat") || lower == "weaponitem.dat"
        })
}

fn is_map_dir(d: &Path) -> bool {
    let Ok(rd) = std::fs::read_dir(d) else {
        return false;
    };
    rd.flatten()
        .map(|e| e.path())
        .filter(|p| p.is_dir())
        .take(12)
        .filter(|sub| {
            std::fs::read_dir(sub)
                .map(|srd| {
                    srd.flatten().any(|f| {
                        f.path().extension().is_some_and(|x| {
                            x.eq_ignore_ascii_case("spt") || x.eq_ignore_ascii_case("bsp")
                        })
                    })
                })
                .unwrap_or(false)
        })
        .count()
        >= 3
}

fn scan_roles(root: &Path, depth: usize, roles: &mut Roles, seen: &mut HashSet<String>) {
    let mut queue = VecDeque::new();
    queue.push_back((root.to_path_buf(), 0usize));
    let mut visited = 0usize;
    while let Some((d, level)) = queue.pop_front() {
        let key = d.to_string_lossy().to_ascii_lowercase();
        if !seen.insert(key) {
            continue;
        }
        visited += 1;
        if visited >= 4000 {
            break;
        }
        if roles.client.is_none() && is_client_dir(&d) {
            roles.client = Some(d);
            continue;
        }
        if roles.server.is_none() && is_server_dir(&d) {
            roles.server = Some(d);
            continue;
        }
        if roles.map.is_none() && is_map_dir(&d) {
            roles.map = Some(d);
            continue;
        }
        if level >= depth {
            continue;
        }
        let name = d.file_name().and_then(|n| n.to_str()).unwrap_or("");
        if name.starts_with('.') || name.eq_ignore_ascii_case("backup") {
            continue;
        }
        if let Ok(rd) = std::fs::read_dir(&d) {
            for e in rd.flatten() {
                let p = e.path();
                if p.is_dir() {
                    queue.push_back((p, level + 1));
                }
            }
        }
    }
}

/// Looks in `folder`, 4 levels below it, then around it (up to 3 levels up).
pub fn detect_roles(folder: &Path) -> Roles {
    let mut roles = Roles::default();
    let mut seen: HashSet<String> = HashSet::new();

    let full = norm_path(folder);
    scan_roles(&full, 4, &mut roles, &mut seen);
    let mut up = full.parent().map(Path::to_path_buf);
    for _ in 0..3 {
        let Some(u) = up else { break };
        if roles.client.is_some() && roles.server.is_some() {
            break;
        }
        scan_roles(&u, 5, &mut roles, &mut seen);
        up = u.parent().map(Path::to_path_buf);
    }
    roles
}

/// Finds the counterpart folder for `side` ("client" or "server") up to 4 parent levels.
pub fn find_counterpart(folder: &Path, side: &str) -> Option<PathBuf> {
    let rels: &[&str] = if side == "client" {
        &[
            "Server/Zoneserver/RF_Bin/script",
            "Server/ZoneServer/script",
            "Zoneserver/RF_Bin/script",
            "ZoneServer/script",
            "RF_Bin/script",
            "Server/script",
            "script",
        ]
    } else {
        &["Client/DataTable", "DataTable"]
    };
    let want_ext = if side == "client" { "dat" } else { "edf" };
    let full = norm_path(folder);
    let full_lower = full.to_string_lossy().to_ascii_lowercase();
    let mut dir = full.parent().map(Path::to_path_buf);
    for _ in 0..4 {
        let Some(d) = dir else { break };
        for rel in rels {
            let c = d.join(rel);
            if !c.is_dir() {
                continue;
            }
            let nc = norm_path(&c);
            let nc_lower = nc.to_string_lossy().to_ascii_lowercase();
            if nc_lower.starts_with(&full_lower) || full_lower.starts_with(&nc_lower) {
                continue;
            }
            let has_want = std::fs::read_dir(&nc)
                .map(|rd| {
                    rd.flatten().any(|e| {
                        e.path()
                            .extension()
                            .is_some_and(|x| x.eq_ignore_ascii_case(want_ext))
                    })
                })
                .unwrap_or(false);
            if has_want {
                return Some(nc);
            }
        }
        dir = d.parent().map(Path::to_path_buf);
    }
    None
}

/// Auto-discovers a default workspace directory for the active version.
pub fn discover_default_workspace_for(
    last_parser_dir: Option<&str>,
    fallback: &Path,
) -> Option<PathBuf> {
    if let Some(last) = last_parser_dir {
        let p = Path::new(last);
        if p.is_dir() {
            return Some(p.to_path_buf());
        }
    }
    if fallback.is_dir() {
        return Some(fallback.to_path_buf());
    }
    None
}

/// Auto-discovers a default workspace directory.
pub fn discover_default_workspace(last_parser_dir: Option<&str>) -> Option<PathBuf> {
    if let Some(last) = last_parser_dir {
        let p = Path::new(last);
        if p.is_dir() {
            return Some(p.to_path_buf());
        }
    }
    if let Ok(exe) = std::env::current_exe() {
        if let Some(exe_dir) = exe.parent() {
            let gd = exe_dir.join("GameData");
            if gd.is_dir() {
                return Some(gd);
            }
            let cand = exe_dir.join("Synaptix Studio").join("4.15").join("Parser").join("output");
            if cand.is_dir() {
                return Some(cand);
            }
        }
    }
    None
}

fn scan_folder(folder: &Path, linked: bool) -> Result<Vec<WsFile>, String> {
    let mut found = Vec::new();
    let mut stack = vec![(folder.to_path_buf(), 0usize)];
    while let Some((dir, depth)) = stack.pop() {
        let rd = std::fs::read_dir(&dir).map_err(|e| format!("can't read {}: {e}", dir.display()))?;
        for e in rd.flatten() {
            let p = e.path();
            if p.is_dir() {
                if depth < 4 {
                    let name = p.file_name().and_then(|n| n.to_str()).unwrap_or("");
                    if !name.eq_ignore_ascii_case(".synaptix-backup") {
                        stack.push((p, depth + 1));
                    }
                }
                continue;
            }
            let ext_ok = p
                .extension()
                .and_then(|x| x.to_str())
                .is_some_and(|x| DATA_EXTENSIONS.iter().any(|d| d.eq_ignore_ascii_case(x)));
            if !ext_ok {
                continue;
            }
            let rel = p
                .strip_prefix(folder)
                .unwrap_or(&p)
                .to_string_lossy()
                .replace('\\', "/");
            let size = e.metadata().map(|m| m.len()).unwrap_or(0);
            found.push(WsFile {
                path: norm_path(&p),
                label: rel,
                size,
                linked,
                error: None,
            });
            if found.len() >= 600 {
                break;
            }
        }
        if found.len() >= 600 {
            break;
        }
    }
    found.sort_by(|a, b| {
        let da = a.label.matches('/').count();
        let db = b.label.matches('/').count();
        da.cmp(&db)
            .then_with(|| a.label.to_ascii_lowercase().cmp(&b.label.to_ascii_lowercase()))
    });
    Ok(found)
}

pub fn is_nd_stem(path: &Path) -> bool {
    path.file_name()
        .and_then(|n| n.to_str())
        .is_some_and(|n| n.to_ascii_lowercase().starts_with("nd"))
}

fn is_utf8_nd_target(path: &Path) -> bool {
    path.file_name()
        .and_then(|n| n.to_str())
        .is_some_and(|name| {
            let lower = name.to_ascii_lowercase();
            lower.ends_with(".edf")
                && (lower.starts_with("nd") || lower == "hint.edf" || lower == "uihelp.edf")
        })
}

pub fn is_client_item_doc(doc: &Document) -> bool {
    doc.path
        .file_stem()
        .and_then(|n| n.to_str())
        .is_some_and(|s| s.eq_ignore_ascii_case("item"))
        && doc.layout() == Layout::F1
}

pub fn is_nd_item_doc(doc: &Document) -> bool {
    doc.path
        .file_stem()
        .and_then(|n| n.to_str())
        .is_some_and(|s| s.eq_ignore_ascii_case("nditem"))
        && doc.layout() == Layout::Stream
}

pub fn is_client_map_doc(doc: &Document) -> bool {
    doc.path
        .file_stem()
        .and_then(|n| n.to_str())
        .is_some_and(|s| s.eq_ignore_ascii_case("map"))
        && doc.layout() == Layout::MapFile
}

pub fn is_nd_map_doc(doc: &Document) -> bool {
    doc.path
        .file_stem()
        .and_then(|n| n.to_str())
        .is_some_and(|s| s.eq_ignore_ascii_case("ndmap"))
        && doc.layout() == Layout::NdMap
}

pub fn doc_key(doc: &Document) -> String {
    let side = if doc.layout() == Layout::Server {
        "server"
    } else {
        "client"
    };
    let stem = doc
        .path
        .file_stem()
        .and_then(|s| s.to_str())
        .unwrap_or("")
        .to_ascii_lowercase();
    links::doc_key(side, &stem)
}

pub fn name_column(t: &Table) -> Option<usize> {
    for n in ["Name", "NPCName", "Description", "Text", "Mesh", "Animation", "Bone"] {
        if let Some(c) = t.cols.iter().position(|col| col.name.eq_ignore_ascii_case(n)) {
            return Some(c);
        }
    }
    t.cols.iter().position(|col| {
        matches!(col.ty.kind, crate::codec::Kind::Str | crate::codec::Kind::Text)
            && col.name.to_ascii_lowercase().contains("name")
    })
}

pub fn code_column(t: &Table) -> Option<usize> {
    t.cols.iter().position(|col| {
        col.ty.kind == crate::codec::Kind::Code || col.name.eq_ignore_ascii_case("Code")
    })
}

pub fn subject_of(path: &Path) -> String {
    let stem = path
        .file_stem()
        .and_then(|s| s.to_str())
        .unwrap_or("")
        .to_ascii_lowercase();
    for &(s, title) in SUBJECTS {
        if s == stem {
            return title.to_string();
        }
    }
    path.file_name()
        .and_then(|s| s.to_str())
        .unwrap_or("")
        .to_string()
}

pub fn subject_order(path: &Path) -> usize {
    let stem = path
        .file_stem()
        .and_then(|s| s.to_str())
        .unwrap_or("")
        .to_ascii_lowercase();
    SUBJECTS
        .iter()
        .position(|&(s, _)| s == stem)
        .unwrap_or(100)
}

pub struct ParserWorkspace {
    pub reg: Registry,
    pub schema_errors: Vec<String>,
    pub links: Option<LinkSet>,
    pub links_error: Option<String>,
    pub docs: HashMap<PathBuf, Document>,
    pub bg_docs: HashMap<String, Document>,
    pub files: Vec<WsFile>,
    pub root: Option<PathBuf>,
    pub primary_dir: Option<PathBuf>,
    pub linked_dir: Option<PathBuf>,
    pub map_dir: Option<PathBuf>,
    pub map_count: usize,
    pub folder_side: String,
    pub locale: String,
    pub linked_editing: bool,
    pub force_utf8_nd: bool,
    tx_undo: Vec<CrossTx>,
    tx_redo: Vec<CrossTx>,
}

impl Default for ParserWorkspace {
    fn default() -> Self {
        Self::new()
    }
}

impl ParserWorkspace {
    pub fn new() -> Self {
        let (reg, schema_errors) = Registry::load_default();
        let (links, links_error) = match LinkSet::load_default() {
            Ok(l) => (Some(l), None),
            Err(e) => (None, Some(e)),
        };
        Self {
            reg,
            schema_errors,
            links,
            links_error,
            docs: HashMap::new(),
            bg_docs: HashMap::new(),
            files: Vec::new(),
            root: None,
            primary_dir: None,
            linked_dir: None,
            map_dir: None,
            map_count: 0,
            folder_side: "client".to_string(),
            locale: DEFAULT_LOCALE.to_string(),
            linked_editing: true,
            force_utf8_nd: false,
            tx_undo: Vec::new(),
            tx_redo: Vec::new(),
        }
    }

    pub fn open_folder(&mut self, folder: &Path) -> Result<(), String> {
        self.docs.clear();
        self.bg_docs.clear();
        self.files.clear();
        self.tx_undo.clear();
        self.tx_redo.clear();

        let roles = detect_roles(folder);
        let primary = roles
            .client
            .clone()
            .or_else(|| roles.server.clone())
            .unwrap_or_else(|| norm_path(folder));
        let mut found = scan_folder(&primary, false)?;

        let folder_side = if roles.client.as_ref().is_some_and(|c| same_path(&primary, c)) {
            "client"
        } else if roles.server.as_ref().is_some_and(|s| same_path(&primary, s)) {
            "server"
        } else if found
            .iter()
            .any(|f| f.path.extension().is_some_and(|x| x.eq_ignore_ascii_case("edf")))
        {
            "client"
        } else {
            "server"
        };

        let other = if folder_side == "client" {
            roles.server.clone()
        } else {
            roles.client.clone()
        }
        .or_else(|| find_counterpart(&primary, folder_side));

        let mut linked_dir = None;
        if let Some(ref other_dir) = other {
            if let Ok(extra) = scan_folder(other_dir, true) {
                found.extend(extra);
                linked_dir = Some(other_dir.clone());
            }
        }

        let map_count = roles
            .map
            .as_ref()
            .and_then(|m| std::fs::read_dir(m).ok())
            .map(|rd| rd.flatten().filter(|e| e.path().is_dir()).count())
            .unwrap_or(0);

        self.files = found;
        self.root = Some(norm_path(folder));
        self.primary_dir = Some(primary);
        self.linked_dir = linked_dir;
        self.map_dir = roles.map;
        self.map_count = map_count;
        self.folder_side = folder_side.to_string();

        self.attach_links();
        Ok(())
    }

    pub fn open_file(&mut self, path: &Path) -> Result<PathBuf, String> {
        let np = norm_path(path);
        if self.docs.contains_key(&np) {
            return Ok(np);
        }
        let mut doc = Document::open(&np, &self.reg)?;
        if self.force_utf8_nd && is_utf8_nd_target(&np) {
            doc.set_encoding(crate::encoding::TextEncoding::Utf8);
        }
        self.docs.insert(np.clone(), doc);
        Ok(np)
    }

    pub fn set_force_utf8_nd(&mut self, enabled: bool) {
        self.force_utf8_nd = enabled;
        for (path, doc) in &mut self.docs {
            if is_utf8_nd_target(path) {
                let enc = if enabled {
                    crate::encoding::TextEncoding::Utf8
                } else {
                    crate::encoding::encoding_for_path(path)
                };
                doc.set_encoding(enc);
            }
        }
    }

    pub fn ensure_open(&mut self, path: &Path) -> Result<&Document, String> {
        let np = self.open_file(path)?;
        Ok(self.docs.get(&np).unwrap())
    }

    pub fn doc(&self, path: &Path) -> Option<&Document> {
        self.docs.get(&norm_path(path))
    }

    pub fn doc_mut(&mut self, path: &Path) -> Option<&mut Document> {
        self.docs.get_mut(&norm_path(path))
    }

    pub fn client_dir(&self) -> Option<PathBuf> {
        self.files
            .iter()
            .filter(|f| {
                f.path
                    .extension()
                    .is_some_and(|x| x.eq_ignore_ascii_case("edf"))
            })
            .filter_map(|f| f.path.parent().map(Path::to_path_buf))
            .min_by_key(|p| p.as_os_str().len())
    }

    pub fn server_dir(&self) -> Option<PathBuf> {
        self.files
            .iter()
            .filter(|f| {
                f.path
                    .extension()
                    .is_some_and(|x| x.eq_ignore_ascii_case("dat"))
                    && f.path
                        .file_name()
                        .and_then(|n| n.to_str())
                        .is_some_and(|n| {
                            let l = n.to_ascii_lowercase();
                            l.ends_with("_str.dat") || l == "weaponitem.dat"
                        })
            })
            .filter_map(|f| f.path.parent().map(Path::to_path_buf))
            .min_by_key(|p| p.as_os_str().len())
    }

    pub fn locales(&self) -> Vec<String> {
        let Some(cdir) = self.client_dir() else {
            return Vec::new();
        };
        let mut set: HashSet<String> = HashSet::new();
        let mut out = Vec::new();
        for f in &self.files {
            let fname = f.path.file_name().and_then(|n| n.to_str()).unwrap_or("");
            if !fname.to_ascii_lowercase().starts_with("nd") {
                continue;
            }
            if let Some(parent) = f.path.parent() {
                if parent.parent().is_some_and(|gp| same_path(gp, &cdir)) {
                    if let Some(loc) = parent.file_name().and_then(|n| n.to_str()) {
                        if set.insert(loc.to_ascii_lowercase()) {
                            out.push(loc.to_string());
                        }
                    }
                }
            }
        }
        out.sort_by(|a, b| {
            let da = if a.eq_ignore_ascii_case(DEFAULT_LOCALE) { 0 } else { 1 };
            let db = if b.eq_ignore_ascii_case(DEFAULT_LOCALE) { 0 } else { 1 };
            da.cmp(&db).then_with(|| a.to_ascii_lowercase().cmp(&b.to_ascii_lowercase()))
        });
        out
    }

    pub fn set_locale(&mut self, locale: &str) {
        self.locale = if locale.trim().is_empty() {
            DEFAULT_LOCALE.to_string()
        } else {
            locale.to_string()
        };
    }

    pub fn in_locale(&self, path: &Path) -> bool {
        let Some(cdir) = self.client_dir() else {
            return false;
        };
        let loc_dir = cdir.join(&self.locale);
        path.parent().is_some_and(|p| same_path(p, &loc_dir))
    }

    pub fn in_any_locale(&self, path: &Path) -> bool {
        let Some(cdir) = self.client_dir() else {
            return false;
        };
        path.parent().is_some_and(|p| !same_path(p, &cdir))
    }

    pub fn locale_file(&self, stem: &str) -> Option<PathBuf> {
        let mut candidates: Vec<&WsFile> = self
            .files
            .iter()
            .filter(|f| {
                self.in_locale(&f.path)
                    && f.path
                        .file_stem()
                        .and_then(|s| s.to_str())
                        .is_some_and(|s| s.eq_ignore_ascii_case(stem))
            })
            .collect();
        candidates.sort_by_key(|f| {
            if f.path.extension().is_some_and(|x| x.eq_ignore_ascii_case("edf")) {
                0
            } else {
                1
            }
        });
        candidates.first().map(|f| f.path.clone())
    }

    pub fn all_locale_files(&self, stem: &str) -> Vec<PathBuf> {
        let Some(cdir) = self.client_dir() else {
            return Vec::new();
        };
        self.files
            .iter()
            .filter(|f| {
                f.path.parent().and_then(|p| p.parent()).is_some_and(|gp| same_path(gp, &cdir))
                    && f.path
                        .file_stem()
                        .and_then(|s| s.to_str())
                        .is_some_and(|s| s.eq_ignore_ascii_case(stem))
                    && f.path.extension().is_some_and(|x| x.eq_ignore_ascii_case("edf"))
            })
            .map(|f| f.path.clone())
            .collect()
    }

    fn other_side(side: &str) -> &'static str {
        if side == "client" { "server" } else { "client" }
    }

    pub fn file_for_key(&self, key: &str) -> Option<PathBuf> {
        let (side, stem) = key.split_once(':')?;
        self.files
            .iter()
            .find(|f| {
                let f_side = if f.linked {
                    Self::other_side(&self.folder_side)
                } else {
                    self.folder_side.as_str()
                };
                f_side.eq_ignore_ascii_case(side)
                    && f.path
                        .file_stem()
                        .and_then(|s| s.to_str())
                        .is_some_and(|s| s.eq_ignore_ascii_case(stem))
            })
            .map(|f| f.path.clone())
    }

    /// Background-opens files needed by relation rules for both sides.
    pub fn attach_links(&mut self) -> usize {
        let Some(ref set) = self.links else {
            return 0;
        };
        self.bg_docs.clear();
        let mut count = 0usize;
        let sides: Vec<(String, Option<PathBuf>)> = vec![
            (self.folder_side.clone(), self.primary_dir.clone()),
            (Self::other_side(&self.folder_side).to_string(), self.linked_dir.clone()),
        ];
        for (side, dir_opt) in sides {
            let Some(dir) = dir_opt else { continue };
            let needed = links::files_needed(set, &side);
            let mut found: HashMap<String, PathBuf> = HashMap::new();
            let mut dirs = vec![dir.clone()];
            if let Ok(rd) = std::fs::read_dir(&dir) {
                let mut subs: Vec<PathBuf> = rd
                    .flatten()
                    .map(|e| e.path())
                    .filter(|p| p.is_dir())
                    .collect();
                subs.sort();
                dirs.extend(subs);
            }
            for d in dirs {
                let Ok(rd) = std::fs::read_dir(&d) else { continue };
                for e in rd.flatten() {
                    let p = e.path();
                    let ext = p
                        .extension()
                        .and_then(|x| x.to_str())
                        .unwrap_or("")
                        .to_ascii_lowercase();
                    if ext != "dat" && ext != "edf" {
                        continue;
                    }
                    let stem = p
                        .file_stem()
                        .and_then(|s| s.to_str())
                        .unwrap_or("")
                        .to_ascii_lowercase();
                    if needed.contains(&stem) {
                        found.entry(stem).or_insert(p);
                    }
                }
            }
            for (stem, p) in found {
                if let Ok(d) = Document::open(&p, &self.reg) {
                    self.bg_docs.insert(links::doc_key(&side, &stem), d);
                    count += 1;
                }
            }
        }
        count
    }

    /// Builds a combined `Docs` view: background docs overridden by open user docs
    /// (with current locale ND files taking priority).
    pub fn link_docs_view(&self) -> Docs<'_> {
        let mut view: Docs = self
            .bg_docs
            .iter()
            .map(|(k, d)| (k.clone(), d))
            .collect();
        for d in self.docs.values() {
            let k = doc_key(d);
            let replace = match view.get(&k) {
                None => true,
                Some(prev) => self.in_locale(&d.path) && !self.in_locale(&prev.path),
            };
            if replace {
                view.insert(k, d);
            }
        }
        view
    }

    pub fn pairs_of(&self, doc_path: &Path, table_idx: usize) -> Vec<PairChip> {
        let Some(doc) = self.doc(doc_path) else {
            return Vec::new();
        };
        let Some(table) = doc.tables.get(table_idx) else {
            return Vec::new();
        };
        let key = doc_key(doc);
        let mut keys = Vec::new();
        if let Some(ref set) = self.links {
            keys.extend(links::counterparts(set, &key, &table.name));
        }
        if key.starts_with("client:") {
            let same = format!("server:{}", table.name.to_ascii_lowercase());
            if self.file_for_key(&same).is_some() && !keys.iter().any(|k| k.eq_ignore_ascii_case(&same)) {
                keys.insert(0, same);
            }
            let current = keys.clone();
            for k in current {
                let str_key = format!("{k}_str");
                if self.file_for_key(&str_key).is_some() && !keys.iter().any(|x| x.eq_ignore_ascii_case(&str_key)) {
                    keys.push(str_key);
                }
            }
        }
        keys.into_iter()
            .filter(|k| k.starts_with("server:"))
            .map(|k| {
                let is_str = k.ends_with("_str");
                let path = self.file_for_key(&k);
                let stem = k.split_once(':').map(|x| x.1).unwrap_or(&k);
                let nice = if stem.eq_ignore_ascii_case(&table.name) {
                    format!("{}.dat", table.name)
                } else {
                    format!("{stem}.dat")
                };
                let file_label = path
                    .as_ref()
                    .and_then(|p| p.file_name())
                    .and_then(|n| n.to_str())
                    .map(str::to_string)
                    .unwrap_or(nice);
                PairChip {
                    tag: if is_str { "STR" } else { "SERVER" }.to_string(),
                    text: if path.is_none() {
                        format!("{file_label} missing")
                    } else if is_str {
                        "names".to_string()
                    } else {
                        file_label
                    },
                    key: k,
                    missing: path.is_none() && !is_str,
                    path,
                }
            })
            .collect()
    }

    pub fn catalog(&mut self) -> Vec<SubjectGroup> {
        let mut catalog_files: Vec<PathBuf> = self
            .files
            .iter()
            .filter(|f| {
                !f.linked
                    && self.folder_side == "client"
                    && !f.label.contains('/')
                    && f.path.extension().is_some_and(|x| x.eq_ignore_ascii_case("edf"))
            })
            .map(|f| f.path.clone())
            .collect();

        if self.folder_side == "client" {
            let stems: HashSet<String> = catalog_files
                .iter()
                .filter_map(|p| p.file_stem().and_then(|s| s.to_str()).map(|s| s.to_ascii_lowercase()))
                .collect();
            let extra: Vec<PathBuf> = self
                .files
                .iter()
                .filter(|f| {
                    !f.linked
                        && self.in_locale(&f.path)
                        && f.path.extension().is_some_and(|x| x.eq_ignore_ascii_case("edf"))
                        && !is_nd_stem(&f.path)
                        && f.path
                            .file_stem()
                            .and_then(|s| s.to_str())
                            .is_some_and(|s| !stems.contains(&s.to_ascii_lowercase()))
                })
                .map(|f| f.path.clone())
                .collect();
            catalog_files.extend(extra);
        }

        catalog_files.sort_by(|a, b| {
            subject_order(a)
                .cmp(&subject_order(b))
                .then_with(|| a.to_string_lossy().cmp(&b.to_string_lossy()))
        });

        for p in &catalog_files {
            if !self.docs.contains_key(p) {
                match Document::open(p, &self.reg) {
                    Ok(doc) => {
                        self.docs.insert(p.clone(), doc);
                    }
                    Err(e) => {
                        if let Some(f) = self.files.iter_mut().find(|f| f.path == *p) {
                            f.error = Some(e);
                        }
                    }
                }
            }
        }

        let mut paired_keys: HashSet<String> = HashSet::new();
        let mut groups = Vec::new();
        for p in &catalog_files {
            let Some(doc) = self.docs.get(p) else {
                continue;
            };
            let title = subject_of(p);
            let mut tables = Vec::new();
            for (ti, t) in doc.tables.iter().enumerate() {
                let pairs = self.pairs_of(p, ti);
                for pc in &pairs {
                    paired_keys.insert(pc.key.to_ascii_lowercase());
                }
                let missing_server_count = pairs.iter().filter(|pc| pc.missing).count();
                tables.push(CatalogTable {
                    doc_path: p.clone(),
                    table_idx: ti,
                    name: t.name.clone(),
                    row_count: t.count(),
                    note: t.note.clone(),
                    is_raw: t.generic,
                    pairs,
                    missing_server_count,
                });
            }
            groups.push(SubjectGroup {
                title,
                tables,
                server_only_files: Vec::new(),
            });
        }

        let server_only: Vec<WsFile> = self
            .files
            .iter()
            .filter(|f| {
                f.linked
                    && f.path.extension().is_some_and(|x| x.eq_ignore_ascii_case("dat"))
                    && f.path
                        .file_stem()
                        .and_then(|s| s.to_str())
                        .is_some_and(|s| !paired_keys.contains(&format!("server:{}", s.to_ascii_lowercase())))
            })
            .cloned()
            .collect();
        if !server_only.is_empty() {
            groups.push(SubjectGroup {
                title: "Server-only scripts".to_string(),
                tables: Vec::new(),
                server_only_files: server_only,
            });
        }
        groups
    }

    // ── Cross-file transactions & Row Families ───────────────────────────

    pub fn record_transaction(&mut self, docs: Vec<PathBuf>) {
        if docs.is_empty() {
            return;
        }
        let mut unique = Vec::new();
        for d in docs {
            let nd = norm_path(&d);
            if !unique.contains(&nd) {
                unique.push(nd);
            }
        }
        self.tx_undo.push(CrossTx { docs: unique });
        self.tx_redo.clear();
    }

    pub fn undo_transaction(&mut self, active_path: &Path) -> Result<(Vec<PathBuf>, Option<Focus>), String> {
        let np = norm_path(active_path);
        if let Some(pos) = self.tx_undo.iter().rposition(|tx| tx.docs.contains(&np)) {
            if pos == self.tx_undo.len() - 1 {
                let tx = self.tx_undo.pop().unwrap();
                let mut focus = None;
                for p in &tx.docs {
                    if let Some(d) = self.docs.get_mut(p) {
                        let f = d.undo();
                        if *p == np {
                            focus = f;
                        }
                    }
                }
                let docs = tx.docs.clone();
                self.tx_redo.push(tx);
                return Ok((docs, focus));
            }
        }
        let d = self.docs.get_mut(&np).ok_or("document not open")?;
        let f = d.undo();
        Ok((vec![np], f))
    }

    pub fn redo_transaction(&mut self, active_path: &Path) -> Result<(Vec<PathBuf>, Option<Focus>), String> {
        let np = norm_path(active_path);
        if let Some(pos) = self.tx_redo.iter().rposition(|tx| tx.docs.contains(&np)) {
            if pos == self.tx_redo.len() - 1 {
                let tx = self.tx_redo.pop().unwrap();
                let mut focus = None;
                for p in &tx.docs {
                    if let Some(d) = self.docs.get_mut(p) {
                        let f = d.redo();
                        if *p == np {
                            focus = f;
                        }
                    }
                }
                let docs = tx.docs.clone();
                self.tx_undo.push(tx);
                return Ok((docs, focus));
            }
        }
        let d = self.docs.get_mut(&np).ok_or("document not open")?;
        let f = d.redo();
        Ok((vec![np], f))
    }

    pub fn save_transaction(&mut self, active_path: &Path) -> Result<Vec<PathBuf>, String> {
        let np = norm_path(active_path);
        let mut group: HashSet<PathBuf> = HashSet::new();
        group.insert(np.clone());
        // Collect every dirty doc sharing any transaction with active_path
        let mut changed = true;
        while changed {
            changed = false;
            for tx in &self.tx_undo {
                if tx.docs.iter().any(|p| group.contains(p)) {
                    for p in &tx.docs {
                        if group.insert(p.clone()) {
                            changed = true;
                        }
                    }
                }
            }
        }
        let mut saved = Vec::new();
        for p in group {
            if let Some(d) = self.docs.get_mut(&p) {
                if d.dirty() || p == np {
                    d.save(None, true)?;
                    saved.push(p);
                }
            }
        }
        Ok(saved)
    }

    pub fn save_all(&mut self) -> Result<Vec<PathBuf>, String> {
        let mut saved = Vec::new();
        let keys: Vec<PathBuf> = self.docs.keys().cloned().collect();
        for p in keys {
            if let Some(d) = self.docs.get_mut(&p) {
                if d.dirty() {
                    d.save(None, true)?;
                    saved.push(p);
                }
            }
        }
        Ok(saved)
    }

    fn prepare_family_docs(&mut self, path: &Path, table_idx: usize) -> FamilyDocs {
        let np = norm_path(path);
        let Some(doc) = self.docs.get(&np) else {
            return (None, None, Vec::new(), Vec::new());
        };
        let Some(table) = doc.tables.get(table_idx) else {
            return (None, None, Vec::new(), Vec::new());
        };
        let table_name = table.name.clone();
        let layout = doc.layout();

        let is_server = layout == Layout::Server;
        if !is_server && (layout == Layout::Stream || is_nd_stem(&np)) {
            return (None, None, Vec::new(), Vec::new());
        }

        let client_ref: Option<(PathBuf, usize)> = if is_server {
            // Find Item.edf with matching table name
            let item_path = self.files.iter().find(|f| {
                f.path
                    .file_stem()
                    .and_then(|s| s.to_str())
                    .is_some_and(|s| s.eq_ignore_ascii_case("item"))
                    && !self.in_any_locale(&f.path)
            }).map(|f| f.path.clone());
            if let Some(ip) = item_path {
                let _ = self.open_file(&ip);
                self.docs.get(&ip).and_then(|d| {
                    if is_client_item_doc(d) {
                        d.tables.iter().position(|t| t.name.eq_ignore_ascii_case(&table_name)).map(|ti| (ip, ti))
                    } else {
                        None
                    }
                })
            } else {
                None
            }
        } else {
            Some((np.clone(), table_idx))
        };

        let server_ref: Option<(PathBuf, usize)> = if is_server {
            Some((np.clone(), table_idx))
        } else if self.docs.get(&np).is_some_and(is_client_item_doc) {
            let skey = format!("server:{}", table_name.to_ascii_lowercase());
            if let Some(sp) = self.file_for_key(&skey) {
                let _ = self.open_file(&sp);
                self.docs.get(&sp).and_then(|d| {
                    if d.tables.len() == 1 {
                        Some((sp, 0))
                    } else {
                        None
                    }
                })
            } else {
                None
            }
        } else {
            None
        };

        let mut names = Vec::new();
        let mut descs = Vec::new();
        if let Some((ref cp, cti)) = client_ref {
            let c_stem = cp.file_stem().and_then(|s| s.to_str()).unwrap_or("");
            let nd_stem = format!("ND{c_stem}");
            let nd_files = self.all_locale_files(&nd_stem);
            for nf in nd_files {
                let _ = self.open_file(&nf);
            }
            let c_table_name = self.docs.get(cp).and_then(|d| d.tables.get(cti)).map(|t| t.name.clone()).unwrap_or_default();
            let c_single = self.docs.get(cp).is_some_and(|d| d.tables.len() == 1);
            for nf in self.all_locale_files(&nd_stem) {
                if let Some(nd_doc) = self.docs.get(&nf) {
                    let peers = crate::joins::nd_peers(&c_table_name, c_single, nd_doc);
                    for (pi, by_index) in peers {
                        if by_index {
                            descs.push((nf.clone(), pi));
                        } else {
                            names.push((nf.clone(), pi));
                        }
                    }
                }
            }
        }

        (client_ref, server_ref, names, descs)
    }

    pub fn insert_family_rows(
        &mut self,
        path: &Path,
        table_idx: usize,
        at: usize,
        count: usize,
        template: Option<usize>,
    ) -> Result<Vec<PathBuf>, String> {
        let np = norm_path(path);
        let (client_ref, server_ref, names, descs) = self.prepare_family_docs(&np, table_idx);

        // Always perform the requested insert on the primary table first
        {
            let doc = self.docs.get_mut(&np).ok_or("document not open")?;
            doc.insert_rows(table_idx, at, count, template)?;
        }
        let mut touched = vec![np.clone()];

        for peer in [client_ref, server_ref].into_iter().flatten() {
            if peer == (np.clone(), table_idx) {
                continue;
            }
            if let Some(d) = self.docs.get_mut(&peer.0) {
                if let Some(tb) = d.tables.get(peer.1) {
                    if at <= tb.count() {
                        let tpl = template.filter(|&r| r < tb.count());
                        d.insert_rows(peer.1, at, count, tpl)?;
                        touched.push(peer.0);
                    }
                }
            }
        }

        for (np_nd, ti) in names {
            if (np_nd.clone(), ti) == (np.clone(), table_idx) {
                continue;
            }
            if let Some(d) = self.docs.get_mut(&np_nd) {
                if let Some(tb) = d.tables.get(ti) {
                    if at <= tb.count() {
                        let tpl = template.filter(|&r| r < tb.count());
                        d.insert_rows(ti, at, count, tpl)?;
                        touched.push(np_nd);
                    }
                }
            }
        }

        for (np_nd, ti) in descs {
            if let Some(d) = self.docs.get_mut(&np_nd) {
                let mut shifts = Vec::new();
                if let Some(tb) = d.tables.get(ti) {
                    if let Some(idx_col) = tb.cols.iter().position(|c| c.name.eq_ignore_ascii_case("Index")) {
                        let mut buf = String::new();
                        for r in 0..tb.count() {
                            buf.clear();
                            tb.cell_text(r, idx_col, &mut buf);
                            if let Ok(i) = buf.trim().parse::<usize>() {
                                if i >= at {
                                    shifts.push((r, idx_col, (i + count).to_string()));
                                }
                            }
                        }
                        if !shifts.is_empty() {
                            d.begin_batch(&format!("Shift descriptions (+{count})"));
                            for (r, c, v) in shifts {
                                let _ = d.set_cell(ti, r, c, &v);
                            }
                            d.end_batch();
                            touched.push(np_nd);
                        }
                    }
                }
            }
        }

        self.record_transaction(touched.clone());
        Ok(touched)
    }

    pub fn delete_family_rows(
        &mut self,
        path: &Path,
        table_idx: usize,
        at: usize,
        count: usize,
    ) -> Result<Vec<PathBuf>, String> {
        let np = norm_path(path);
        let (client_ref, server_ref, names, descs) = self.prepare_family_docs(&np, table_idx);

        {
            let doc = self.docs.get_mut(&np).ok_or("document not open")?;
            doc.delete_rows(table_idx, at, count)?;
        }
        let mut touched = vec![np.clone()];

        for peer in [client_ref, server_ref].into_iter().flatten() {
            if peer == (np.clone(), table_idx) {
                continue;
            }
            if let Some(d) = self.docs.get_mut(&peer.0) {
                if let Some(tb) = d.tables.get(peer.1) {
                    if at < tb.count() {
                        let del = count.min(tb.count() - at);
                        d.delete_rows(peer.1, at, del)?;
                        touched.push(peer.0);
                    }
                }
            }
        }

        for (np_nd, ti) in names {
            if (np_nd.clone(), ti) == (np.clone(), table_idx) {
                continue;
            }
            if let Some(d) = self.docs.get_mut(&np_nd) {
                if let Some(tb) = d.tables.get(ti) {
                    if at < tb.count() {
                        let del = count.min(tb.count() - at);
                        d.delete_rows(ti, at, del)?;
                        touched.push(np_nd);
                    }
                }
            }
        }

        for (np_nd, ti) in descs {
            if let Some(d) = self.docs.get_mut(&np_nd) {
                let mut gone = Vec::new();
                let mut shifts = Vec::new();
                if let Some(tb) = d.tables.get(ti) {
                    if let Some(idx_col) = tb.cols.iter().position(|c| c.name.eq_ignore_ascii_case("Index")) {
                        let mut buf = String::new();
                        for r in 0..tb.count() {
                            buf.clear();
                            tb.cell_text(r, idx_col, &mut buf);
                            if let Ok(i) = buf.trim().parse::<usize>() {
                                if i >= at && i < at + count {
                                    gone.push(r);
                                } else if i >= at + count {
                                    shifts.push((r, idx_col, (i - count).to_string()));
                                }
                            }
                        }
                        if !shifts.is_empty() || !gone.is_empty() {
                            d.begin_batch("Update descriptions for deleted rows");
                            for (r, c, v) in shifts {
                                let _ = d.set_cell(ti, r, c, &v);
                            }
                            gone.sort_unstable_by(|a, b| b.cmp(a));
                            for r in gone {
                                let _ = d.delete_rows(ti, r, 1);
                            }
                            d.end_batch();
                            touched.push(np_nd);
                        }
                    }
                }
            }
        }

        self.record_transaction(touched.clone());
        Ok(touched)
    }

    // ── Relations & Linked Editing ───────────────────────────────────────

    pub fn links_for_cell(&self, doc_path: &Path, table_idx: usize, col: usize, file_row: Option<usize>) -> CellRelations {
        let Some(ref set) = self.links else {
            return CellRelations::default();
        };
        let Some(doc) = self.doc(doc_path) else {
            return CellRelations::default();
        };
        let Some(table) = doc.tables.get(table_idx) else {
            return CellRelations::default();
        };
        let key = doc_key(doc);
        let docs = self.link_docs_view();

        let writes = links::links_for(set, &key, &table.name, col)
            .into_iter()
            .map(|l| {
                let (verified, agree, rows) = match links::check(set, &docs, l.rule, 0) {
                    Some(rc) => (rc.verified(), rc.agree, rc.rows),
                    None => (false, 0, 0),
                };
                let (expected, holds, error) = match file_row {
                    Some(r) => match links::eval_at(set, &docs, l.rule, r) {
                        Ok((exp, h)) => (Some(exp), Some(h), None),
                        Err(e) => (None, None, Some(e)),
                    },
                    None => (None, None, None),
                };
                WriteRuleInfo {
                    rule: l.rule,
                    formula: l.formula,
                    kind: l.kind,
                    sources: l.sources,
                    verified,
                    agree,
                    rows,
                    expected,
                    holds,
                    error,
                }
            })
            .collect();

        let feeds = links::dependents(set, &key, &table.name, col);
        CellRelations { writes, feeds }
    }

    pub fn dependents_of_cell(&self, doc_path: &Path, table_idx: usize, col: usize) -> Vec<CellLinks> {
        let Some(ref set) = self.links else {
            return Vec::new();
        };
        let Some(doc) = self.doc(doc_path) else {
            return Vec::new();
        };
        let Some(table) = doc.tables.get(table_idx) else {
            return Vec::new();
        };
        links::dependents(set, &doc_key(doc), &table.name, col)
    }

    pub fn apply_server_value(
        &mut self,
        doc_path: &Path,
        table_idx: usize,
        file_row: usize,
        col: usize,
        value: &str,
    ) -> Result<bool, String> {
        let np = norm_path(doc_path);
        let doc = self.docs.get_mut(&np).ok_or("document not open")?;
        doc.set_cell(table_idx, file_row, col, value)
    }

    pub fn sync_table_from_server(
        &mut self,
        doc_path: &Path,
        table_idx: usize,
        dry_run: bool,
    ) -> Result<SyncPlan, String> {
        let np = norm_path(doc_path);
        let (key, table_name) = {
            let doc = self.docs.get(&np).ok_or("document not open")?;
            let tb = doc.tables.get(table_idx).ok_or("no such table")?;
            (doc_key(doc), tb.name.clone())
        };
        let edits = {
            let set = self.links.as_ref().ok_or("no relation rules loaded")?;
            let docs = self.link_docs_view();
            links::derive(set, &docs, &key, &table_name)
        };
        let mut plan = SyncPlan {
            doc_path: np.clone(),
            tables: Vec::new(),
            total_cells: edits.len(),
        };
        if !edits.is_empty() {
            let count = if dry_run {
                edits.len()
            } else {
                let doc = self.docs.get_mut(&np).ok_or("document not open")?;
                doc.begin_batch(&format!("Sync {} from server ({} cells)", table_name, edits.len()));
                let mut changed = 0;
                for (r, c, v) in edits {
                    if let Ok(true) = doc.set_cell(table_idx, r, c, &v) {
                        changed += 1;
                    }
                }
                doc.end_batch();
                changed
            };
            if count > 0 {
                plan.total_cells = count;
                plan.tables.push(SyncTablePlan {
                    table_idx,
                    table_name,
                    changed_cells: count,
                });
            } else {
                plan.total_cells = 0;
            }
        }
        Ok(plan)
    }

    pub fn propagate_server_edit(
        &mut self,
        doc_path: &Path,
        table_idx: usize,
        col: usize,
        file_rows: &[usize],
    ) -> Result<PropagateReport, String> {
        if !self.linked_editing || self.links.is_none() {
            return Ok(PropagateReport::default());
        }
        let np = norm_path(doc_path);
        let (key, table_name) = {
            let doc = self.docs.get(&np).ok_or("document not open")?;
            let tb = doc.tables.get(table_idx).ok_or("no such table")?;
            (doc_key(doc), tb.name.clone())
        };

        let raw_edits = {
            let set = self.links.as_ref().unwrap();
            let docs = self.link_docs_view();
            links::propagate(set, &docs, &key, &table_name, col, file_rows)
        };

        let mut report = PropagateReport::default();
        if raw_edits.is_empty() {
            return Ok(report);
        }

        // Open any closed target documents in the workspace so linked edits reach them
        let mut by_key: HashMap<String, Vec<(String, usize, usize, String)>> = HashMap::new();
        for (dk, tn, r, c, v) in raw_edits {
            by_key.entry(dk).or_default().push((tn, r, c, v));
        }

        let mut touched_paths = vec![np];
        for (dk, list) in by_key {
            let target_path = self.docs.values().find(|d| doc_key(d) == dk).map(|d| d.path.clone()).or_else(|| {
                let fp = self.file_for_key(&dk)?;
                self.open_file(&fp).ok()
            });
            let Some(tp) = target_path else {
                report.closed_keys.push(dk);
                continue;
            };
            if let Some(tdoc) = self.docs.get_mut(&tp) {
                tdoc.begin_batch(&format!("Linked from {table_name} ({} cells)", list.len()));
                let mut any = false;
                for (tn, r, c, v) in list {
                    if let Some(ti) = tdoc.tables.iter().position(|x| x.name.eq_ignore_ascii_case(&tn)) {
                        if let Ok(true) = tdoc.set_cell(ti, r, c, &v) {
                            any = true;
                            report.applied.push(AppliedEdit {
                                key: dk.clone(),
                                doc_path: tp.clone(),
                                table_name: tn,
                                file_row: r,
                                col: c,
                                value: v,
                            });
                        }
                    }
                }
                tdoc.end_batch();
                if any {
                    touched_paths.push(tp);
                }
            }
        }

        if touched_paths.len() > 1 {
            self.record_transaction(touched_paths.clone());
        }
        report.touched_paths = touched_paths;
        Ok(report)
    }

    pub fn set_cell_with_links(
        &mut self,
        doc_path: &Path,
        table_idx: usize,
        file_row: usize,
        col: usize,
        value: &str,
    ) -> Result<EditResult, String> {
        let np = norm_path(doc_path);
        let changed = {
            let doc = self.docs.get_mut(&np).ok_or("document not open")?;
            doc.set_cell(table_idx, file_row, col, value)?
        };
        if !changed {
            return Ok(EditResult::default());
        }
        let propagated = self.propagate_server_edit(&np, table_idx, col, &[file_row])?;
        Ok(EditResult { changed: true, propagated })
    }
}
