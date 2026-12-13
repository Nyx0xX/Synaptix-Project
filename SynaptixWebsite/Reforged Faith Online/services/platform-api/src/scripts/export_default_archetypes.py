#!/usr/bin/env python3
"""
Export 5 lightweight, skinned, animated RF Online Default Character archetypes
(BELFEMALE, BELMALE, CORFEMALE, CORMALE, ACCRETIA) directly from read-only
RFO_AoP_415/Client/Character/Player/ (.RFS, .msh, .RFT, .bn, .ANI) into
glTF 2.0 binary (.glb) files with EXT_texture_webp textures, 1.744m height,
forward +Z root orientation, exact SkeletalPose.cpp D3D skinning, and
60 FPS Shoemake Squad + 0.26s C1 cosine loop-blended animations.
"""

from __future__ import annotations

import io
import json
import os
import struct
from pathlib import Path
from typing import Any

import numpy as np
from PIL import Image

CLIENT_PLAYER_ROOT = Path(r"D:\Coding Zone\Synaptix_Project\RFO_AoP_415\Client\Character\Player")
OUT_DIR = Path(
    r"D:\Coding Zone\Synaptix_Project\SynaptixWebsite\Reforged Faith Online\applications\web-platform\public\models\archetypes"
)

TARGET_HEIGHT_M = 1.744
MAX_TEX_PX = 512
WEBP_QUALITY = 82
TICKS_PER_SEC = 4800.0
FRAME_TICKS = 160              # 30 FPS native RF tick step (4800 / 160 = 30 Hz)
LOOP_SUBFRAME_TICKS = 80       # 60 FPS upsampled step (4800 / 80 = 60 Hz)
LOOP_BLEND_WINDOW_SEC = 0.26   # 0.26s C1 cosine loop tail cross-blend window

# RF Online .RFT 128-byte DDS header XOR key (from RFShared.unlock_dds)
DDS_UNLOCK_KEY = struct.unpack(
    "<32I",
    bytes([
        0x2E, 0x80, 0x4D, 0x76, 0x2E, 0xF8, 0xD1, 0xF0, 0xBD, 0x3F, 0x86, 0x81, 0x58, 0x2C, 0x3F, 0x3F,
        0x2E, 0x2E, 0x67, 0x6F, 0x3F, 0x40, 0x3F, 0x78, 0x3C, 0x3F, 0xF1, 0xC0, 0xA5, 0xF6, 0x3B, 0x9F,
        0xC1, 0x20, 0x3F, 0xD7, 0xC8, 0xC1, 0xE9, 0x85, 0x86, 0xBD, 0xEF, 0x56, 0x3F, 0xA1, 0xFB, 0x2E,
        0x87, 0x86, 0x61, 0x4C, 0x21, 0x3B, 0x4E, 0xB4, 0x78, 0x57, 0xAE, 0x97, 0x3F, 0x2E, 0x4A, 0x2E,
        0x3F, 0x4C, 0x2E, 0x44, 0xCD, 0xC5, 0x5F, 0xE8, 0xE9, 0xEC, 0xEB, 0xBD, 0xBE, 0xBB, 0xF7, 0x6C,
        0x2E, 0xF2, 0xE4, 0x2E, 0x3F, 0x3F, 0x97, 0x9F, 0x9D, 0xB3, 0x21, 0xB9, 0x76, 0x65, 0x54, 0x3F,
        0xE6, 0xF6, 0xC6, 0xF0, 0x79, 0xDB, 0xE2, 0xB2, 0x4B, 0x2E, 0x2E, 0xEB, 0xD3, 0xD3, 0xCA, 0xAB,
        0xEA, 0xC7, 0xED, 0x9C, 0xC7, 0xD9, 0xD0, 0x65, 0x48, 0xB4, 0xFA, 0x35, 0x2E, 0x2E, 0x6A, 0x9B,
    ]),
)

ARCHETYPES = [
    {
        "out_name": "BELFEMALE",
        "code": "BF",
        "prefix": "BELFEMALE",
        "bn": "BelFemale.bn",
    },
    {
        "out_name": "BELMALE",
        "code": "BM",
        "prefix": "BELMALE",
        "bn": "BelMale.bn",
    },
    {
        "out_name": "CORFEMALE",
        "code": "CF",
        "prefix": "CORFEMALE",
        "bn": "CorFemale.bn",
    },
    {
        "out_name": "CORMALE",
        "code": "CM",
        "prefix": "CORMALE",
        "bn": "CorMale.bn",
    },
    {
        "out_name": "ACCRETIA",
        "code": "AA",
        "prefix": "ACCRETIA",
        "bn": "Accretia.bn",
    },
]


# ---------------------------------------------------------------------------
# Coordinate conversion & Quaternion / Squad Math (Exact SkeletalPose Parity)
# J(x, y, z) = (-x, z, y), det(J) = +1
# ---------------------------------------------------------------------------

J_3X3 = np.array(
    [
        [-1.0, 0.0, 0.0],
        [0.0, 0.0, 1.0],
        [0.0, 1.0, 0.0],
    ],
    dtype=np.float64,
)
J_4X4 = np.eye(4, dtype=np.float64)
J_4X4[:3, :3] = J_3X3


def max_vec_to_gltf(v: tuple[float, float, float] | np.ndarray) -> np.ndarray:
    return np.array([-float(v[0]), float(v[2]), float(v[1])], dtype=np.float32)


def max_mat4_to_gltf(m_col_major_16: tuple[float, ...]) -> np.ndarray:
    m_max = np.array(m_col_major_16, dtype=np.float64).reshape(4, 4).T
    return (J_4X4 @ m_max @ J_4X4.T).astype(np.float64)


def orthonormalize_mat4(m: np.ndarray) -> np.ndarray:
    """Ensure rigid-body 4x4 matrix has det=+1 rotation for glTF rest skeleton nodes."""
    out = m.copy()
    r = out[:3, :3].copy()
    if np.linalg.det(r) < 0.0:
        r[:, 2] *= -1.0
    u, _, vt = np.linalg.svd(r)
    r_clean = u @ vt
    if np.linalg.det(r_clean) < 0.0:
        u[:, -1] *= -1.0
        r_clean = u @ vt
    out[:3, :3] = r_clean
    out[3, :] = [0.0, 0.0, 0.0, 1.0]
    return out


def mat3_to_quat_xyzw(m: np.ndarray) -> list[float]:
    r = m[:3, :3].copy()
    if np.linalg.det(r) < 0.0:
        r[:, 2] *= -1.0
    u, _, vt = np.linalg.svd(r)
    rc = u @ vt
    if np.linalg.det(rc) < 0.0:
        u[:, -1] *= -1.0
        rc = u @ vt

    tr = float(rc[0, 0] + rc[1, 1] + rc[2, 2])
    if tr > 0.0:
        s = 2.0 * np.sqrt(tr + 1.0)
        w = 0.25 * s
        x = (rc[2, 1] - rc[1, 2]) / s
        y = (rc[0, 2] - rc[2, 0]) / s
        z = (rc[1, 0] - rc[0, 1]) / s
    elif rc[0, 0] > rc[1, 1] and rc[0, 0] > rc[2, 2]:
        s = 2.0 * np.sqrt(max(1e-12, 1.0 + rc[0, 0] - rc[1, 1] - rc[2, 2]))
        w = (rc[2, 1] - rc[1, 2]) / s
        x = 0.25 * s
        y = (rc[0, 1] + rc[1, 0]) / s
        z = (rc[0, 2] + rc[2, 0]) / s
    elif rc[1, 1] > rc[2, 2]:
        s = 2.0 * np.sqrt(max(1e-12, 1.0 + rc[1, 1] - rc[0, 0] - rc[2, 2]))
        w = (rc[0, 2] - rc[2, 0]) / s
        x = (rc[0, 1] + rc[1, 0]) / s
        y = 0.25 * s
        z = (rc[1, 2] + rc[2, 1]) / s
    else:
        s = 2.0 * np.sqrt(max(1e-12, 1.0 + rc[2, 2] - rc[0, 0] - rc[1, 1]))
        w = (rc[1, 0] - rc[0, 1]) / s
        x = (rc[0, 2] + rc[2, 0]) / s
        y = (rc[1, 2] + rc[2, 1]) / s
        z = 0.25 * s

    q = np.array([x, y, z, w], dtype=np.float64)
    n = np.linalg.norm(q)
    if n > 1e-12:
        q /= n
    return [float(q[0]), float(q[1]), float(q[2]), float(q[3])]


def slerp_quat(qa: list[float], qb: list[float], alpha: float) -> list[float]:
    a = np.array(qa, dtype=np.float64)
    b = np.array(qb, dtype=np.float64)
    dot = float(np.dot(a, b))
    if dot < 0.0:
        b = -b
        dot = -dot
    if dot > 0.9995:
        out = a + (b - a) * alpha
    else:
        theta = np.arccos(np.clip(dot, -1.0, 1.0))
        st = np.sin(theta)
        out = (np.sin((1.0 - alpha) * theta) / st) * a + (np.sin(alpha * theta) / st) * b
    n = np.linalg.norm(out)
    if n > 1e-12:
        out /= n
    return [float(out[0]), float(out[1]), float(out[2]), float(out[3])]


def quat_normalize_arr(q: np.ndarray) -> np.ndarray:
    n = float(np.linalg.norm(q))
    if n > 1e-12:
        return q / n
    return np.array([0.0, 0.0, 0.0, 1.0], dtype=np.float64)


def quat_conj_arr(q: np.ndarray) -> np.ndarray:
    return np.array([-q[0], -q[1], -q[2], q[3]], dtype=np.float64)


def quat_mul_arr(a: np.ndarray, b: np.ndarray) -> np.ndarray:
    ax, ay, az, aw = float(a[0]), float(a[1]), float(a[2]), float(a[3])
    bx, by, bz, bw = float(b[0]), float(b[1]), float(b[2]), float(b[3])
    return np.array(
        [
            aw * bx + ax * bw + ay * bz - az * by,
            aw * by - ax * bz + ay * bw + az * bx,
            aw * bz + ax * by - ay * bx + az * bw,
            aw * bw - ax * bx - ay * by - az * bz,
        ],
        dtype=np.float64,
    )


def quat_log_arr(q: np.ndarray) -> np.ndarray:
    qn = quat_normalize_arr(q)
    if qn[3] < 0.0:
        qn = -qn
    v = qn[:3]
    vn = float(np.linalg.norm(v))
    if vn < 1e-10:
        return np.zeros(4, dtype=np.float64)
    theta = float(np.arctan2(vn, np.clip(qn[3], -1.0, 1.0)))
    scale = theta / vn
    return np.array([v[0] * scale, v[1] * scale, v[2] * scale, 0.0], dtype=np.float64)


def quat_exp_arr(q: np.ndarray) -> np.ndarray:
    v = q[:3]
    theta = float(np.linalg.norm(v))
    if theta < 1e-10:
        return quat_normalize_arr(np.array([v[0], v[1], v[2], 1.0], dtype=np.float64))
    s = float(np.sin(theta)) / theta
    c = float(np.cos(theta))
    return quat_normalize_arr(np.array([v[0] * s, v[1] * s, v[2] * s, c], dtype=np.float64))


def slerp_arr(qa: np.ndarray, qb: np.ndarray, alpha: float) -> np.ndarray:
    a = quat_normalize_arr(qa)
    b = quat_normalize_arr(qb)
    dot = float(np.dot(a, b))
    if dot < 0.0:
        b = -b
        dot = -dot
    if dot > 0.9999:
        out = a + (b - a) * alpha
    else:
        theta = float(np.arccos(np.clip(dot, -1.0, 1.0)))
        st = float(np.sin(theta))
        out = (np.sin((1.0 - alpha) * theta) / st) * a + (np.sin(alpha * theta) / st) * b
    return quat_normalize_arr(out)


def align_quat_hemisphere(quats: np.ndarray) -> np.ndarray:
    """Ensure every consecutive quaternion pair satisfies dot >= 0 (shortest arc, no sign flips)."""
    out = np.array(quats, dtype=np.float64, copy=True)
    if len(out) == 0:
        return out
    out[0] = quat_normalize_arr(out[0])
    for i in range(1, len(out)):
        out[i] = quat_normalize_arr(out[i])
        if float(np.dot(out[i - 1], out[i])) < 0.0:
            out[i] = -out[i]
    return out


def squad_inner_quadrangle(q_prev: np.ndarray, q_curr: np.ndarray, q_next: np.ndarray) -> np.ndarray:
    """Compute Shoemake Squad inner control quaternion s_i for C1 spherical cubic interpolation."""
    qc = quat_normalize_arr(q_curr)
    qp = quat_normalize_arr(q_prev)
    qn = quat_normalize_arr(q_next)
    if float(np.dot(qc, qp)) < 0.0:
        qp = -qp
    if float(np.dot(qc, qn)) < 0.0:
        qn = -qn
    inv_c = quat_conj_arr(qc)
    log_next = quat_log_arr(quat_mul_arr(inv_c, qn))
    log_prev = quat_log_arr(quat_mul_arr(inv_c, qp))
    return quat_normalize_arr(quat_mul_arr(qc, quat_exp_arr(-0.25 * (log_next + log_prev))))


def squad_eval(q0: np.ndarray, q1: np.ndarray, s0: np.ndarray, s1: np.ndarray, t: float) -> np.ndarray:
    """Evaluate Shoemake Squad(q0, q1, s0, s1, t) with hemisphere-aligned control points."""
    a0 = quat_normalize_arr(q0)
    a1 = quat_normalize_arr(q1)
    c0 = quat_normalize_arr(s0)
    c1 = quat_normalize_arr(s1)
    if float(np.dot(a0, a1)) < 0.0:
        a1 = -a1
        c1 = -c1
    if float(np.dot(a0, c0)) < 0.0:
        c0 = -c0
    if float(np.dot(a1, c1)) < 0.0:
        c1 = -c1
    slerp_q = slerp_arr(a0, a1, t)
    slerp_s = slerp_arr(c0, c1, t)
    return slerp_arr(slerp_q, slerp_s, 2.0 * t * (1.0 - t))


def upsample_loop_quats_60fps(
    quats_30: list[list[float]],
    blend_window_sec: float = LOOP_BLEND_WINDOW_SEC,
) -> np.ndarray:
    """
    Apply C1 cosine loop tail cross-blend (0.26s window, hemisphere-aligned dot >= 0) and
    periodic Shoemake Squad spherical cubic upsampling from 30 FPS (160 ticks) to 60 FPS (80 ticks).
    """
    arr = align_quat_hemisphere(np.array(quats_30, dtype=np.float64))
    n = len(arr)
    if n < 2:
        return arr

    k_win = min(max(2, int(round(blend_window_sec * (TICKS_PER_SEC / FRAME_TICKS)))), max(2, n // 5))
    q_prev = arr[n - 2]
    q_last = arr[n - 1]
    if float(np.dot(q_prev, q_last)) > 0.96:
        q_step = quat_mul_arr(quat_conj_arr(q_prev), q_last)
        q_extrap = quat_normalize_arr(quat_mul_arr(q_last, q_step))
    else:
        q_extrap = q_last.copy()

    q0_ref = arr[0].copy()
    if float(np.dot(q_extrap, q0_ref)) < 0.0:
        q0_ref = -q0_ref
    q_delta = quat_normalize_arr(quat_mul_arr(q0_ref, quat_conj_arr(q_extrap)))
    q_ident = np.array([0.0, 0.0, 0.0, 1.0], dtype=np.float64)

    for i in range(k_win):
        u = (i + 1) / (k_win + 1)
        w = 0.5 - 0.5 * float(np.cos(np.pi * u))
        idx = n - k_win + i
        q_corr = slerp_arr(q_ident, q_delta, w)
        arr[idx] = quat_normalize_arr(quat_mul_arr(q_corr, arr[idx]))

    arr = align_quat_hemisphere(arr)

    inner = [
        squad_inner_quadrangle(arr[(i - 1) % n], arr[i], arr[(i + 1) % n])
        for i in range(n)
    ]

    out = np.empty((2 * n + 1, 4), dtype=np.float64)
    for i in range(n):
        j = (i + 1) % n
        out[2 * i] = arr[i]
        out[2 * i + 1] = squad_eval(arr[i], arr[j], inner[i], inner[j], 0.5)
    out[2 * n] = arr[0]
    return align_quat_hemisphere(out)


def blend_loop_quats_30fps(
    quats_30: list[list[float]],
    blend_window_sec: float = LOOP_BLEND_WINDOW_SEC,
) -> np.ndarray:
    """
    Apply C1 cosine loop tail cross-blend (0.26s window, hemisphere-aligned dot >= 0)
    on a native 30 FPS (160 ticks) track and append the exact closing loop keyframe.
    """
    arr = align_quat_hemisphere(np.array(quats_30, dtype=np.float64))
    n = len(arr)
    if n < 2:
        return arr

    k_win = min(max(2, int(round(blend_window_sec * (TICKS_PER_SEC / FRAME_TICKS)))), max(2, n // 5))
    q_prev = arr[n - 2]
    q_last = arr[n - 1]
    if float(np.dot(q_prev, q_last)) > 0.96:
        q_step = quat_mul_arr(quat_conj_arr(q_prev), q_last)
        q_extrap = quat_normalize_arr(quat_mul_arr(q_last, q_step))
    else:
        q_extrap = q_last.copy()

    q0_ref = arr[0].copy()
    if float(np.dot(q_extrap, q0_ref)) < 0.0:
        q0_ref = -q0_ref
    q_delta = quat_normalize_arr(quat_mul_arr(q0_ref, quat_conj_arr(q_extrap)))
    q_ident = np.array([0.0, 0.0, 0.0, 1.0], dtype=np.float64)

    for i in range(k_win):
        u = (i + 1) / (k_win + 1)
        w = 0.5 - 0.5 * float(np.cos(np.pi * u))
        idx = n - k_win + i
        q_corr = slerp_arr(q_ident, q_delta, w)
        arr[idx] = quat_normalize_arr(quat_mul_arr(q_corr, arr[idx]))

    out = np.empty((n + 1, 4), dtype=np.float64)
    out[:n] = arr
    out[n] = arr[0]
    return align_quat_hemisphere(out)


def blend_loop_vecs_30fps(
    vecs_30: list[list[float]],
    blend_window_sec: float = LOOP_BLEND_WINDOW_SEC,
) -> np.ndarray:
    """
    Apply matching C1 cosine loop tail cross-blend (0.26s window) on a 30 FPS VEC3 track
    and append the exact closing loop keyframe.
    """
    arr = np.array(vecs_30, dtype=np.float64, copy=True)
    n = len(arr)
    if n < 2:
        return arr

    k_win = min(max(2, int(round(blend_window_sec * (TICKS_PER_SEC / FRAME_TICKS)))), max(2, n // 5))
    v_extrap = 2.0 * arr[n - 1] - arr[n - 2]
    v_delta = arr[0] - v_extrap
    for i in range(k_win):
        u = (i + 1) / (k_win + 1)
        w = 0.5 - 0.5 * float(np.cos(np.pi * u))
        idx = n - k_win + i
        arr[idx] = arr[idx] + w * v_delta

    out = np.empty((n + 1, 3), dtype=np.float64)
    out[:n] = arr
    out[n] = arr[0]
    return out


def upsample_loop_vecs_60fps(
    vecs_30: list[list[float]],
    blend_window_sec: float = LOOP_BLEND_WINDOW_SEC,
) -> np.ndarray:
    """
    Apply matching C1 cosine loop tail cross-blend (0.26s window) and periodic Catmull-Rom cubic
    upsampling from 30 FPS (160 ticks) to 60 FPS (80 ticks) for VEC3 translation tracks.
    """
    arr = np.array(vecs_30, dtype=np.float64, copy=True)
    n = len(arr)
    if n < 2:
        return arr

    k_win = min(max(2, int(round(blend_window_sec * (TICKS_PER_SEC / FRAME_TICKS)))), max(2, n // 5))
    v_extrap = 2.0 * arr[n - 1] - arr[n - 2]
    v_delta = arr[0] - v_extrap
    for i in range(k_win):
        u = (i + 1) / (k_win + 1)
        w = 0.5 - 0.5 * float(np.cos(np.pi * u))
        idx = n - k_win + i
        arr[idx] = arr[idx] + w * v_delta

    out = np.empty((2 * n + 1, 3), dtype=np.float64)
    for i in range(n):
        p0 = arr[(i - 1) % n]
        p1 = arr[i]
        p2 = arr[(i + 1) % n]
        p3 = arr[(i + 2) % n]
        out[2 * i] = p1
        out[2 * i + 1] = (-p0 + 9.0 * p1 + 9.0 * p2 - p3) / 16.0
    out[2 * n] = arr[0]
    return out


# ---------------------------------------------------------------------------
# RFS / RFT / BN / MSH / ANI readers (Exact SkeletalPose.cpp Parity)
# ---------------------------------------------------------------------------

def read_rfs_toc(rfs_path: Path) -> dict[str, tuple[int, int]]:
    toc: dict[str, tuple[int, int]] = {}
    with open(rfs_path, "rb") as f:
        count = struct.unpack("<I", f.read(4))[0]
        for _ in range(count):
            rec = f.read(64)
            name = rec[:56].split(b"\x00")[0].decode("euc-kr", "ignore")
            off, sz = struct.unpack("<II", rec[56:64])
            toc[name.lower()] = (off, sz)
    return toc


def read_rfs_bytes(rfs_path: Path, toc: dict[str, tuple[int, int]], entry_name: str) -> bytes | None:
    hit = toc.get(entry_name.lower())
    if hit is None:
        return None
    off, sz = hit
    with open(rfs_path, "rb") as f:
        f.seek(off)
        return f.read(sz)


def decode_rft_to_webp(raw: bytes, max_px: int = MAX_TEX_PX, quality: int = WEBP_QUALITY) -> bytes:
    if len(raw) < 128:
        raise ValueError("RFT too small for DDS header")
    dds_idx = raw.find(b"DDS ")
    if 0 <= dds_idx <= 64:
        dds_bytes = raw[dds_idx:]
    else:
        hdr = list(struct.unpack("<32I", raw[:128]))
        for i in range(32):
            hdr[i] ^= DDS_UNLOCK_KEY[i]
        dds_bytes = struct.pack("<32I", *hdr) + raw[128:]
        if dds_bytes[:4] != b"DDS ":
            raise ValueError("Failed to unlock RFT DDS header")
    img = Image.open(io.BytesIO(dds_bytes))
    if img.mode not in ("RGB", "RGBA"):
        img = img.convert("RGBA")
    if max(img.size) > max_px:
        img.thumbnail((max_px, max_px), Image.Resampling.LANCZOS)
    buf = io.BytesIO()
    img.save(buf, format="WEBP", quality=quality, method=6)
    return buf.getvalue()


def d3d_rot_quat(x: float, y: float, z: float, w: float) -> np.ndarray:
    """Exact row-vector D3D rotation matrix from SkeletalPose.cpp."""
    xx, yy, zz = x * x, y * y, z * z
    xy, xz, yz = x * y, x * z, y * z
    wx, wy, wz = w * x, w * y, w * z
    m = np.eye(4, dtype=np.float64)
    m[0, 0] = 1.0 - 2.0 * (yy + zz)
    m[0, 1] = 2.0 * (xy + wz)
    m[0, 2] = 2.0 * (xz - wy)
    m[1, 0] = 2.0 * (xy - wz)
    m[1, 1] = 1.0 - 2.0 * (xx + zz)
    m[1, 2] = 2.0 * (yz + wx)
    m[2, 0] = 2.0 * (xz + wy)
    m[2, 1] = 2.0 * (yz - wx)
    m[2, 2] = 1.0 - 2.0 * (xx + yy)
    return m


def parse_bn_d3d(bn_path: Path) -> list[dict[str, Any]]:
    """Parse raw D3D row-vector .bn matrices preserving mirrored negative-determinant bones."""
    bones: list[dict[str, Any]] = []
    with open(bn_path, "rb") as f:
        bcount = struct.unpack("<H", f.read(2))[0]
        for _ in range(bcount):
            bname = f.read(100).split(b"\x00")[0].decode("euc-kr", "ignore")
            pname = f.read(100).split(b"\x00")[0].decode("euc-kr", "ignore")
            wm = np.array(struct.unpack("<16f", f.read(64)), dtype=np.float64).reshape(4, 4)
            lm = np.array(struct.unpack("<16f", f.read(64)), dtype=np.float64).reshape(4, 4)
            f.seek(64, 1)  # parent inverse matrix
            sv, sf, su = struct.unpack("<3H", f.read(6))
            f.seek(204 + 24 + 67 + sv * 28 + 4 + sf * 88 + (100 + 40 * su if su > 0 else 0), 1)
            bones.append(
                {
                    "name": bname,
                    "parent": pname,
                    "wm": wm,
                    "lm": lm,
                    "inv_wm": np.linalg.inv(wm),
                }
            )
    by_name = {b["name"].lower(): i for i, b in enumerate(bones)}
    for b in bones:
        p = b["parent"]
        b["parent_idx"] = by_name[p.lower()] if (p != "NULL" and p.lower() in by_name) else -1
    return bones


def parse_ani_tracks(ani_bytes: bytes) -> tuple[dict[str, dict[str, Any]], int]:
    """Parse RF .ANI tracks including scale tracks and strip 3dsMax tick=0 bind-pose sentinel."""
    bio = io.BytesIO(ani_bytes)
    tcnt = struct.unpack("<H", bio.read(2))[0] & 0xFF
    tracks: dict[str, dict[str, Any]] = {}
    max_tick = 0
    for _ in range(tcnt):
        name = bio.read(100).split(b"\x00")[0].decode("euc-kr", "ignore")
        _bg, mt = struct.unpack("<HH", bio.read(4))
        max_tick = max(max_tick, mt)
        bio.seek(36, 1)
        rc = struct.unpack("<H", bio.read(2))[0]
        rots_raw = [struct.unpack("<4fI", bio.read(20)) for _ in range(rc)]
        pc = struct.unpack("<H", bio.read(2))[0]
        poss_raw = [struct.unpack("<3fI", bio.read(16)) for _ in range(pc)]
        sc = struct.unpack("<H", bio.read(2))[0]
        scs_raw = [struct.unpack("<3fI", bio.read(16)) for _ in range(sc)]
        uc = struct.unpack("<H", bio.read(2))[0]
        bio.seek(uc * 8, 1)

        # Strip 3dsMax tick=0 bind-pose sentinel when real keyframes start at tick >= 160
        if len(rots_raw) > 1 and rots_raw[0][4] == 0 and rots_raw[1][4] >= FRAME_TICKS:
            rots_raw = rots_raw[1:]
        if len(poss_raw) > 1 and poss_raw[0][3] == 0 and poss_raw[1][3] >= FRAME_TICKS:
            poss_raw = poss_raw[1:]
        if len(scs_raw) > 1 and scs_raw[0][3] == 0 and scs_raw[1][3] >= FRAME_TICKS:
            scs_raw = scs_raw[1:]

        for r in rots_raw:
            max_tick = max(max_tick, int(r[4]))
        for p in poss_raw:
            max_tick = max(max_tick, int(p[3]))
        for s in scs_raw:
            max_tick = max(max_tick, int(s[3]))

        key = name.lower()
        if key not in tracks:
            tracks[key] = {
                "rots_d3d": [(int(r[4]), [float(r[0]), float(r[1]), float(r[2]), float(r[3])]) for r in rots_raw],
                "poss_d3d": [(int(p[3]), [float(p[0]), float(p[1]), float(p[2])]) for p in poss_raw],
                "scs_d3d": [(int(s[3]), [float(s[0]), float(s[1]), float(s[2])]) for s in scs_raw],
            }
    return tracks, max_tick


def sample_quat_keys(keys: list[tuple[int, list[float]]], tick: float) -> list[float]:
    if len(keys) == 1 or tick <= keys[0][0]:
        q = np.array(keys[0][1], dtype=np.float64)
        n = np.linalg.norm(q)
        return [float(x) for x in (q / n if n > 1e-12 else [0, 0, 0, 1])]
    if tick >= keys[-1][0]:
        q = np.array(keys[-1][1], dtype=np.float64)
        n = np.linalg.norm(q)
        return [float(x) for x in (q / n if n > 1e-12 else [0, 0, 0, 1])]
    for i in range(len(keys) - 1):
        t0, q0 = keys[i]
        t1, q1 = keys[i + 1]
        if t0 <= tick <= t1:
            alpha = (tick - t0) / max(1e-6, float(t1 - t0))
            return slerp_quat(q0, q1, alpha)
    return keys[-1][1]


def sample_vec_keys(keys: list[tuple[int, list[float]]], tick: float) -> list[float]:
    if len(keys) == 1 or tick <= keys[0][0]:
        return list(keys[0][1])
    if tick >= keys[-1][0]:
        return list(keys[-1][1])
    for i in range(len(keys) - 1):
        t0, v0 = keys[i]
        t1, v1 = keys[i + 1]
        if t0 <= tick <= t1:
            alpha = (tick - t0) / max(1e-6, float(t1 - t0))
            return [v0[k] + (v1[k] - v0[k]) * alpha for k in range(3)]
    return list(keys[-1][1])


def eval_d3d_pose_at_tick(
    bn_bones: list[dict[str, Any]],
    tracks: dict[str, dict[str, Any]],
    tk: float,
) -> list[np.ndarray]:
    """Evaluate exact D3D world matrices preserving mirrored negative-determinant bones and scale tracks."""
    d3d_worlds: list[np.ndarray | None] = [None] * len(bn_bones)

    def eval_w(bi: int) -> np.ndarray:
        if d3d_worlds[bi] is not None:
            return d3d_worlds[bi]  # type: ignore[return-value]
        b = bn_bones[bi]
        loc = b["lm"].copy()
        tr = tracks.get(b["name"].lower())
        if tr:
            if tr["rots_d3d"]:
                rk = sample_quat_keys(tr["rots_d3d"], tk)
                rot_m = d3d_rot_quat(rk[0], rk[1], rk[2], -rk[3])
                loc[:3, :3] = rot_m[:3, :3]
            if tr["scs_d3d"]:
                sk = sample_vec_keys(tr["scs_d3d"], tk)
                loc[0, :3] *= sk[0]
                loc[1, :3] *= sk[1]
                loc[2, :3] *= sk[2]
            elif tr["rots_d3d"] and np.linalg.det(b["lm"][:3, :3]) < 0.0:
                loc[0, :3] *= -1.0
                loc[1, :3] *= -1.0
                loc[2, :3] *= -1.0
            if tr["poss_d3d"]:
                pk = sample_vec_keys(tr["poss_d3d"], tk)
                loc[3, :3] = pk
        wm = (loc @ eval_w(b["parent_idx"])) if b["parent_idx"] >= 0 else loc
        d3d_worlds[bi] = wm
        return wm

    return [eval_w(bi) for bi in range(len(bn_bones))]


def parse_msh(msh_bytes: bytes, bone_name_to_idx: dict[str, int]) -> list[dict[str, Any]]:
    bio = io.BytesIO(msh_bytes)
    if msh_bytes[:6] == b"MESH08":
        raise ValueError("Unexpected MESH08 format in default archetype")
    obj_count = struct.unpack("<H", bio.read(2))[0]
    sub_objects: list[dict[str, Any]] = []

    for _ in range(obj_count):
        oname = bio.read(100).split(b"\x00")[0].decode("euc-kr", "ignore")
        pname = bio.read(100).split(b"\x00")[0].decode("euc-kr", "ignore")
        wmat = max_mat4_to_gltf(struct.unpack("<16f", bio.read(64)))
        bio.seek(128, 1)
        vc, tc, wc = struct.unpack("<3H", bio.read(6))
        tex_path = bio.read(100).split(b"\x00")[0].decode("euc-kr", "ignore")
        bio.seek(100, 1)  # effect_path
        bio.seek(12 + 12 + 12 + 8, 1)
        wmodel = struct.unpack("<I", bio.read(4))[0]
        bio.seek(12 + 4 + 31, 1)

        base_verts = []
        for _ in range(vc):
            vx, vy, vz = struct.unpack("<3f", bio.read(12))
            bio.seek(4, 1)
            bio.seek(12, 1)  # base vertex normal (we use per-corner triangle normals)
            p_gltf = max_vec_to_gltf((vx, vy, vz))
            p_world = (wmat[:3, :3] @ p_gltf.astype(np.float64)) + wmat[:3, 3]
            base_verts.append(p_world.astype(np.float32))

        tris = []
        for _ in range(tc):
            i0, i1, i2 = struct.unpack("<3I", bio.read(12))
            n0 = max_vec_to_gltf(struct.unpack("<3f", bio.read(12)))
            n1 = max_vec_to_gltf(struct.unpack("<3f", bio.read(12)))
            n2 = max_vec_to_gltf(struct.unpack("<3f", bio.read(12)))
            u0, v0, _ = struct.unpack("<3f", bio.read(12))
            u1, v1, _ = struct.unpack("<3f", bio.read(12))
            u2, v2, _ = struct.unpack("<3f", bio.read(12))
            bio.seek(4, 1)
            r3 = wmat[:3, :3]
            nn = []
            for n in (n0, n1, n2):
                nw = r3 @ n.astype(np.float64)
                nl = np.linalg.norm(nw)
                nn.append((nw / nl if nl > 1e-8 else np.array([0.0, 1.0, 0.0])).astype(np.float32))
            # RF .msh UV v-axis: glTF top-left vs DirectX/3dsMax
            tris.append(((i0, i1, i2), nn, [(u0, 1.0 - v0), (u1, 1.0 - v1), (u2, 1.0 - v2)]))

        vert_weights: dict[int, tuple[list[int], list[float]]] = {}
        if wmodel == 1:
            bamt = struct.unpack("<I", bio.read(4))[0]
            bnames = [bio.read(100).split(b"\x00")[0].decode("euc-kr", "ignore") for _ in range(bamt)]
            for _ in range(wc):
                vi, _cnt, b0, b1, b2, b3 = struct.unpack("<II4i", bio.read(24))
                ws = struct.unpack("<4f", bio.read(16))
                j_list, w_list = [], []
                for bi, wv in zip((b0, b1, b2, b3), ws):
                    if bi != -1 and wv > 1e-6 and bi < len(bnames) and bnames[bi].lower() in bone_name_to_idx:
                        j_list.append(bone_name_to_idx[bnames[bi].lower()])
                        w_list.append(float(wv))
                while len(j_list) < 4:
                    j_list.append(0)
                    w_list.append(0.0)
                s = sum(w_list)
                if s > 1e-6:
                    w_list = [x / s for x in w_list]
                else:
                    w_list = [1.0, 0.0, 0.0, 0.0]
                vert_weights[vi] = (j_list[:4], w_list[:4])
        else:
            for _ in range(wc):
                vi, _cnt = struct.unpack("<II", bio.read(8))
                bnames = [bio.read(100).split(b"\x00")[0].decode("euc-kr", "ignore") for _ in range(4)]
                ws = struct.unpack("<4f", bio.read(16))
                j_list, w_list = [], []
                for bn, wv in zip(bnames, ws):
                    if bn != "NULL" and wv > 1e-6 and bn.lower() in bone_name_to_idx:
                        j_list.append(bone_name_to_idx[bn.lower()])
                        w_list.append(float(wv))
                while len(j_list) < 4:
                    j_list.append(0)
                    w_list.append(0.0)
                s = sum(w_list)
                w_list = [x / s for x in w_list] if s > 1e-6 else [1.0, 0.0, 0.0, 0.0]
                vert_weights[vi] = (j_list[:4], w_list[:4])

        if vc == 0 or tc == 0:
            continue

        # Rigid bone attachment fallback when wc == 0
        fallback_joint = bone_name_to_idx.get(pname.lower(), 0) if wc == 0 else 0

        sub_objects.append(
            {
                "name": oname,
                "tex_name": os.path.basename(tex_path) if tex_path else "",
                "base_verts": base_verts,
                "tris": tris,
                "vert_weights": vert_weights,
                "fallback_joint": fallback_joint,
            }
        )
    return sub_objects


# ---------------------------------------------------------------------------
# glTF 2.0 binary (.glb) builder
# ---------------------------------------------------------------------------

class GlbBuilder:
    def __init__(self) -> None:
        self.bin = bytearray()
        self.buffer_views: list[dict[str, Any]] = []
        self.accessors: list[dict[str, Any]] = []
        self.images: list[dict[str, Any]] = []
        self.textures: list[dict[str, Any]] = []
        self.materials: list[dict[str, Any]] = []
        self.samplers: list[dict[str, Any]] = [
            {"magFilter": 9729, "minFilter": 9987, "wrapS": 10497, "wrapT": 10497}
        ]
        self.meshes: list[dict[str, Any]] = []
        self.nodes: list[dict[str, Any]] = []
        self.skins: list[dict[str, Any]] = []
        self.animations: list[dict[str, Any]] = []

    def _pad4(self) -> None:
        rem = len(self.bin) % 4
        if rem:
            self.bin.extend(b"\x00" * (4 - rem))

    def add_buffer_view(self, data: bytes, target: int | None = None) -> int:
        self._pad4()
        offset = len(self.bin)
        self.bin.extend(data)
        bv: dict[str, Any] = {"buffer": 0, "byteOffset": offset, "byteLength": len(data)}
        if target is not None:
            bv["target"] = target
        idx = len(self.buffer_views)
        self.buffer_views.append(bv)
        return idx

    def add_accessor(
        self,
        arr: np.ndarray,
        acc_type: str,
        comp_type: int,
        target: int | None = None,
        min_max: bool = False,
    ) -> int:
        bv_idx = self.add_buffer_view(arr.tobytes(), target=target)
        acc: dict[str, Any] = {
            "bufferView": bv_idx,
            "componentType": comp_type,
            "count": int(arr.shape[0]),
            "type": acc_type,
        }
        if min_max and arr.shape[0] > 0:
            if arr.ndim == 1:
                acc["min"] = [float(arr.min())]
                acc["max"] = [float(arr.max())]
            else:
                acc["min"] = [float(x) for x in arr.min(axis=0)]
                acc["max"] = [float(x) for x in arr.max(axis=0)]
        idx = len(self.accessors)
        self.accessors.append(acc)
        return idx

    def add_webp_material(self, name: str, webp_bytes: bytes) -> int:
        bv_idx = self.add_buffer_view(webp_bytes)
        img_idx = len(self.images)
        self.images.append({"bufferView": bv_idx, "mimeType": "image/webp", "name": name})
        tex_idx = len(self.textures)
        self.textures.append(
            {"sampler": 0, "extensions": {"EXT_texture_webp": {"source": img_idx}}}
        )
        mat_idx = len(self.materials)
        self.materials.append(
            {
                "name": name,
                "pbrMetallicRoughness": {
                    "baseColorTexture": {"index": tex_idx},
                    "metallicFactor": 0.05,
                    "roughnessFactor": 0.85,
                },
                "doubleSided": True,
            }
        )
        return mat_idx

    def build_glb(self, scene_nodes: list[int]) -> bytes:
        gltf: dict[str, Any] = {
            "asset": {"version": "2.0", "generator": "Synaptix-RFO-DefaultArchetypeExporter"},
            "extensionsUsed": ["EXT_texture_webp"],
            "extensionsRequired": ["EXT_texture_webp"],
            "scene": 0,
            "scenes": [{"nodes": scene_nodes}],
            "nodes": self.nodes,
            "meshes": self.meshes,
            "skins": self.skins,
            "animations": self.animations,
            "materials": self.materials,
            "textures": self.textures,
            "images": self.images,
            "samplers": self.samplers,
            "accessors": self.accessors,
            "bufferViews": self.buffer_views,
            "buffers": [{"byteLength": len(self.bin)}],
        }
        json_bytes = json.dumps(gltf, separators=(",", ":")).encode("utf-8")
        while len(json_bytes) % 4 != 0:
            json_bytes += b" "
        self._pad4()
        total_len = 12 + 8 + len(json_bytes) + 8 + len(self.bin)
        out = bytearray()
        out.extend(struct.pack("<3I", 0x46546C67, 2, total_len))
        out.extend(struct.pack("<2I", len(json_bytes), 0x4E4F534A))
        out.extend(json_bytes)
        out.extend(struct.pack("<2I", len(self.bin), 0x004E4942))
        out.extend(self.bin)
        return bytes(out)


def build_part_geometry(sub_objects: list[dict[str, Any]], mat_map: dict[str, int]) -> list[dict[str, Any]]:
    """Group sub_objects by material and deduplicate vertices for compact GLB."""
    by_mat: dict[int, list[dict[str, Any]]] = {}
    for so in sub_objects:
        m_idx = mat_map.get(so["tex_name"].lower(), -1)
        by_mat.setdefault(m_idx, []).append(so)

    primitives_data: list[dict[str, Any]] = []
    for m_idx, group in by_mat.items():
        pos_list: list[tuple[float, float, float]] = []
        nrm_list: list[tuple[float, float, float]] = []
        uv_list: list[tuple[float, float]] = []
        jnt_list: list[tuple[int, int, int, int]] = []
        wgt_list: list[tuple[float, float, float, float]] = []
        indices: list[int] = []
        dedup: dict[tuple[Any, ...], int] = {}

        for so in group:
            bv = so["base_verts"]
            vw = so["vert_weights"]
            fj = so["fallback_joint"]
            for (i0, i1, i2), norms, uvs in so["tris"]:
                for vi, nrm, uv in zip((i0, i1, i2), norms, uvs):
                    p = bv[vi]
                    j, w = vw.get(vi, ([fj, 0, 0, 0], [1.0, 0.0, 0.0, 0.0]))
                    key = (
                        round(float(p[0]), 5), round(float(p[1]), 5), round(float(p[2]), 5),
                        round(float(nrm[0]), 4), round(float(nrm[1]), 4), round(float(nrm[2]), 4),
                        round(float(uv[0]), 4), round(float(uv[1]), 4),
                        tuple(j),
                        tuple(round(float(x), 4) for x in w),
                    )
                    idx = dedup.get(key)
                    if idx is None:
                        idx = len(pos_list)
                        dedup[key] = idx
                        pos_list.append((float(p[0]), float(p[1]), float(p[2])))
                        nrm_list.append((float(nrm[0]), float(nrm[1]), float(nrm[2])))
                        uv_list.append((float(uv[0]), float(uv[1])))
                        jnt_list.append(tuple(j))
                        wgt_list.append(tuple(w))
                    indices.append(idx)

        primitives_data.append(
            {
                "mat_idx": m_idx,
                "pos": np.array(pos_list, dtype=np.float32),
                "nrm": np.array(nrm_list, dtype=np.float32),
                "uv": np.array(uv_list, dtype=np.float32),
                "jnt": np.array(jnt_list, dtype=np.uint8),
                "wgt": np.array(wgt_list, dtype=np.float32),
                "idx": np.array(indices, dtype=np.uint16),
            }
        )
    return primitives_data


def bake_skeletal_loop_clip(
    glb: GlbBuilder,
    bn_bones: list[dict[str, Any]],
    w_glb_rest: list[np.ndarray],
    norm_scale: float,
    y_shift: float,
    ani_bytes: bytes,
    clip_name: str,
    upsample_60fps: bool | None = None,
) -> int:
    """
    Bake a looping RF .ANI clip using exact SkeletalPose.cpp D3D skinning
    (preserving negative-determinant mirrored bones & scale tracks), Bip01 root horizontal lock +
    dz_base height anchor, and C1 cosine loop tail cross-blend (60 FPS Squad for short clips,
    native 30 FPS SLERP-ready for long lobby clips).
    Returns keyframe count.
    """
    tracks, max_tick = parse_ani_tracks(ani_bytes)
    start_tick = FRAME_TICKS
    end_tick = max(start_tick + FRAME_TICKS, max_tick)
    frame_ticks = list(range(start_tick, end_tick + 1, FRAME_TICKS))
    if len(frame_ticks) < 2:
        frame_ticks = [start_tick, start_tick + FRAME_TICKS]

    use_60 = (len(frame_ticks) <= 120) if upsample_60fps is None else upsample_60fps

    bn_by_lower = {b["name"].lower(): i for i, b in enumerate(bn_bones)}
    bip01_idx = bn_by_lower.get("bip01")
    bip01_bind_d3d = bn_bones[bip01_idx]["wm"][3, :3].copy() if bip01_idx is not None else None
    bip01_frame0_d3d: np.ndarray | None = None

    # Normalization transform N_mat from raw glTF units -> normalized meters (1.744m, grounded at y=0)
    n_mat = np.eye(4, dtype=np.float64)
    n_mat[0, 0] = norm_scale
    n_mat[1, 1] = norm_scale
    n_mat[2, 2] = norm_scale
    n_mat[1, 3] = y_shift
    inv_n_mat = np.linalg.inv(n_mat)

    num_bones = len(bn_bones)
    per_bone_trs: list[tuple[list[list[float]], list[list[float]]]] = [([], []) for _ in range(num_bones)]

    for tk in frame_ticks:
        d3d_worlds = eval_d3d_pose_at_tick(bn_bones, tracks, float(tk))

        if bip01_idx is not None and bip01_bind_d3d is not None:
            b0_w = d3d_worlds[bip01_idx]
            if bip01_frame0_d3d is None:
                bip01_frame0_d3d = b0_w[3, :3].copy()
            dx = float(b0_w[3, 0] - bip01_bind_d3d[0])
            dy = float(b0_w[3, 1] - bip01_bind_d3d[1])
            dz_base = float(bip01_frame0_d3d[2] - bip01_bind_d3d[2])
            for dw in d3d_worlds:
                dw[3, 0] -= dx
                dw[3, 1] -= dy
                dw[3, 2] -= dz_base

        # Exact proper-rotation glTF world matrices in normalized meter space:
        # W_anim_norm(t) = (N_mat @ J @ (inv_wm @ dw).T @ J.T @ inv(N_mat)) @ W_glb_rest_norm
        glb_anim_w: list[np.ndarray] = []
        for bi in range(num_bones):
            skin_d3d = bn_bones[bi]["inv_wm"] @ d3d_worlds[bi]
            skin_gltf = J_4X4 @ skin_d3d.T @ J_4X4.T
            skin_norm = n_mat @ skin_gltf @ inv_n_mat
            glb_anim_w.append(skin_norm @ w_glb_rest[bi])

        for bi in range(num_bones):
            p_idx = bn_bones[bi]["parent_idx"]
            loc = (np.linalg.inv(glb_anim_w[p_idx]) @ glb_anim_w[bi]) if p_idx >= 0 else glb_anim_w[bi]
            t_vec = [float(loc[0, 3]), float(loc[1, 3]), float(loc[2, 3])]
            r_quat = mat3_to_quat_xyzw(loc)
            t_list, r_list = per_bone_trs[bi]
            if r_list and sum(a * b for a, b in zip(r_list[-1], r_quat)) < 0.0:
                r_quat = [-x for x in r_quat]
            t_list.append(t_vec)
            r_list.append(r_quat)

    if use_60:
        num_kf = 2 * len(frame_ticks) + 1
        times_sec = np.array(
            [(k * LOOP_SUBFRAME_TICKS) / TICKS_PER_SEC for k in range(num_kf)],
            dtype=np.float32,
        )
    else:
        num_kf = len(frame_ticks) + 1
        times_sec = np.array(
            [(k * FRAME_TICKS) / TICKS_PER_SEC for k in range(num_kf)],
            dtype=np.float32,
        )
    time_acc = glb.add_accessor(times_sec, "SCALAR", 5126, min_max=True)

    samplers: list[dict[str, Any]] = []
    channels: list[dict[str, Any]] = []

    for bi in range(num_bones):
        nm_lower = bn_bones[bi]["name"].lower()
        if "footsteps" in nm_lower:
            continue
        t_list, r_list = per_bone_trs[bi]
        r_arr = (
            upsample_loop_quats_60fps(r_list) if use_60 else blend_loop_quats_30fps(r_list)
        ).astype(np.float32)
        rs_idx = len(samplers)
        samplers.append(
            {
                "input": time_acc,
                "output": glb.add_accessor(r_arr, "VEC4", 5126),
                "interpolation": "LINEAR",
            }
        )
        channels.append({"sampler": rs_idx, "target": {"node": bi, "path": "rotation"}})

        t_arr_v = (
            upsample_loop_vecs_60fps(t_list) if use_60 else blend_loop_vecs_30fps(t_list)
        ).astype(np.float32)
        rest_t = np.array(glb.nodes[bi].get("translation") or [0.0, 0.0, 0.0], dtype=np.float32)
        if float(np.max(np.abs(t_arr_v - rest_t))) > 1e-4:
            ts_idx = len(samplers)
            samplers.append(
                {
                    "input": time_acc,
                    "output": glb.add_accessor(t_arr_v, "VEC3", 5126),
                    "interpolation": "LINEAR",
                }
            )
            channels.append({"sampler": ts_idx, "target": {"node": bi, "path": "translation"}})

    glb.animations.append({"name": clip_name, "samplers": samplers, "channels": channels})
    return num_kf


def export_archetype(arch: dict[str, str], webp_quality: int = WEBP_QUALITY) -> tuple[Path, dict[str, int]]:
    code = arch["code"]
    prefix = arch["prefix"]
    mesh_rfs = CLIENT_PLAYER_ROOT / "Mesh" / f"DEFAULT{code}.RFS"
    tex_rfs = CLIENT_PLAYER_ROOT / "Tex" / f"DEFAULT{code}.RFS"
    bn_path = CLIENT_PLAYER_ROOT / "Bone" / arch["bn"]
    c2 = code if code != "AA" else "AC"
    eta_rfs = CLIENT_PLAYER_ROOT / "Ani" / f"{c2}ETA.RFS"
    gea_rfs = CLIENT_PLAYER_ROOT / "Ani" / f"{c2}GEA.RFS"
    coa_rfs = CLIENT_PLAYER_ROOT / "Ani" / f"{c2}COA.RFS"

    mesh_toc = read_rfs_toc(mesh_rfs)
    tex_toc = read_rfs_toc(tex_rfs)
    eta_toc = read_rfs_toc(eta_rfs)
    gea_toc = read_rfs_toc(gea_rfs)
    coa_toc = read_rfs_toc(coa_rfs)

    # Parse raw D3D .bn preserving mirrored negative-determinant bones for SkeletalPose.cpp skinning
    bn_bones = parse_bn_d3d(bn_path)
    bone_name_to_idx = {b["name"].lower(): i for i, b in enumerate(bn_bones)}

    part_specs = [
        ("UPPER_000", f"{prefix}_DEFAULT_UPPER_000.msh"),
        ("LOWER_000", f"{prefix}_DEFAULT_LOWER_000.msh"),
        ("GLOVES_000", f"{prefix}_DEFAULT_GLOVES_000.msh"),
        ("SHOES_000", f"{prefix}_DEFAULT_SHOES_000.msh"),
    ]
    for i in range(5):
        part_specs.append((f"FACE_{i}", f"{prefix}_DEFAULT_FACE_{i:03d}.msh"))
    for i in range(5):
        part_specs.append((f"HAIR_{i}", f"{prefix}_DEFAULT_HELMET_{i:03d}.msh"))

    parsed_parts: list[tuple[str, list[dict[str, Any]]]] = []
    needed_texs: set[str] = set()
    for node_name, msh_entry in part_specs:
        mbytes = read_rfs_bytes(mesh_rfs, mesh_toc, msh_entry)
        if mbytes is None:
            raise FileNotFoundError(f"Missing {msh_entry} in {mesh_rfs}")
        subs = parse_msh(mbytes, bone_name_to_idx)
        for s in subs:
            if s["tex_name"]:
                needed_texs.add(s["tex_name"].lower())
        parsed_parts.append((node_name, subs))

    # Measure base body height (UPPER_000, LOWER_000, GLOVES_000, SHOES_000, FACE_0)
    ys: list[float] = []
    for _node_name, subs in parsed_parts[:5]:
        for s in subs:
            for v in s["base_verts"]:
                ys.append(float(v[1]))
    min_y, max_y = min(ys), max(ys)
    norm_scale = TARGET_HEIGHT_M / max(1e-4, max_y - min_y)
    y_shift = -min_y * norm_scale

    # Apply normalization scale & Y-grounding to mesh vertices
    for _node_name, subs in parsed_parts:
        for s in subs:
            s["base_verts"] = [
                np.array([v[0] * norm_scale, v[1] * norm_scale + y_shift, v[2] * norm_scale], dtype=np.float32)
                for v in s["base_verts"]
            ]

    # Compute normalized orthonormal glTF rest bone matrices (for glTF rest nodes + IBM)
    w_glb_rest: list[np.ndarray] = []
    for b in bn_bones:
        w_gltf = orthonormalize_mat4(J_4X4 @ b["wm"].T @ J_4X4.T)
        w_gltf[:3, 3] *= norm_scale
        w_gltf[1, 3] += y_shift
        w_glb_rest.append(w_gltf)

    l_glb_rest: list[np.ndarray] = []
    for idx, b in enumerate(bn_bones):
        if b["parent_idx"] >= 0:
            l_glb_rest.append(np.linalg.inv(w_glb_rest[b["parent_idx"]]) @ w_glb_rest[idx])
        else:
            l_glb_rest.append(w_glb_rest[idx].copy())

    glb = GlbBuilder()

    # Materials from Tex/DEFAULT*.RFS
    mat_map: dict[str, int] = {}
    for tex_lower in sorted(needed_texs):
        stem = os.path.splitext(tex_lower)[0]
        rft_bytes = read_rfs_bytes(tex_rfs, tex_toc, f"{stem}.RFT")
        if rft_bytes is None:
            rft_bytes = read_rfs_bytes(tex_rfs, tex_toc, tex_lower)
        if rft_bytes is not None:
            webp_bytes = decode_rft_to_webp(rft_bytes, max_px=MAX_TEX_PX, quality=webp_quality)
            mat_map[tex_lower] = glb.add_webp_material(stem, webp_bytes)

    # Skeleton bone nodes (indices 0 .. len(bn_bones)-1)
    root_bone_indices: list[int] = []
    for idx, b in enumerate(bn_bones):
        lmat = l_glb_rest[idx]
        t = lmat[:3, 3]
        q = mat3_to_quat_xyzw(lmat[:3, :3])
        children = [ci for ci, cb in enumerate(bn_bones) if cb["parent_idx"] == idx]
        node: dict[str, Any] = {
            "name": b["name"],
            "translation": [float(t[0]), float(t[1]), float(t[2])],
            "rotation": q,
        }
        if children:
            node["children"] = children
        glb.nodes.append(node)
        if b["parent_idx"] == -1:
            root_bone_indices.append(idx)

    # Skin inverseBindMatrices (column-major float32)
    ibm = np.array([np.linalg.inv(w).T for w in w_glb_rest], dtype=np.float32)
    ibm_acc = glb.add_accessor(ibm, "MAT4", 5126)
    glb.skins.append(
        {
            "name": f"{prefix}_Armature",
            "inverseBindMatrices": ibm_acc,
            "joints": list(range(len(bn_bones))),
            "skeleton": root_bone_indices[0],
        }
    )

    # Part mesh nodes
    part_node_indices: list[int] = []
    for node_name, subs in parsed_parts:
        prims_data = build_part_geometry(subs, mat_map)
        gltf_prims = []
        for pd in prims_data:
            attrs = {
                "POSITION": glb.add_accessor(pd["pos"], "VEC3", 5126, target=34962, min_max=True),
                "NORMAL": glb.add_accessor(pd["nrm"], "VEC3", 5126, target=34962),
                "TEXCOORD_0": glb.add_accessor(pd["uv"], "VEC2", 5126, target=34962),
                "JOINTS_0": glb.add_accessor(pd["jnt"], "VEC4", 5121, target=34962),
                "WEIGHTS_0": glb.add_accessor(pd["wgt"], "VEC4", 5126, target=34962),
            }
            prim: dict[str, Any] = {
                "attributes": attrs,
                "indices": glb.add_accessor(pd["idx"], "SCALAR", 5123, target=34963),
            }
            if pd["mat_idx"] >= 0:
                prim["material"] = pd["mat_idx"]
            gltf_prims.append(prim)

        mesh_idx = len(glb.meshes)
        glb.meshes.append({"name": node_name, "primitives": gltf_prims})
        node_idx = len(glb.nodes)
        glb.nodes.append({"name": node_name, "mesh": mesh_idx, "skin": 0})
        part_node_indices.append(node_idx)

    # Root node wrapping skeleton + parts, rotated 180 deg around Y so character faces +Z forward
    root_idx = len(glb.nodes)
    glb.nodes.append(
        {
            "name": prefix,
            "rotation": [0.0, 1.0, 0.0, 0.0],
            "children": root_bone_indices + part_node_indices,
        }
    )

    # 2 real .ANI clips: official Character Select LOBBYSTAND as PeaceIdle & ReadyStance
    ani_specs = [
        (
            "PeaceIdle",
            gea_rfs,
            gea_toc,
            f"{prefix}_COMMON_GESTURE_LOBBYSTAND_NONE_01_00.ANI",
            False,
        ),
        (
            "ReadyStance",
            coa_rfs,
            coa_toc,
            f"{prefix}_COMBAT_STAND_NONE_NONE_01_00.ANI",
            True,
        ),
    ]
    clip_kfs: dict[str, int] = {}
    for clip_name, arfs, atoc, aentry, use_60 in ani_specs:
        abytes = read_rfs_bytes(arfs, atoc, aentry)
        if abytes is None and clip_name == "PeaceIdle":
            abytes = read_rfs_bytes(eta_rfs, eta_toc, f"{prefix}_PEACE_STAND_NONE_NONE_01_00.ANI")
        if abytes is None:
            raise FileNotFoundError(f"Missing {aentry} in {arfs}")
        clip_kfs[clip_name] = bake_skeletal_loop_clip(
            glb,
            bn_bones,
            w_glb_rest,
            norm_scale,
            y_shift,
            abytes,
            clip_name,
            upsample_60fps=use_60,
        )

    OUT_DIR.mkdir(parents=True, exist_ok=True)
    out_path = OUT_DIR / f"{arch['out_name']}.glb"
    tmp_path = out_path.with_suffix(".glb.tmp")
    glb_bytes = glb.build_glb([root_idx])
    tmp_path.write_bytes(glb_bytes)
    os.replace(tmp_path, out_path)
    return out_path, clip_kfs


def main() -> None:
    print("=== Exporting 5 Default Archetypes (Forward +Z, SkeletalPose.cpp, 60 FPS Squad) ===")
    for arch in ARCHETYPES:
        q = WEBP_QUALITY
        out_path, clip_kfs = export_archetype(arch, webp_quality=q)
        size_kb = out_path.stat().st_size / 1024.0
        while size_kb > 1150.0 and q > 55:
            q -= 7
            out_path, clip_kfs = export_archetype(arch, webp_quality=q)
            size_kb = out_path.stat().st_size / 1024.0
        clips_str = ", ".join(f"{k}:{v}kf" for k, v in clip_kfs.items())
        print(f"  [OK] {out_path.name:14s}: {size_kb:6.1f} KB (WebP q={q}) | {clips_str}")


if __name__ == "__main__":
    main()
