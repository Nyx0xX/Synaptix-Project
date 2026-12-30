//! Flattens ten pointed ends of the invisible wall outline in front of the hall gates of Crag Mine.
//!
//! Each end is side, tip, side. The tip line is laid straight between the outer ends of the two
//! sides and the sides go, so the outline stays closed. The outline is drawn twice in the original
//! file, a few centimetres apart, so every end has two rows.
//! `SynaptixClient` makes the same change in `godot/scripts/world/map/wall_edits.gd`. Change both or
//! neither. The original `.ebp` is not touched.

use crate::bsp::{CBsp, FloorPatch};

/// Invisible floor added under the Crag Mine bridge deck (`COLLISION_DELTA.md` #1, node `SectorRMPlug`).
/// Closes a gap where a player could otherwise fall out of the map.
/// The client's list has it in Godot units (y -158.2, x -46.4 to -9.5, z -426.5 to -421.6): one Godot
/// unit is ten RF units and Z points the other way.
pub const CRAG_MINE_BRIDGE_PLUG: FloorPatch = FloorPatch {
    name: "SectorRMPlug",
    y: -1582.0,
    x_min: -464.0,
    x_max: -95.0,
    z_min: 4216.0,
    z_max: 4265.0,
};

/// A straight walk of about 300 units through every changed gate: name, start, end (RF units, the
/// feet on the floor of the hall). For `%move resources x y z` and for the tests.
pub const CRAG_MINE_GATE_WALKS: [(&str, [f32; 3], [f32; 3]); 10] = [
    ("p01b", [-2638.0, -1688.0, -2040.0], [-2927.0, -1690.0, -1962.0]),
    ("p01c", [-2473.0, -1687.0, -2011.0], [-2174.0, -1691.0, -1985.0]),
    ("p01d", [-269.0, -1540.0, 3393.0], [-269.0, -1535.0, 3693.0]),
    ("p01e", [-243.0, -1539.0, 3854.0], [-269.0, -1539.0, 4153.0]),
    ("p02b", [-455.0, -290.0, -3658.0], [-353.0, -290.0, -3376.0]),
    ("p02d", [-267.0, -285.0, -3241.0], [-117.0, -289.0, -2981.0]),
    ("p02f", [2357.0, -1190.0, 2704.0], [2383.0, -1194.0, 3003.0]),
    ("p02g", [2378.0, -1194.0, 2246.0], [2352.0, -1190.0, 2545.0]),
    ("p04a", [-2473.0, -1687.0, -1958.0], [-2173.0, -1691.0, -1958.0]),
    ("p06c", [-307.0, -1535.0, 3853.0], [-281.0, -1539.0, 4152.0]),
];

/// The same for the bridge over the floor patch.
pub const CRAG_MINE_BRIDGE_WALK: ([f32; 3], [f32; 3]) =
    ([-400.0, -1538.0, 4220.0], [-160.0, -1538.0, 4220.0]);

struct WallEnd {
    tip: u16,
    /// The side at the tip's start, the side at the tip's end.
    sides: [u16; 2],
    from: [f32; 3],
    to: [f32; 3],
}

/// Largest distance between an expected and a found point, in RF units.
const JOIN: f32 = 0.2;

const CRAG_MINE: [WallEnd; 20] = [
    // p01b
    WallEnd {
        tip: 1711,
        sides: [1710, 1712],
        from: [-2789.37, -2001.32, -2015.89],
        to: [-2780.97, -1999.79, -2004.94],
    },
    // p01b
    WallEnd {
        tip: 4529,
        sides: [4528, 4530],
        from: [-2790.37, -1855.48, -2014.50],
        to: [-2780.85, -1854.33, -2005.99],
    },
    // p01c
    WallEnd {
        tip: 1692,
        sides: [1691, 1693],
        from: [-2326.22, -2001.47, -2004.35],
        to: [-2318.95, -2001.42, -2021.50],
    },
    // p01c
    WallEnd {
        tip: 4510,
        sides: [4509, 4511],
        from: [-2326.03, -1855.91, -2005.83],
        to: [-2318.09, -1855.64, -2020.39],
    },
    // p01d
    WallEnd {
        tip: 1578,
        sides: [1577, 1579],
        from: [-242.00, -1849.16, 3538.69],
        to: [-255.97, -1847.76, 3546.45],
    },
    // p01d
    WallEnd {
        tip: 4898,
        sides: [4897, 4899],
        from: [-242.95, -1703.36, 3537.79],
        to: [-254.68, -1702.18, 3546.20],
    },
    // p01e
    WallEnd {
        tip: 1560,
        sides: [1559, 1561],
        from: [-252.58, -1847.93, 4000.34],
        to: [-239.80, -1849.68, 4008.04],
    },
    // p01e
    WallEnd {
        tip: 4880,
        sides: [4879, 4881],
        from: [-251.79, -1702.15, 4001.17],
        to: [-241.57, -1703.92, 4008.82],
    },
    // p02b
    WallEnd {
        tip: 2096,
        sides: [2095, 2097],
        from: [-406.93, -597.81, -3514.80],
        to: [-429.16, -600.14, -3509.21],
    },
    // p02b
    WallEnd {
        tip: 4670,
        sides: [4669, 4671],
        from: [-407.66, -452.27, -3514.57],
        to: [-427.70, -454.16, -3511.56],
    },
    // p02d
    WallEnd {
        tip: 2115,
        sides: [2114, 2116],
        from: [-205.89, -600.11, -3099.94],
        to: [-194.91, -598.15, -3112.79],
    },
    // p02d
    WallEnd {
        tip: 4689,
        sides: [4688, 4690],
        from: [-204.98, -454.41, -3099.74],
        to: [-195.63, -452.70, -3112.61],
    },
    // p02f
    WallEnd {
        tip: 2001,
        sides: [2000, 2002],
        from: [2348.59, -1504.75, 2858.50],
        to: [2362.33, -1502.47, 2851.73],
    },
    // p02f
    WallEnd {
        tip: 4813,
        sides: [4812, 4814],
        from: [2349.39, -1359.01, 2859.22],
        to: [2361.87, -1356.89, 2851.98],
    },
    // p02g
    WallEnd {
        tip: 1981,
        sides: [1980, 1982],
        from: [2360.22, -1502.62, 2398.23],
        to: [2350.00, -1504.31, 2390.33],
    },
    // p02g
    WallEnd {
        tip: 4793,
        sides: [4792, 4794],
        from: [2358.53, -1356.91, 2397.57],
        to: [2350.92, -1358.44, 2389.23],
    },
    // p04a
    WallEnd {
        tip: 1322,
        sides: [1321, 1323],
        from: [-2319.31, -1823.21, -1939.51],
        to: [-2325.91, -1822.87, -1956.56],
    },
    // p04a
    WallEnd {
        tip: 5206,
        sides: [5205, 5207],
        from: [-2318.52, -1822.45, -1940.35],
        to: [-2325.92, -1822.38, -1955.84],
    },
    // p06c
    WallEnd {
        tip: 1938,
        sides: [1937, 1939],
        from: [-326.77, -1640.30, 4007.21],
        to: [-300.38, -1638.31, 4000.65],
    },
    // p06c
    WallEnd {
        tip: 3946,
        sides: [3945, 3947],
        from: [-325.94, -1642.59, 4007.85],
        to: [-300.91, -1640.73, 4000.91],
    },
];

/// Changes the walls (and registers invisible floor patches) of `map_name` if it has edits.
/// Returns the number of flattened wall ends. Wall lines change only if every line is where expected.
pub fn apply(map_name: &str, bsp: &mut CBsp) -> usize {
    if !map_name.eq_ignore_ascii_case("resources") {
        return 0;
    }
    if (bsp.m_bLoaded || !bsp.mCFLine.is_empty())
        && !bsp
            .extra_floors
            .iter()
            .any(|p| p.name == CRAG_MINE_BRIDGE_PLUG.name)
    {
        bsp.extra_floors.push(CRAG_MINE_BRIDGE_PLUG);
    }
    let mut links = Vec::with_capacity(CRAG_MINE.len());
    for end in &CRAG_MINE {
        let Some(link) = resolve(bsp, end) else {
            tracing::warn!(
                map = map_name,
                line = end.tip,
                "wall line is not where it is expected, walls stay as they are"
            );
            return 0;
        };
        links.push(link);
    }

    // Lines listed in each leaf, without the dropped ones and with the new course of the tips.
    let mut leaves: Vec<Vec<u16>> = bsp
        .mCFLeaf
        .iter()
        .map(|leaf| {
            let start = leaf.start_id as usize;
            let end = start + usize::from(leaf.line_num);
            bsp.mCFLineId.get(start..end).unwrap_or(&[]).to_vec()
        })
        .collect();
    let gone: Vec<u16> = CRAG_MINE
        .iter()
        .flat_map(|e| [e.tip, e.sides[0], e.sides[1]])
        .collect();
    for lines in &mut leaves {
        lines.retain(|id| !gone.contains(id));
    }
    for (end, link) in CRAG_MINE.iter().zip(&links) {
        let line = &mut bsp.mCFLine[usize::from(end.tip)];
        line.start_v = link[0];
        line.end_v = link[1];
        let height = line.height;
        let (a, b) = (
            bsp.mCFVertex[usize::from(link[0])],
            bsp.mCFVertex[usize::from(link[1])],
        );
        let quad = [
            a,
            b,
            [a[0], a[1] + height, a[2]],
            [b[0], b[1] + height, b[2]],
        ];
        let mut touched = Vec::new();
        leaves_touching(bsp, 1, &quad, &mut touched, 0);
        for leaf in touched {
            if let Some(lines) = leaves.get_mut(leaf) {
                if !lines.contains(&end.tip) {
                    lines.push(end.tip);
                }
            }
        }
    }

    bsp.mCFLineId.clear();
    for (leaf, lines) in bsp.mCFLeaf.iter_mut().zip(&leaves) {
        leaf.start_id = bsp.mCFLineId.len() as u32;
        leaf.line_num = lines.len() as u16;
        bsp.mCFLineId.extend_from_slice(lines);
    }
    bsp.SetCFNormal();
    links.len()
}

/// Vertex numbers of the outer ends of both sides, if all three lines join as expected.
fn resolve(bsp: &CBsp, end: &WallEnd) -> Option<[u16; 2]> {
    let tip = bsp.mCFLine.get(usize::from(end.tip))?;
    let outer = |side: u16, joint: u16, expected: [f32; 3]| {
        let line = bsp.mCFLine.get(usize::from(side))?;
        let v = if near(bsp, line.start_v, *bsp.mCFVertex.get(usize::from(joint))?) {
            line.end_v
        } else if near(bsp, line.end_v, *bsp.mCFVertex.get(usize::from(joint))?) {
            line.start_v
        } else {
            return None;
        };
        near(bsp, v, expected).then_some(v)
    };
    Some([
        outer(end.sides[0], tip.start_v, end.from)?,
        outer(end.sides[1], tip.end_v, end.to)?,
    ])
}

fn near(bsp: &CBsp, vertex: u16, p: [f32; 3]) -> bool {
    bsp.mCFVertex
        .get(usize::from(vertex))
        .is_some_and(|v| (0..3).all(|i| (v[i] - p[i]).abs() < JOIN))
}

/// Every leaf the quad can reach. May name a few more than needed, never fewer.
fn leaves_touching(
    bsp: &CBsp,
    node: i16,
    quad: &[[f32; 3]; 4],
    out: &mut Vec<usize>,
    depth: usize,
) {
    if node <= 0 || depth > 256 {
        return;
    }
    let Some(n) = bsp.mNode.get(node as usize) else {
        return;
    };
    let Some(normal) = bsp.mCNNormal.get(n.f_normal_id as usize) else {
        return;
    };
    let side = quad.map(|p| normal[0] * p[0] + normal[1] * p[1] + normal[2] * p[2] - n.d);
    for (child, hit) in [
        (n.front, side.iter().any(|d| *d > -0.1)),
        (n.back, side.iter().any(|d| *d < 0.1)),
    ] {
        if hit && child < 0 {
            out.push((-1 - i32::from(child)) as usize);
        } else if hit {
            leaves_touching(bsp, child, quad, out, depth + 1);
        }
    }
}

#[cfg(test)]
mod tests {
    use super::*;
    use std::path::Path;
    use zs_data::CaseSafeFs;

    fn load(name: &str) -> Option<CBsp> {
        let bin = Path::new(env!("CARGO_MANIFEST_DIR"))
            .join("../../../RFO_AoP_415/Server/Zoneserver/RF_Bin");
        if !bin.exists() {
            return None;
        }
        let vfs = CaseSafeFs::build(&bin).unwrap();
        let bytes = |ext: &str| vfs.read_bytes(&format!("Map/{name}/{name}.{ext}"));
        let mut bsp =
            CBsp::LoadBsp_FromBytes(name, &bytes("bsp").unwrap(), bytes("r3m").ok().as_deref())
                .unwrap();
        bsp.LoadExtBsp_FromBytes(name, &bytes("ebp").unwrap())
            .unwrap();
        Some(bsp)
    }

    /// Do the two moves cross in plan?
    fn crosses(a: [f32; 3], b: [f32; 3], p: [f32; 3], q: [f32; 3], slack: f32) -> bool {
        let d = [q[0] - p[0], q[2] - p[2]];
        let e = [b[0] - a[0], b[2] - a[2]];
        let den = e[0] * d[1] - e[1] * d[0];
        if den.abs() < 1e-6 {
            return false;
        }
        let t = ((p[0] - a[0]) * d[1] - (p[2] - a[2]) * d[0]) / den;
        let u = ((p[0] - a[0]) * e[1] - (p[2] - a[2]) * e[0]) / den;
        (-slack..=1.0 + slack).contains(&t) && (-slack..=1.0 + slack).contains(&u)
    }

    #[test]
    fn other_maps_and_unknown_walls_stay_as_they_are() {
        let mut empty = CBsp::default();
        assert_eq!(apply("neutralB", &mut empty), 0);
        assert_eq!(apply("resources", &mut empty), 0);
        assert!(empty.mCFLineId.is_empty());
    }

    #[test]
    fn crag_mine_gate_ends_are_flat_and_the_outline_stays_closed() {
        let Some(before) = load("resources") else {
            return;
        };
        let mut after = before.clone();
        assert_eq!(apply("resources", &mut after), CRAG_MINE.len());
        assert_eq!(after.mCFLeaf.len(), before.mCFLeaf.len());
        assert_eq!(after.mCFLine.len(), before.mCFLine.len());

        let old_lines: Vec<_> = CRAG_MINE
            .iter()
            .flat_map(|e| [e.tip, e.sides[0], e.sides[1]])
            .collect();
        let ends = |bsp: &CBsp, id: u16| {
            let l = bsp.mCFLine[usize::from(id)];
            (
                bsp.mCFVertex[usize::from(l.start_v)],
                bsp.mCFVertex[usize::from(l.end_v)],
            )
        };
        let (mut tested, mut opened, mut held) = (0, 0, 0);
        let mut seed = 7u32;
        let mut rnd = |span: f32| {
            seed = seed.wrapping_mul(1_664_525).wrapping_add(1_013_904_223);
            ((seed >> 8) as f32 / 16_777_216.0 - 0.5) * span
        };
        for end in &CRAG_MINE {
            let (s, _) = ends(&before, end.tip);
            let height = before.mCFLine[usize::from(end.tip)].height;
            for _ in 0..3_000 {
                let y = s[1] + height * 0.5 + rnd(height * 0.6);
                let p = [s[0] + rnd(120.0), y, s[2] + rnd(120.0)];
                let q = [p[0] + rnd(80.0), y + rnd(4.0), p[2] + rnd(80.0)];
                let (was, is) = (before.CanYouGoThere(p, q), after.CanYouGoThere(p, q));
                let near_old = old_lines.iter().any(|&id| {
                    let (a, b) = ends(&before, id);
                    crosses(a, b, p, q, 0.02)
                });
                let near_new = CRAG_MINE.iter().any(|e| {
                    let (a, b) = ends(&after, e.tip);
                    crosses(a, b, p, q, 0.02)
                });
                tested += 1;
                // A move that touches neither an old nor a new line gets the same answer.
                if !near_old && !near_new {
                    assert_eq!(was, is, "changed away from the edit: {p:?} -> {q:?}");
                }
                opened += usize::from(!was && is);
                held += usize::from(near_new && !is);
            }
            // Straight through the new line, both of its sides, along its length and height: never open both ways.
            let (a, b) = ends(&after, end.tip);
            let len = ((b[0] - a[0]).powi(2) + (b[2] - a[2]).powi(2)).sqrt();
            let n = [(b[2] - a[2]) / len * 6.0, -(b[0] - a[0]) / len * 6.0];
            for i in 1..40 {
                for h in 1..20 {
                    let t = i as f32 / 40.0;
                    let m = [
                        a[0] + (b[0] - a[0]) * t,
                        a[1] + (b[1] - a[1]) * t + height * h as f32 / 20.0 - 16.0,
                        a[2] + (b[2] - a[2]) * t,
                    ];
                    let (p, q) = (
                        [m[0] + n[0], m[1], m[2] + n[1]],
                        [m[0] - n[0], m[1], m[2] - n[1]],
                    );
                    let hit = |from, to| after.GetPathCrossPoint(from, to, 0, 0).is_some();
                    assert!(hit(p, q) || hit(q, p), "open at {m:?}, line {}", end.tip);
                }
            }
        }
        println!("moves {tested}, opened {opened}, held by a new line {held}");
        assert!(opened > 500 && held > 500);
    }

    #[test]
    fn crag_mine_bridge_plug_floor_prevents_fallthrough() {
        let mut bsp = CBsp {
            m_bLoaded: true,
            ..Default::default()
        };
        // Synthetic 2-node tree so GetNextYposForServer runs the real leaf/floor-patch path.
        bsp.mNode.push(crate::bsp::_BSP_NODE::default());
        bsp.mNode.push(crate::bsp::_BSP_NODE::default());
        let _ = apply("resources", &mut bsp);
        assert_eq!(bsp.extra_floors.len(), 1);
        assert_eq!(bsp.extra_floors[0].name, "SectorRMPlug");
        // Standing on the bridge plug snaps to its height.
        let snapped = bsp.GetNextYposForServer([-280.0, -1579.0, 4240.0], [-280.0, -1584.0, 4240.0]);
        assert_eq!(snapped, Some(-1582.0));
        // Outside the bridge plug AABB returns None on the empty synthetic BSP.
        assert_eq!(
            bsp.GetNextYposForServer([0.0, -1579.0, 0.0], [0.0, -1584.0, 0.0]),
            None
        );
    }

    /// Every step of ten units is allowed both ways and has a floor without a jump.
    #[test]
    fn crag_mine_gates_and_bridge_can_be_walked() {
        let Some(mut bsp) = load("resources") else {
            return;
        };
        apply("resources", &mut bsp);
        let (from, to) = CRAG_MINE_BRIDGE_WALK;
        for (name, from, to) in CRAG_MINE_GATE_WALKS.into_iter().chain([("bridge", from, to)]) {
            let mut at = from;
            at[1] = bsp.floor_near(from).unwrap_or_else(|| panic!("{name}: no floor at the start"));
            assert!((at[1] - from[1]).abs() < 30.0, "{name}: floor {} at {from:?}", at[1]);
            let steps = ((to[0] - from[0]).hypot(to[2] - from[2]) / 10.0).ceil();
            for i in 1..=steps as i32 {
                let t = i as f32 / steps;
                let mut next = [from[0] + (to[0] - from[0]) * t, at[1], from[2] + (to[2] - from[2]) * t];
                next[1] = bsp
                    .GetNextYposForServer(at, next)
                    .unwrap_or_else(|| panic!("{name}: no floor at {next:?}"));
                assert!(bsp.CanYouGoThere(at, next), "{name}: {at:?} -> {next:?}");
                assert!(bsp.CanYouGoThere(next, at), "{name}: {next:?} -> {at:?}");
                at = next;
            }
            assert!((at[1] - to[1]).abs() < 30.0, "{name}: ends at {at:?}");
        }
    }
}
