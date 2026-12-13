#!/usr/bin/env node
/**
 * Re-encode embedded PNG/JPEG textures inside ether_platform_real.glb and
 * Animus/Cora .glb files into WebP (EXT_texture_webp) via glTF 2.0 binary
 * chunk rebuild, preserving all nodes, meshes, bones, animations, and scales.
 */

import fs from 'node:fs';
import path from 'node:path';
import os from 'node:os';
import { execFileSync } from 'node:child_process';

const MODELS_DIR = 'D:\\Coding Zone\\Synaptix_Project\\SynaptixWebsite\\Reforged Faith Online\\applications\\web-platform\\public\\models';
const TARGET_FILES = [
  'ether_platform_real.glb',
  'cora_character_65.glb',
  'cora_character_dimensional.glb',
  'cora_staff.glb',
  'cora_wings.glb',
  'hecate_75.glb',
  'inanna_75.glb',
  'isis_75.glb',
  'paimon_75.glb',
];

const MAX_TEX_PX = 1024;
const WEBP_QUALITY = 80;

function parseGlb(buf) {
  const magic = buf.readUInt32LE(0);
  const version = buf.readUInt32LE(4);
  if (magic !== 0x46546c67 || version !== 2) {
    throw new Error('Not a valid glTF 2.0 binary (.glb)');
  }
  let offset = 12;
  let json = null;
  let bin = Buffer.alloc(0);

  while (offset < buf.length) {
    const chunkLen = buf.readUInt32LE(offset);
    const chunkType = buf.readUInt32LE(offset + 4);
    const chunkData = buf.subarray(offset + 8, offset + 8 + chunkLen);
    if (chunkType === 0x4e4f534a) {
      json = JSON.parse(chunkData.toString('utf8'));
    } else if (chunkType === 0x004e4942) {
      bin = chunkData;
    }
    offset += 8 + chunkLen;
  }
  if (!json) throw new Error('Missing JSON chunk');
  return { json, bin };
}

function pad4(buf, padByte = 0x00) {
  const rem = buf.length % 4;
  if (rem === 0) return buf;
  return Buffer.concat([buf, Buffer.alloc(4 - rem, padByte)]);
}

function encodeBatchToWebp(tmpDir, items) {
  const manifestPath = path.join(tmpDir, 'manifest.json');
  fs.writeFileSync(manifestPath, JSON.stringify(items), 'utf8');
  const pyCode = `
import json, os
from PIL import Image
with open(r'${manifestPath.replace(/\\/g, '\\\\')}', 'r', encoding='utf-8') as f:
    items = json.load(f)
for it in items:
    img = Image.open(it['src'])
    if img.mode not in ('RGB', 'RGBA'):
        img = img.convert('RGBA')
    if max(img.size) > ${MAX_TEX_PX}:
        img.thumbnail((${MAX_TEX_PX}, ${MAX_TEX_PX}), Image.Resampling.LANCZOS)
    img.save(it['dst'], format='WEBP', quality=${WEBP_QUALITY}, method=4)
`;
  execFileSync('python', ['-c', pyCode], { stdio: 'inherit' });
}

function optimizeGlb(filePath) {
  const beforeBytes = fs.statSync(filePath).size;
  const raw = fs.readFileSync(filePath);
  const { json, bin } = parseGlb(raw);

  const images = json.images || [];
  if (images.length === 0) {
    console.log(`${path.basename(filePath)}: no embedded images, skipped`);
    return;
  }

  const imageBvIndices = new Set();
  for (const im of images) {
    if (typeof im.bufferView === 'number') {
      imageBvIndices.add(im.bufferView);
    }
  }

  const tmpDir = fs.mkdtempSync(path.join(os.tmpdir(), 'glb-webp-'));
  try {
    const batch = [];
    const imgToWebpPath = new Map();

    for (let i = 0; i < images.length; i++) {
      const im = images[i];
      if (typeof im.bufferView !== 'number') continue;
      if (im.mimeType === 'image/webp') continue;
      const bv = json.bufferViews[im.bufferView];
      const start = bv.byteOffset || 0;
      const imgBytes = bin.subarray(start, start + bv.byteLength);
      const ext = im.mimeType === 'image/jpeg' ? 'jpg' : 'png';
      const srcPath = path.join(tmpDir, `in_${i}.${ext}`);
      const dstPath = path.join(tmpDir, `out_${i}.webp`);
      fs.writeFileSync(srcPath, imgBytes);
      batch.push({ src: srcPath, dst: dstPath });
      imgToWebpPath.set(i, dstPath);
    }

    if (batch.length === 0) {
      console.log(`${path.basename(filePath)}: already WebP (${(beforeBytes / 1024 / 1024).toFixed(2)} MB)`);
      return;
    }

    encodeBatchToWebp(tmpDir, batch);

    // Rebuild BIN chunk: preserve all non-image bufferViews byte-for-byte,
    // and replace image bufferViews with WebP bytes (4-byte aligned).
    const newBinParts = [];
    let cursor = 0;
    const oldBvs = json.bufferViews || [];
    const newBvs = oldBvs.map((bv) => ({ ...bv }));

    // Map bufferView index -> image index (if unique) or handle shared bufferViews
    const bvToNewData = new Map();
    for (const [imgIdx, dstPath] of imgToWebpPath.entries()) {
      const bvIdx = images[imgIdx].bufferView;
      bvToNewData.set(bvIdx, fs.readFileSync(dstPath));
      images[imgIdx].mimeType = 'image/webp';
    }

    for (let bvIdx = 0; bvIdx < oldBvs.length; bvIdx++) {
      const bv = oldBvs[bvIdx];
      let payload;
      if (imageBvIndices.has(bvIdx) && bvToNewData.has(bvIdx)) {
        payload = bvToNewData.get(bvIdx);
      } else {
        const start = bv.byteOffset || 0;
        payload = bin.subarray(start, start + bv.byteLength);
      }
      const padded = pad4(payload, 0x00);
      newBvs[bvIdx].byteOffset = cursor;
      newBvs[bvIdx].byteLength = payload.length;
      newBinParts.push(padded);
      cursor += padded.length;
    }

    json.bufferViews = newBvs;
    if (json.buffers && json.buffers.length > 0) {
      json.buffers[0].byteLength = cursor;
    }

    // Update textures to reference EXT_texture_webp
    for (const tex of json.textures || []) {
      const srcIdx = tex.extensions?.EXT_texture_webp?.source ?? tex.source;
      if (typeof srcIdx === 'number' && images[srcIdx]?.mimeType === 'image/webp') {
        tex.extensions = { ...(tex.extensions || {}), EXT_texture_webp: { source: srcIdx } };
        delete tex.source;
      }
    }

    const used = new Set(json.extensionsUsed || []);
    used.add('EXT_texture_webp');
    json.extensionsUsed = Array.from(used);

    const req = new Set(json.extensionsRequired || []);
    req.add('EXT_texture_webp');
    json.extensionsRequired = Array.from(req);

    const jsonBuf = pad4(Buffer.from(JSON.stringify(json), 'utf8'), 0x20);
    const binBuf = Buffer.concat(newBinParts);
    const totalLen = 12 + 8 + jsonBuf.length + 8 + binBuf.length;

    const header = Buffer.alloc(12);
    header.writeUInt32LE(0x46546c67, 0);
    header.writeUInt32LE(2, 4);
    header.writeUInt32LE(totalLen, 8);

    const jsonHdr = Buffer.alloc(8);
    jsonHdr.writeUInt32LE(jsonBuf.length, 0);
    jsonHdr.writeUInt32LE(0x4e4f534a, 4);

    const binHdr = Buffer.alloc(8);
    binHdr.writeUInt32LE(binBuf.length, 0);
    binHdr.writeUInt32LE(0x004e4942, 4);

    const outBuf = Buffer.concat([header, jsonHdr, jsonBuf, binHdr, binBuf]);
    const tmpOut = `${filePath}.tmp`;
    fs.writeFileSync(tmpOut, outBuf);
    try {
      fs.renameSync(tmpOut, filePath);
    } catch (err) {
      if (err && (err.code === 'EPERM' || err.code === 'EBUSY')) {
        fs.copyFileSync(tmpOut, filePath);
        fs.unlinkSync(tmpOut);
      } else {
        throw err;
      }
    }

    const afterBytes = fs.statSync(filePath).size;
    const pct = (((beforeBytes - afterBytes) / beforeBytes) * 100).toFixed(1);
    console.log(
      `${path.basename(filePath)}: ${(beforeBytes / 1024 / 1024).toFixed(2)} MB -> ${(afterBytes / 1024 / 1024).toFixed(2)} MB (-${pct}%)`
    );
  } finally {
    fs.rmSync(tmpDir, { recursive: true, force: true });
  }
}

for (const name of TARGET_FILES) {
  const fullPath = path.join(MODELS_DIR, name);
  if (fs.existsSync(fullPath)) {
    optimizeGlb(fullPath);
  } else {
    console.warn(`Missing target GLB: ${fullPath}`);
  }
}
