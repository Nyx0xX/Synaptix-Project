//! Monsters with a guard (`CMonsterHierarchy`, `.c:152849-153165`): the parent calls its children
//! again and again, they stay near it and vanish with it.

use crate::monster_ai::AggroKey;
use crate::{CMainThread, ClientGateCommand};

/// `GetRandPosVirtualDum(.., 100, ..)`.
const CHILD_RANGE: u32 = 100;
/// `Command_ChildMonDestroy(5000)`.
const ORPHAN_MS: u64 = 5000;

impl CMainThread {
    /// The living parent of a monster.
    pub(crate) fn parent_of(&self, m: u16) -> Option<u16> {
        let parent = self.monsters[usize::from(m)].m_Parent?;
        self.alive(parent).map(|p| p.index)
    }

    /// The living children of one kind.
    fn children_of(&self, m: u16, kind: usize) -> Vec<u16> {
        let list = self.monsters[usize::from(m)].m_Children.get(kind);
        let living = |c: &AggroKey| self.alive(*c).map(|u| u.index);
        list.into_iter().flatten().filter_map(living).collect()
    }

    /// `HierarcyHelpCast` (`.c:153900` area): the children, or the parent and the other children,
    /// join the hunt.
    pub(crate) fn call_family(&mut self, m: u16, out: &mut Vec<ClientGateCommand>) {
        let parent = self.parent_of(m);
        let head = parent.unwrap_or(m);
        if self.monsters[usize::from(head)].m_Children.is_empty() {
            return;
        }
        let mut family: Vec<u16> = (0..3).flat_map(|k| self.children_of(head, k)).collect();
        family.extend(parent);
        for other in family.into_iter().filter(|o| *o != m) {
            self.monster_asked(other, m, out);
        }
    }

    /// `OnChildRegenLoop` (`.c:152920`): fills the missing places.
    pub(crate) fn tick_family(&mut self, m: u16, out: &mut Vec<ClientGateCommand>) {
        let now = self.now_ms() as i64;
        let mob = &self.monsters[usize::from(m)];
        let kind = mob.m_Kind.clone();
        if kind.children.is_empty()
            || mob.m_Parent.is_some()
            || now - mob.m_i64ChildMs <= i64::from(kind.row.m_nGuardRecallTimeMS)
        {
            return;
        }
        let (map, layer, pos) = (mob.m_wMapIndex, mob.m_wMapLayer, mob.m_fCurPos);
        let me = self.mob_key(m);
        self.monsters[usize::from(m)].m_i64ChildMs = now;
        for (k, (record, count)) in kind.children.iter().enumerate() {
            let mut living: Vec<AggroKey> =
                self.children_of(m, k).into_iter().map(|c| self.mob_key(c)).collect();
            for _ in living.len()..*count as usize {
                let at = self.rand_pos_in_range(map, pos, CHILD_RANGE);
                let child = self.spawn_on_layer(map, layer, *record, at, None, None, out);
                let Some(child) = child else { break };
                let mob = &mut self.monsters[usize::from(child)];
                mob.m_Parent = Some(me);
                living.push((me.0, child, mob.m_dwObjSerial));
            }
            let list = &mut self.monsters[usize::from(m)].m_Children;
            list.resize_with(kind.children.len(), Vec::new);
            list[k] = living;
        }
    }

    /// `PopChildMon`: it hunts on without its parent.
    pub(crate) fn leave_parent(&mut self, m: u16) {
        let me = self.mob_key(m);
        if let Some(parent) = self.parent_of(m) {
            for kind in &mut self.monsters[usize::from(parent)].m_Children {
                kind.retain(|c| *c != me);
            }
        }
        self.monsters[usize::from(m)].m_Parent = None;
    }

    /// `OnChildMonsterDestroy` (`.c:153010`).
    pub(crate) fn family_ends(&mut self, m: u16) {
        if self.monsters[usize::from(m)].m_Parent.is_some() {
            self.leave_parent(m);
        }
        let children = std::mem::take(&mut self.monsters[usize::from(m)].m_Children);
        for (_, index, serial) in children.into_iter().flatten() {
            let child = &self.monsters[usize::from(index)];
            if child.m_bLive && child.m_dwObjSerial == serial {
                self.dismiss_monster(index, ORPHAN_MS);
            }
        }
    }

    /// `Command_ChildMonDestroy`.
    pub(crate) fn dismiss_monster(&mut self, m: u16, after_ms: u64) {
        self.monsters[usize::from(m)].m_u64VanishMs = Some(self.now_ms() + after_ms);
    }
}
