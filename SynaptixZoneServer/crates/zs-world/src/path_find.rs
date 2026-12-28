//! Way around the walls for monsters: `CBsp::GetPathFind` (`.c:583509`), `CBsp::GetPath`
//! (`.c:583108`) and `CPathFinder` (`.c:582456`).

#![allow(non_snake_case)]

use crate::bsp::CBsp;

/// `mPathFinder` keeps this many tries (`mFindPathCnt < 0xA`).
const MAX_PATHS: usize = 10;
/// It looks this far ahead in one go (`.c:583540`).
const LOOK_AHEAD: f32 = 200.0;
/// Distance to a corner (`GetFaceFrontPoint`) and to a wall (`sub_140451470`).
const CORNER_GAP: f32 = 2.0;

/// What a straight line meets (`CBsp::GetPathCrossPoint`, `.c:582596-582903`).
#[derive(Debug, Clone, Copy, PartialEq)]
pub struct PathCross {
    /// 0 nothing, 1 an obstacle, 2 the end of the wall that is followed, 3 the inside of a wall.
    pub code: u8,
    /// Two units before the wall and, as in the original, 16 above the floor.
    pub pos: [f32; 3],
    /// `mColFaceId`.
    pub line: Option<usize>,
}

/// `_PATH_NODE`.
#[derive(Debug, Clone, Default)]
struct PathNode {
    length: f32,
    points: Vec<[f32; 3]>,
    /// `-1` walks to the start of the lines, `1` to their ends.
    direction: i32,
    front: usize,
    back: usize,
    found: bool,
}

struct PathFinder<'a> {
    bsp: &'a CBsp,
    start: [f32; 3],
    max_depth: usize,
    nodes: Vec<PathNode>,
    at: usize,
    stack: Vec<PathNode>,
}

fn dist(a: [f32; 3], b: [f32; 3]) -> f32 {
    ((a[0] - b[0]).powi(2) + (a[1] - b[1]).powi(2) + (a[2] - b[2]).powi(2)).sqrt()
}

impl PathFinder<'_> {
    fn node(&mut self) -> &mut PathNode {
        &mut self.nodes[self.at]
    }

    /// `CPathFinder::AddPath`.
    fn add(&mut self, point: [f32; 3]) -> bool {
        let (start, most) = (self.start, self.max_depth);
        let node = self.node();
        if node.points.len() + 1 >= most {
            return false;
        }
        node.length += dist(point, node.points.last().copied().unwrap_or(start));
        node.points.push(point);
        true
    }

    fn cross(&self, from: [f32; 3], to: [f32; 3]) -> PathCross {
        let node = &self.nodes[self.at];
        self.bsp.path_cross(from, to, node.front, node.back)
    }

    /// `GetFaceFrontPoint`: beside a corner, at the height of the walker.
    fn corner(&self, vertex: u16, y: f32) -> [f32; 3] {
        let v = usize::from(vertex);
        let p = self.bsp.mCFVertex.get(v).copied().unwrap_or_default();
        let n = self.bsp.mCFVNormal.get(v).copied().unwrap_or_default();
        [p[0] + n[0] * CORNER_GAP, y, p[2] + n[2] * CORNER_GAP]
    }

    /// `IsExistSelfPoint`: this corner is already on the path.
    fn has_corner(&self, line: usize) -> bool {
        let node = &self.nodes[self.at];
        let Some(l) = self.bsp.mCFLine.get(line) else { return false };
        let vertex = if node.direction == -1 { l.start_v } else { l.end_v };
        let Some(v) = self.bsp.mCFVertex.get(usize::from(vertex)) else { return false };
        node.points.iter().any(|p| (0..3).all(|i| (p[i] - v[i]).abs() < CORNER_GAP))
    }

    /// Follows `line` in `direction`: remembers it with its neighbour and gives the next corner.
    fn follow(&mut self, line: usize, direction: i32, y: f32) -> [f32; 3] {
        let l = self.bsp.mCFLine.get(line).copied().unwrap_or_default();
        let node = self.node();
        node.direction = direction;
        if direction == -1 {
            (node.front, node.back) = (line, usize::from(l.back));
            self.corner(l.start_v, y)
        } else {
            (node.front, node.back) = (usize::from(l.front), line);
            self.corner(l.end_v, y)
        }
    }

    /// One wall further: another wall may stand before the corner (`.c:583176-583205`).
    fn next_corner(&mut self, from: [f32; 3], line: usize, direction: i32, y: f32) -> [f32; 3] {
        let corner = self.follow(line, direction, y);
        let hit = self.cross(from, corner);
        match hit.line {
            Some(wall) if hit.code != 0 => {
                self.add(hit.pos);
                self.follow(wall, direction, y)
            }
            _ => corner,
        }
    }

    /// `CBsp::GetPath`.
    fn walk(&mut self, from: [f32; 3], to: [f32; 3]) {
        if self.at >= MAX_PATHS || self.nodes[self.at].points.len() + 1 >= self.max_depth {
            return;
        }
        let hit = self.cross(from, to);
        let code = match hit.line {
            Some(line) if hit.code == 1 && self.has_corner(line) => 2,
            None if hit.code == 1 => return,
            _ => hit.code,
        };
        let y = from[1];
        match (code, hit.line) {
            (0, _) => {
                if self.add(to) {
                    self.node().found = true;
                }
            }
            (1, Some(line)) => {
                self.add(hit.pos);
                self.stack.push(self.nodes[self.at].clone());
                let corner = self.next_corner(hit.pos, line, -1, y);
                self.add(corner);
                self.walk(corner, to);

                // The same wall the other way round.
                self.at += 1;
                let Some(saved) = self.stack.pop() else { return };
                if self.at >= MAX_PATHS {
                    self.at -= 1;
                    return;
                }
                self.nodes[self.at] = saved;
                let corner = self.next_corner(hit.pos, line, 1, y);
                self.add(corner);
                self.walk(corner, to);
            }
            (2, _) => {
                let node = &self.nodes[self.at];
                let direction = if node.direction == -1 { -1 } else { 1 };
                let line = if direction == -1 { node.back } else { node.front };
                let corner = self.next_corner(from, line, direction, y);
                self.add(corner);
                self.walk(corner, to);
            }
            _ => {
                if self.add(hit.pos) {
                    self.node().found = true;
                }
            }
        }
    }
}

impl CBsp {
    /// Native: `CBsp::GetFinalPath` (`.c:583296`): leaves out the corners that are not needed.
    fn final_path(&self, points: &[[f32; 3]], start: [f32; 3]) -> Vec<[f32; 3]> {
        let free = |a, b| self.path_cross(a, b, 0, 0).code == 0;
        let last = points.len().saturating_sub(1);
        let mut keep = vec![last];
        let mut i = last;
        loop {
            i = i.saturating_sub(1);
            if i == 0 {
                if last > 0 {
                    keep.push(0);
                }
                break;
            }
            keep.push(i);
            if free(start, points[i]) {
                break;
            }
            // The earliest point with a free line, but never the first one.
            if let Some(j) = (1..i.saturating_sub(1)).find(|&j| free(points[j], points[i])) {
                keep.push(j);
                i = j + 1;
            }
        }
        keep.iter().rev().filter_map(|&k| points.get(k).copied()).collect()
    }

    /// Native: `CBsp::GetPathFind`. `Ok`: a way was found (`true` result), `Err`: the point where
    /// the straight line ends.
    pub fn GetPathFind(
        &self,
        from: [f32; 3],
        to: [f32; 3],
        max_depth: usize,
    ) -> Result<Vec<[f32; 3]>, [f32; 3]> {
        let (dx, dz) = (to[0] - from[0], to[2] - from[2]);
        let far = dx.hypot(dz);
        let limited = far > LOOK_AHEAD;
        let goal = [to[0] - 0.5, from[1] - 0.5, to[2] - 0.5];
        let aim = if limited {
            [from[0] + dx / far * LOOK_AHEAD, from[1], from[2] + dz / far * LOOK_AHEAD]
        } else {
            goal
        };
        let mut finder = PathFinder {
            bsp: self,
            start: from,
            max_depth,
            nodes: vec![PathNode::default(); MAX_PATHS],
            at: 0,
            stack: Vec::new(),
        };
        finder.walk(from, aim);
        let best = finder.nodes[..=finder.at]
            .iter()
            .filter(|n| n.found)
            .min_by(|a, b| a.length.total_cmp(&b.length));
        let Some(best) = best else {
            let hit = self.path_cross(from, aim, 0, 0);
            return Err(if hit.code == 0 { aim } else { hit.pos });
        };
        let mut path = self.final_path(&best.points, from);
        if limited && path.len() == 1 && path[0] == aim {
            path.push(goal);
        }
        Ok(path)
    }
}

#[cfg(test)]
mod tests {
    use super::*;
    use crate::bsp::{_BSP_LEAF, _BSP_NODE, _TOOL_COL_LEAF, _TOOL_COL_LINE};

    /// A box of four walls from (-10, -40) to (10, 40), seen from outside.
    fn box_map() -> CBsp {
        let line = |start_v, end_v, front, back| _TOOL_COL_LINE {
            attr: 0,
            start_v,
            end_v,
            height: 60.0,
            front,
            back,
        };
        let mut bsp = CBsp {
            m_bLoaded: true,
            bb_min: [-500; 3],
            bb_max: [500; 3],
            mCNNormal: vec![[0.0, 1.0, 0.0]],
            mNode: vec![
                _BSP_NODE::default(),
                _BSP_NODE {
                    f_normal_id: 0,
                    d: -10_000.0,
                    front: -2,
                    back: -1,
                    bb_min: [-500; 3],
                    bb_max: [500; 3],
                },
            ],
            mLeaf: vec![_BSP_LEAF::default(); 2],
            mCFVertex: vec![
                [0.0; 3],
                [-10.0, 0.0, -40.0],
                [-10.0, 0.0, 40.0],
                [10.0, 0.0, 40.0],
                [10.0, 0.0, -40.0],
            ],
            // `front` is the line at the end, `back` the one at the start.
            mCFLine: vec![
                _TOOL_COL_LINE::default(),
                line(1, 2, 2, 4),
                line(2, 3, 3, 1),
                line(3, 4, 4, 2),
                line(4, 1, 1, 3),
            ],
            mCFLineId: vec![1, 2, 3, 4],
            mCFLeaf: vec![_TOOL_COL_LEAF { start_id: 0, line_num: 4 }; 2],
            ..Default::default()
        };
        bsp.SetCFNormal();
        if bsp.mCFNormal[1][0] > 0.0 {
            // Turn the walls around so that they face outwards.
            for l in bsp.mCFLine.iter_mut().skip(1) {
                std::mem::swap(&mut l.start_v, &mut l.end_v);
                std::mem::swap(&mut l.front, &mut l.back);
            }
            bsp.SetCFNormal();
        }
        bsp.m_bLoadedEbp = true;
        bsp
    }

    #[test]
    fn a_monster_walks_around_a_box() {
        let bsp = box_map();
        let (from, to) = ([-60.0, 0.0, 5.0], [60.0, 0.0, 5.0]);
        assert_eq!(bsp.mCFVNormal.len(), bsp.mCFVertex.len());
        let hit = bsp.path_cross(from, to, 0, 0);
        assert_eq!(hit.code, 1, "in and out again: an obstacle");
        assert!((hit.pos[0] + 12.0).abs() < 0.01, "stops two units before it: {:?}", hit.pos);

        let path = bsp.GetPathFind(from, to, 16).expect("there is a way");
        assert!(path.len() >= 2, "{path:?}");
        let mut at = from;
        for p in &path {
            let (a, b) = ([at[0], 0.0, at[2]], [p[0], 0.0, p[2]]);
            assert_eq!(bsp.path_cross(a, b, 0, 0).code, 0, "{a:?} -> {b:?} of {path:?}");
            at = *p;
        }
        assert!((at[0] - 59.5).abs() < 0.01 && (at[2] - 4.5).abs() < 0.01);
    }

    #[test]
    fn a_free_line_is_one_step_and_a_target_in_the_box_ends_at_the_wall() {
        let bsp = box_map();
        let path = bsp.GetPathFind([-60.0, 0.0, 0.0], [-30.0, 0.0, 0.0], 16).unwrap();
        assert_eq!(path, vec![[-30.5, -0.5, -0.5]]);
        // More than 200 away: a first part, then the target.
        let path = bsp.GetPathFind([-60.0, 0.0, 0.0], [-360.0, 0.0, 0.0], 16).unwrap();
        assert_eq!(path.len(), 2);
        assert_eq!(path[0], [-260.0, 0.0, 0.0]);
        let path = bsp.GetPathFind([-60.0, 0.0, 0.0], [0.0, 0.0, 0.0], 16).unwrap();
        assert!((path[0][0] + 12.0).abs() < 0.1, "{path:?}");
    }
}
