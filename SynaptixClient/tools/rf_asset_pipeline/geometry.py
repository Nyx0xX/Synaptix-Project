"""BSP fan and seam operations, independent of material and sector assignment."""
from __future__ import annotations

import math
from typing import Sequence

Vec3 = tuple[float, float, float]
Tri = tuple[int, int, int]


def cross(a: Vec3, b: Vec3, c: Vec3) -> Vec3:
    x, y, z = b[0]-a[0], b[1]-a[1], b[2]-a[2]
    i, j, k = c[0]-a[0], c[1]-a[1], c[2]-a[2]
    return y*k-z*j, z*i-x*k, x*j-y*i


def dot(a: Vec3, b: Vec3) -> float:
    return a[0]*b[0] + a[1]*b[1] + a[2]*b[2]


def _compatible(before: Vec3, after: Vec3) -> bool:
    # A weld is a seam correction, not a decimator. Reject folds and large
    # local changes in area or plane even if the world-space distance is small.
    a, b = dot(before, before), dot(after, after)
    return a/16 <= b <= a*16 and dot(before, after) >= .95*math.sqrt(a*b)


def protect_fans(bsp, vid_to_uid, uid_to_cid, remap, members, centers, points) -> int:
    """Undo only unsafe static welds, atomically for every use of a cluster.

    Input/output coordinates here are RF. Keep just the source triangles touched
    by a proposed weld; a rollback can also change another proposed weld's fan.
    """
    candidates = {cid for cid, pts in enumerate(members) if remap[cid] == cid and len(pts) > 1}
    if not candidates:
        return 0
    cluster = [remap[cid] for cid in uid_to_cid]
    affected = {vi for vi, uid in vid_to_uid.items() if cluster[uid] in candidates}
    touched = []
    for mg in bsp.mat_groups:
        if mg.object_id != 0:
            continue
        for fi in bsp.face_ids[mg.face_start_id:mg.face_start_id+mg.face_num]:
            if not 0 <= fi < len(bsp.faces):
                continue
            face = bsp.faces[fi]
            start = face.v_start_id
            ids = bsp.vertex_ids[start:start+face.v_num]
            if len(ids) != face.v_num or affected.isdisjoint(ids):
                continue
            if any(i not in vid_to_uid for i in ids):
                continue
            uids = [vid_to_uid[i] for i in ids]
            for j in range(2, len(ids)):
                touched.append((uids[0], uids[j-1], uids[j]))

    rejected = set()
    while True:
        count = len(rejected)
        for u, v, w in touched:
            a, b, c = cluster[u], cluster[v], cluster[w]
            if a not in candidates and b not in candidates and c not in candidates:
                continue
            before = cross(points[u], points[v], points[w])
            after = cross(centers[a] if a in candidates else points[u],
                          centers[b] if b in candidates else points[v],
                          centers[c] if c in candidates else points[w])
            if not _compatible(before, after):
                for cid in (a, b, c):
                    if cid in candidates:
                        candidates.remove(cid)
                        rejected.add(cid)
        if len(rejected) == count:
            break
    if not rejected:
        return 0
    # Keep the first original point at its old index; allocate new IDs for
    # the rest. Exact UV/color duplicates still map to a single position.
    used = set()
    undone = 0
    for uid, cid in enumerate(cluster):
        if cid not in rejected:
            continue
        if cid in used:
            uid_to_cid[uid] = len(centers)
            remap.append(len(centers))
            centers.append(points[uid])
            undone += 1
        else:
            used.add(cid)
            centers[cid] = points[uid]
    return undone


def fan_geometry(raw: Sequence[Vec3], pos: Sequence[Vec3], scale: float):
    """Use the original fan diagonal. Return normal, exceptional indices, counts.

    The writer reverses indices after the Z reflection. Test orientation against
    RF before rounding; float32 can collapse or invert very thin triangles.
    Keep the usual fan implicit to avoid an index list per face.
    """
    sx = sy = sz = 0.0
    best = None
    best_area = 0.0
    skipped = corrected = 0
    indices = None
    for k in range(2, len(pos)):
        x, y, z = cross(raw[0], raw[k-1], raw[k])
        target = (x, y, -z) if scale > 0 else (-x, -y, z)
        n = cross(pos[0], pos[k], pos[k-1])
        area = dot(n, n)
        invalid = not area or not dot(target, target)
        reverse = dot(n, target) < 0
        if indices is None and (invalid or reverse):
            indices = [(0, j-1, j) for j in range(2, k)]
        if invalid:
            skipped += 1
            continue
        if reverse:
            corrected += 1
            n = (-n[0], -n[1], -n[2])
        if indices is not None:
            indices.append((0, k, k-1) if reverse else (0, k-1, k))
        sx += n[0]
        sy += n[1]
        sz += n[2]
        if area > best_area:
            best_area, best = area, n
    if best is None:
        return None, [], skipped, corrected
    length = math.sqrt(sx*sx + sy*sy + sz*sz)
    if not length:
        sx, sy, sz = best
        length = math.sqrt(best_area)
    return (sx/length, sy/length, sz/length), indices, skipped, corrected


def split_boundary(corners, positions, edge_splits):
    """Subdivide the owning triangle, not the whole polygon's fan.

    A split on 0->1 or last->0 cannot be emitted by a fan rooted at 0:
    that leaves the long edge in place and emits a zero-area or folded ear.
    Keep the corner ring ordered for angle weighting. All interpolants are
    relative to the two *original* corners, including on multi-split edges.
    """
    n = len(corners)
    triangles = [(0, i-1, i) for i in range(2, n)]
    ring = []
    pool = list(corners)
    pts = [positions[(0, c[0])] for c in corners]
    seen = {c[0] for c in corners}
    for i, left in enumerate(corners):
        ring.append(i)
        right = corners[(i+1) % n]
        a, b = i, (i+1) % n
        for t, cid in edge_splits.get(i, ()):
            if cid in seen:
                continue
            for j, tri in enumerate(triangles):
                if a in tri and b in tri:
                    break
            else:
                continue
            c = next(q for q in tri if q != a and q != b)
            p = positions[(0, cid)]
            old = cross(pts[a], pts[b], pts[c])
            u = cross(pts[a], p, pts[c])
            v = cross(p, pts[b], pts[c])
            # Keep the projected orientation on both sides; do not stitch a
            # point from a nearby parallel layer across a skinny triangle.
            if any(dot(old, q) <= .95*math.sqrt(dot(old, old)*dot(q, q)) for q in (u, v)):
                continue
            seen.add(cid)
            m = len(pool)
            ring.append(m)
            pts.append(p)
            pool.append((cid, *(tuple(x+(y-x)*t for x, y in zip(l, r))
                                for l, r in zip(left[1:], right[1:]))))
            triangles[j] = (a, m, c)
            triangles.append((m, b, c))
            a = m
    remap = {old: new for new, old in enumerate(ring)}
    return [pool[i] for i in ring], [(remap[a], remap[b], remap[c]) for a,b,c in triangles]


def normal_groups(incident, cosine):
    """One angle-weighted result per crease group, independent of draw surface.

    Per-corner filtering gives different averages for A and B if C is inside
    B's cone but outside A's. Require complete-link compatibility instead of
    allowing a chain of gentle slopes to smooth through a hard corner.
    """
    weights = {}
    for n, w in incident:
        weights[n] = weights.get(n, 0.) + w
    if len(weights) == 1:
        n = next(iter(weights))
        return {n: n}

    # Process closest directions first so a marginally compatible neighbour
    # can't separate two nearly coplanar faces just by appearing earlier in
    # material order. Bound the pair buffer for unusually high valences.
    directions = sorted(weights)
    groups = []
    if len(directions) <= 32:
        pairs = []
        for i, n in enumerate(directions):
            for m in directions[:i]:
                score = dot(n, m)
                if score > cosine:
                    pairs.append((score, n, m))
        if len(pairs) == len(directions)*(len(directions)-1)//2:
            groups = [directions]
        else:
            owner = {n: {n} for n in directions}
            for _, n, m in sorted(pairs, reverse=True):
                a, b = owner[n], owner[m]
                if a is b or not all(dot(x, y) > cosine for x in a for y in b):
                    continue
                a.update(b)
                for other in b:
                    owner[other] = a
            groups = [g for n, g in owner.items() if n == min(g)]
    else:
        for n in directions:
            for group in groups:
                if all(dot(n, other) > cosine for other in group):
                    group.add(n)
                    break
            else:
                groups.append({n})
    result = {}
    for normals in groups:
        x = y = z = 0.
        for n in sorted(normals):
            w = weights[n]
            x += n[0]*w
            y += n[1]*w
            z += n[2]*w
        length = math.sqrt(x*x+y*y+z*z)
        unit = (x/length,y/length,z/length) if length > 1e-10 else None
        for n in normals:
            result[n] = unit or n
    return result
