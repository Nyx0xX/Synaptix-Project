#!/usr/bin/env python3
"""Visual Diff & SSIM Parity Tool for Synaptix RF Online 4.15 Client Rebuild.

Computes per-image quality diagnostics (luma, pure-white %, flat-gray %,
saturation, sharpness) for captured PNGs and, when a golden reference directory
is provided, computes MAE, PSNR, diff>10%, and 8x8 block SSIM, plus writes
side-by-side and amplified-diff PNGs alongside parity_report.json.
"""

from __future__ import annotations

import argparse
import json
import math
from pathlib import Path
from typing import Any

import numpy as np
from PIL import Image


def load_rgb_float32(path: Path) -> np.ndarray:
    """Load an image file as an RGB float32 numpy array in [0, 255]."""
    with Image.open(path) as img:
        rgb = img.convert("RGB")
        return np.asarray(rgb, dtype=np.float32)


def compute_luma(rgb: np.ndarray) -> np.ndarray:
    """Compute Rec.601 luma from an (H, W, 3) RGB float32 array."""
    return 0.299 * rgb[:, :, 0] + 0.587 * rgb[:, :, 1] + 0.114 * rgb[:, :, 2]


def compute_quality_diagnostics(rgb: np.ndarray) -> dict[str, Any]:
    """Compute per-image quality diagnostics on an (H, W, 3) RGB float32 array."""
    height, width = int(rgb.shape[0]), int(rgb.shape[1])
    luma = compute_luma(rgb)

    r = rgb[:, :, 0]
    g = rgb[:, :, 1]
    b = rgb[:, :, 2]

    c_max = np.max(rgb, axis=2)
    c_min = np.min(rgb, axis=2)
    c_mean = (r + g + b) / 3.0

    pure_white_mask = (r >= 250.0) & (g >= 250.0) & (b >= 250.0)
    flat_gray_mask = ((c_max - c_min) < 6.0) & (c_mean > 95.0) & (c_mean < 155.0)
    saturation = (c_max - c_min) / np.maximum(c_max, 1.0)

    if height >= 3 and width >= 3:
        laplacian = np.abs(
            4.0 * luma[1:-1, 1:-1]
            - luma[:-2, 1:-1]
            - luma[2:, 1:-1]
            - luma[1:-1, :-2]
            - luma[1:-1, 2:]
        )
        sharpness = float(np.mean(laplacian))
    else:
        sharpness = 0.0

    return {
        "width": width,
        "height": height,
        "mean_luma": round(float(np.mean(luma)), 4),
        "std_luma": round(float(np.std(luma)), 4),
        "pure_white_pct": round(float(np.mean(pure_white_mask) * 100.0), 4),
        "flat_gray_pct": round(float(np.mean(flat_gray_mask) * 100.0), 4),
        "mean_saturation": round(float(np.mean(saturation)), 6),
        "sharpness": round(sharpness, 4),
    }


def compute_block_ssim(luma_a: np.ndarray, luma_b: np.ndarray) -> float:
    """Compute 8x8 non-overlapping block SSIM averaged over blocks (Wang et al.)."""
    c1 = (0.01 * 255.0) ** 2
    c2 = (0.03 * 255.0) ** 2

    h, w = luma_a.shape
    bh = h // 8
    bw = w // 8

    if bh == 0 or bw == 0:
        x = luma_a.reshape(1, -1)
        y = luma_b.reshape(1, -1)
    else:
        cropped_a = luma_a[: bh * 8, : bw * 8]
        cropped_b = luma_b[: bh * 8, : bw * 8]
        x = cropped_a.reshape(bh, 8, bw, 8).transpose(0, 2, 1, 3).reshape(bh * bw, 64)
        y = cropped_b.reshape(bh, 8, bw, 8).transpose(0, 2, 1, 3).reshape(bh * bw, 64)

    mu_x = np.mean(x, axis=1)
    mu_y = np.mean(y, axis=1)
    dx = x - mu_x[:, None]
    dy = y - mu_y[:, None]

    sigma_x2 = np.mean(dx * dx, axis=1)
    sigma_y2 = np.mean(dy * dy, axis=1)
    sigma_xy = np.mean(dx * dy, axis=1)

    numerator = (2.0 * mu_x * mu_y + c1) * (2.0 * sigma_xy + c2)
    denominator = (mu_x * mu_x + mu_y * mu_y + c1) * (sigma_x2 + sigma_y2 + c2)
    return float(np.mean(numerator / denominator))


def compare_against_golden(
    capture_rgb: np.ndarray,
    golden_path: Path,
    out_dir: Path,
    image_name: str,
) -> dict[str, Any]:
    """Compare capture RGB array against golden image and emit diff/sidebyside PNGs."""
    cap_h, cap_w = int(capture_rgb.shape[0]), int(capture_rgb.shape[1])

    with Image.open(golden_path) as g_img:
        g_rgb = g_img.convert("RGB")
        resized = g_rgb.size != (cap_w, cap_h)
        if resized:
            g_rgb = g_rgb.resize((cap_w, cap_h), Image.BICUBIC)
        golden_rgb = np.asarray(g_rgb, dtype=np.float32)

    abs_diff = np.abs(capture_rgb - golden_rgb)
    mae = float(np.mean(abs_diff))
    mse = float(np.mean(abs_diff * abs_diff))
    psnr = 10.0 * math.log10((255.0 * 255.0) / max(mse, 1e-10))
    diff_gt10_pct = float(np.mean(np.max(abs_diff, axis=2) > 10.0) * 100.0)

    ssim = compute_block_ssim(compute_luma(capture_rgb), compute_luma(golden_rgb))

    # Save sidebyside_<name>.png (Golden | Rebuild)
    golden_u8 = np.clip(golden_rgb, 0.0, 255.0).astype(np.uint8)
    capture_u8 = np.clip(capture_rgb, 0.0, 255.0).astype(np.uint8)
    sbs_u8 = np.concatenate([golden_u8, capture_u8], axis=1)
    sbs_path = out_dir / f"sidebyside_{image_name}"
    Image.fromarray(sbs_u8, mode="RGB").save(sbs_path)

    # Save diff_<name>.png (4x amplified absolute difference)
    diff_u8 = np.clip(abs_diff * 4.0, 0.0, 255.0).astype(np.uint8)
    diff_path = out_dir / f"diff_{image_name}"
    Image.fromarray(diff_u8, mode="RGB").save(diff_path)

    return {
        "golden_found": True,
        "golden_resized": resized,
        "mae": round(mae, 4),
        "psnr": round(psnr, 4),
        "diff_gt10_pct": round(diff_gt10_pct, 4),
        "ssim": round(ssim, 6),
        "sidebyside_path": str(sbs_path),
        "diff_path": str(diff_path),
    }


def print_summary_table(entries: list[dict[str, Any]], has_golden: bool) -> None:
    """Print a concise summary table of all processed PNGs to stdout."""
    if not entries:
        print("No PNG files found.")
        return

    if has_golden:
        header = (
            f"{'Name':<32} {'Size':>9} {'Luma':>6} {'Std':>6} "
            f"{'Wht%':>6} {'Gry%':>6} {'Sat':>6} {'Shrp':>6} "
            f"{'MAE':>7} {'PSNR':>7} {'D>10%':>6} {'SSIM':>7}"
        )
    else:
        header = (
            f"{'Name':<36} {'Size':>9} {'Luma':>6} {'Std':>6} "
            f"{'Wht%':>6} {'Gry%':>6} {'Sat':>6} {'Shrp':>6}"
        )
    print(header)
    print("-" * len(header))

    for item in entries:
        size_str = f"{item['width']}x{item['height']}"
        if has_golden:
            mae = f"{item['mae']:.2f}" if "mae" in item else "-"
            psnr = f"{item['psnr']:.2f}" if "psnr" in item else "-"
            d10 = f"{item['diff_gt10_pct']:.2f}" if "diff_gt10_pct" in item else "-"
            ssim = f"{item['ssim']:.4f}" if "ssim" in item else "-"
            print(
                f"{item['name']:<32} {size_str:>9} {item['mean_luma']:>6.1f} {item['std_luma']:>6.1f} "
                f"{item['pure_white_pct']:>6.2f} {item['flat_gray_pct']:>6.2f} "
                f"{item['mean_saturation']:>6.3f} {item['sharpness']:>6.2f} "
                f"{mae:>7} {psnr:>7} {d10:>6} {ssim:>7}"
            )
        else:
            print(
                f"{item['name']:<36} {size_str:>9} {item['mean_luma']:>6.1f} {item['std_luma']:>6.1f} "
                f"{item['pure_white_pct']:>6.2f} {item['flat_gray_pct']:>6.2f} "
                f"{item['mean_saturation']:>6.3f} {item['sharpness']:>6.2f}"
            )


def parse_args() -> argparse.Namespace:
    parser = argparse.ArgumentParser(
        description="Compute visual quality diagnostics and golden-reference parity metrics."
    )
    parser.add_argument("--capture", required=True, help="Directory containing captured PNGs")
    parser.add_argument(
        "--golden",
        required=False,
        default=None,
        help="Optional directory containing Golden Reference PNGs",
    )
    parser.add_argument("--out", required=True, help="Output directory for report and diff images")
    return parser.parse_args()


def main() -> int:
    args = parse_args()
    capture_dir = Path(args.capture)
    golden_dir = Path(args.golden) if args.golden else None
    out_dir = Path(args.out)

    if not capture_dir.is_dir():
        raise SystemExit(f"Capture directory does not exist: {capture_dir}")
    if golden_dir is not None and not golden_dir.is_dir():
        raise SystemExit(f"Golden directory does not exist: {golden_dir}")

    out_dir.mkdir(parents=True, exist_ok=True)

    png_files = sorted(
        (p for p in capture_dir.iterdir() if p.is_file() and p.suffix.lower() == ".png"),
        key=lambda p: p.name.lower(),
    )

    entries: list[dict[str, Any]] = []
    compared_count = 0

    for cap_path in png_files:
        cap_rgb = load_rgb_float32(cap_path)
        entry: dict[str, Any] = {"name": cap_path.name}
        entry.update(compute_quality_diagnostics(cap_rgb))

        if golden_dir is not None:
            gold_path = golden_dir / cap_path.name
            if gold_path.is_file():
                entry.update(compare_against_golden(cap_rgb, gold_path, out_dir, cap_path.name))
                compared_count += 1
            else:
                entry["golden_found"] = False

        entries.append(entry)

    report = {
        "capture_dir": str(capture_dir),
        "golden_dir": str(golden_dir) if golden_dir is not None else None,
        "out_dir": str(out_dir),
        "image_count": len(entries),
        "compared_count": compared_count,
        "images": entries,
    }

    report_path = out_dir / "parity_report.json"
    with report_path.open("w", encoding="utf-8") as f:
        json.dump(report, f, indent=2)

    print_summary_table(entries, has_golden=(golden_dir is not None))
    print(f"\nWrote {report_path} ({len(entries)} images, {compared_count} compared).")
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
