import crypto from 'node:crypto';
import fs from 'node:fs';
import path from 'node:path';
import zlib from 'node:zlib';

export const SYXD_MAGIC = 'SYXD';
export const SYXD_VERSION = 1;
export const SYXD_HEADER_BYTES = 23;
export const SYXD_TARGET_CLIENT = 1;
export const SYXD_TARGET_SERVER = 2;
export const SYXD_TARGET_WEB = 3;
export const SYXD_MAX_COMPRESSED_BYTES = 64 * 1024 * 1024; // 64 MiB
export const SYXD_MAX_UNCOMPRESSED_BYTES = 256 * 1024 * 1024; // 256 MiB

export class SyxdFormatError extends Error {
  public readonly code: string;

  public constructor(code: string, message: string) {
    super(message);
    this.name = 'SyxdFormatError';
    this.code = code;
  }
}

export interface SyxdHeader {
  magic: string;
  version: number;
  target: number;
  uncompressedLen: bigint;
  compressedLen: bigint;
}

export interface SyxdManifestArtifact {
  relative_path: string;
  table: string;
  target: 'client' | 'server' | 'web' | string;
  compressed_bytes: number;
  uncompressed_bytes: number;
  record_count?: number;
  sha256: string;
}

export interface SyxdManifest {
  schema_version: number;
  format: string;
  product?: string;
  engine?: string;
  artifacts: SyxdManifestArtifact[];
}

export interface SyxdWebRow {
  id: number | bigint;
  fields: Record<string, unknown>;
}

export interface SyxdWebTablePayload {
  table_name: string;
  schema_version: number;
  rows: SyxdWebRow[];
}

export interface SyxdStringEntry {
  id: number | bigint;
  field_path: string;
  locale: string;
  text: string;
}

export interface SyxdStringTablePayload {
  locale: string;
  table_name: string;
  schema_version: number;
  entries: SyxdStringEntry[];
}

const UNSAFE_OBJECT_KEYS = new Set(['__proto__', 'constructor', 'prototype']);
const MAX_MSGPACK_DEPTH = 64;

const utf8Decoder = new TextDecoder('utf-8', { fatal: false });

class MessagePackReader {
  private readonly view: DataView;
  private readonly bytes: Uint8Array;
  private offset = 0;

  public constructor(bytes: Uint8Array) {
    this.bytes = bytes;
    this.view = new DataView(bytes.buffer, bytes.byteOffset, bytes.byteLength);
  }

  public get position(): number {
    return this.offset;
  }

  private ensure(count: number): void {
    if (count < 0 || this.offset + count > this.bytes.byteLength) {
      throw new SyxdFormatError(
        'MSGPACK_TRUNCATED',
        `Unexpected end of MessagePack buffer at offset ${this.offset} (need ${count} bytes).`,
      );
    }
  }

  public readValue(depth = 0): unknown {
    if (depth > MAX_MSGPACK_DEPTH) {
      throw new SyxdFormatError('MSGPACK_DEPTH', 'MessagePack nesting depth exceeded limit.');
    }
    this.ensure(1);
    const prefix = this.bytes[this.offset++]!;

    // positive fixint 0x00..0x7f
    if (prefix <= 0x7f) return prefix;
    // fixmap 0x80..0x8f
    if (prefix >= 0x80 && prefix <= 0x8f) return this.readMap(prefix & 0x0f, depth + 1);
    // fixarray 0x90..0x9f
    if (prefix >= 0x90 && prefix <= 0x9f) return this.readArray(prefix & 0x0f, depth + 1);
    // fixstr 0xa0..0xbf
    if (prefix >= 0xa0 && prefix <= 0xbf) return this.readString(prefix & 0x1f);
    // negative fixint 0xe0..0xff
    if (prefix >= 0xe0) return prefix - 0x100;

    switch (prefix) {
      case 0xc0:
        return null;
      case 0xc2:
        return false;
      case 0xc3:
        return true;
      case 0xc4:
        return this.readBin(this.readU8());
      case 0xc5:
        return this.readBin(this.readU16());
      case 0xc6:
        return this.readBin(this.readU32());
      case 0xca: {
        this.ensure(4);
        const val = this.view.getFloat32(this.offset, false);
        this.offset += 4;
        return val;
      }
      case 0xcb: {
        this.ensure(8);
        const val = this.view.getFloat64(this.offset, false);
        this.offset += 8;
        return val;
      }
      case 0xcc:
        return this.readU8();
      case 0xcd:
        return this.readU16();
      case 0xce:
        return this.readU32();
      case 0xcf: {
        this.ensure(8);
        const val = this.view.getBigUint64(this.offset, false);
        this.offset += 8;
        return val <= BigInt(Number.MAX_SAFE_INTEGER) ? Number(val) : val;
      }
      case 0xd0:
        return this.readI8();
      case 0xd1:
        return this.readI16();
      case 0xd2:
        return this.readI32();
      case 0xd3: {
        this.ensure(8);
        const val = this.view.getBigInt64(this.offset, false);
        this.offset += 8;
        return val >= BigInt(Number.MIN_SAFE_INTEGER) && val <= BigInt(Number.MAX_SAFE_INTEGER)
          ? Number(val)
          : val;
      }
      case 0xd9:
        return this.readString(this.readU8());
      case 0xda:
        return this.readString(this.readU16());
      case 0xdb:
        return this.readString(this.readU32());
      case 0xdc:
        return this.readArray(this.readU16(), depth + 1);
      case 0xdd:
        return this.readArray(this.readU32(), depth + 1);
      case 0xde:
        return this.readMap(this.readU16(), depth + 1);
      case 0xdf:
        return this.readMap(this.readU32(), depth + 1);
      default:
        throw new SyxdFormatError(
          'MSGPACK_UNSUPPORTED',
          `Unsupported MessagePack format byte 0x${prefix.toString(16)} at offset ${this.offset - 1}.`,
        );
    }
  }

  private readU8(): number {
    this.ensure(1);
    return this.bytes[this.offset++]!;
  }

  private readU16(): number {
    this.ensure(2);
    const v = this.view.getUint16(this.offset, false);
    this.offset += 2;
    return v;
  }

  private readU32(): number {
    this.ensure(4);
    const v = this.view.getUint32(this.offset, false);
    this.offset += 4;
    return v;
  }

  private readI8(): number {
    this.ensure(1);
    const v = this.view.getInt8(this.offset);
    this.offset += 1;
    return v;
  }

  private readI16(): number {
    this.ensure(2);
    const v = this.view.getInt16(this.offset, false);
    this.offset += 2;
    return v;
  }

  private readI32(): number {
    this.ensure(4);
    const v = this.view.getInt32(this.offset, false);
    this.offset += 4;
    return v;
  }

  private readString(length: number): string {
    this.ensure(length);
    const slice = this.bytes.subarray(this.offset, this.offset + length);
    this.offset += length;
    return utf8Decoder.decode(slice);
  }

  private readBin(length: number): Uint8Array {
    this.ensure(length);
    const copy = this.bytes.slice(this.offset, this.offset + length);
    this.offset += length;
    return copy;
  }

  private readArray(length: number, depth: number): unknown[] {
    const out: unknown[] = new Array(length);
    for (let i = 0; i < length; i += 1) {
      out[i] = this.readValue(depth);
    }
    return out;
  }

  private readMap(length: number, depth: number): Record<string, unknown> {
    const out: Record<string, unknown> = Object.create(null) as Record<string, unknown>;
    for (let i = 0; i < length; i += 1) {
      const rawKey = this.readValue(depth);
      const key = typeof rawKey === 'string' ? rawKey : String(rawKey);
      const value = this.readValue(depth);
      if (!UNSAFE_OBJECT_KEYS.has(key)) {
        out[key] = value;
      }
    }
    return out;
  }
}

export function decodeMessagePack(bytes: Uint8Array): unknown {
  const reader = new MessagePackReader(bytes);
  const value = reader.readValue(0);
  if (reader.position !== bytes.byteLength) {
    throw new SyxdFormatError(
      'MSGPACK_TRAILING_BYTES',
      `Unexpected trailing bytes after MessagePack value (${bytes.byteLength - reader.position} bytes remaining).`,
    );
  }
  return value;
}

export function parseSyxdHeader(bytes: Uint8Array): SyxdHeader {
  if (bytes.byteLength < SYXD_HEADER_BYTES) {
    throw new SyxdFormatError(
      'SYXD_HEADER_TOO_SHORT',
      `SYXD buffer too short (${bytes.byteLength} bytes; expected at least ${SYXD_HEADER_BYTES}).`,
    );
  }
  const magic = Buffer.from(bytes.subarray(0, 4)).toString('ascii');
  if (magic !== SYXD_MAGIC) {
    throw new SyxdFormatError(
      'SYXD_BAD_MAGIC',
      `Invalid SYXD magic bytes (expected "${SYXD_MAGIC}").`,
    );
  }

  const view = new DataView(bytes.buffer, bytes.byteOffset, SYXD_HEADER_BYTES);
  const version = view.getUint16(4, true);
  if (version !== SYXD_VERSION) {
    throw new SyxdFormatError(
      'SYXD_UNSUPPORTED_VERSION',
      `Unsupported SYXD version ${version} (expected ${SYXD_VERSION}).`,
    );
  }

  const target = view.getUint8(6);
  const uncompressedLen = view.getBigUint64(7, true);
  const compressedLen = view.getBigUint64(15, true);

  return {
    magic,
    version,
    target,
    uncompressedLen,
    compressedLen,
  };
}

function verifySha256Hex(bytes: Uint8Array, expectedSha256: string): void {
  const expected = expectedSha256.trim().toLowerCase();
  if (!/^[a-f0-9]{64}$/.test(expected)) {
    throw new SyxdFormatError('SYXD_BAD_SHA256', 'Manifest entry SHA-256 must be 64 hex chars.');
  }
  const actual = crypto.createHash('sha256').update(bytes).digest('hex');
  const expectedBuf = Buffer.from(expected, 'hex');
  const actualBuf = Buffer.from(actual, 'hex');
  if (!crypto.timingSafeEqual(expectedBuf, actualBuf)) {
    throw new SyxdFormatError(
      'SYXD_SHA256_MISMATCH',
      `SYXD artifact checksum mismatch (expected ${expected}, got ${actual}).`,
    );
  }
}

/**
 * Verifies SHA-256, 23-byte SYXD v1 header, strictly enforces `target === 3` (`Visibility::Web`),
 * enforces decompression bomb limits (64 MiB compressed / 256 MiB uncompressed), decompresses
 * via Node v22+ built-in `zlib.zstdDecompressSync`, and decodes named MessagePack.
 */
export function decodeSyxdWebArtifact(
  bytes: Uint8Array,
  expectedSha256?: string,
): unknown {
  if (expectedSha256 !== undefined) {
    verifySha256Hex(bytes, expectedSha256);
  }

  const header = parseSyxdHeader(bytes);
  if (header.target !== SYXD_TARGET_WEB) {
    throw new SyxdFormatError(
      'SYXD_TARGET_MISMATCH',
      `Refusing non-Web SYXD artifact (target=${header.target}; website accepts target=${SYXD_TARGET_WEB} only).`,
    );
  }

  if (header.compressedLen > BigInt(SYXD_MAX_COMPRESSED_BYTES)) {
    throw new SyxdFormatError(
      'SYXD_COMPRESSED_LIMIT',
      `Compressed payload exceeds ${SYXD_MAX_COMPRESSED_BYTES} byte safety cap.`,
    );
  }

  if (header.uncompressedLen > BigInt(SYXD_MAX_UNCOMPRESSED_BYTES)) {
    throw new SyxdFormatError(
      'SYXD_UNCOMPRESSED_LIMIT',
      `Uncompressed payload exceeds ${SYXD_MAX_UNCOMPRESSED_BYTES} byte safety cap.`,
    );
  }

  const expectedTotal = SYXD_HEADER_BYTES + Number(header.compressedLen);
  if (bytes.byteLength !== expectedTotal) {
    throw new SyxdFormatError(
      'SYXD_LENGTH_MISMATCH',
      `SYXD file length mismatch (got ${bytes.byteLength}, header expects ${expectedTotal}).`,
    );
  }

  const maxOutputLength = Number(header.uncompressedLen);
  const zstdPayload = bytes.subarray(SYXD_HEADER_BYTES);
  const decompressed = zlib.zstdDecompressSync(zstdPayload, {
    maxOutputLength: Math.max(1, maxOutputLength),
  });

  if (decompressed.byteLength !== maxOutputLength) {
    throw new SyxdFormatError(
      'SYXD_DECOMPRESSED_SIZE_MISMATCH',
      `Decompressed payload length ${decompressed.byteLength} does not match header uncompressed_len ${maxOutputLength}.`,
    );
  }

  return decodeMessagePack(decompressed);
}

function resolveContainedPath(baseDir: string, relativePath: string): string {
  if (path.isAbsolute(relativePath) || relativePath.includes('\0')) {
    throw new SyxdFormatError('SYXD_UNSAFE_PATH', `Unsafe manifest path "${relativePath}".`);
  }
  const normalizedBase = path.resolve(baseDir);
  const resolved = path.resolve(normalizedBase, relativePath);
  const prefix = normalizedBase.endsWith(path.sep) ? normalizedBase : `${normalizedBase}${path.sep}`;
  if (resolved !== normalizedBase && !resolved.startsWith(prefix)) {
    throw new SyxdFormatError(
      'SYXD_PATH_TRAVERSAL',
      `Manifest path "${relativePath}" escapes SYXD root directory.`,
    );
  }
  return resolved;
}

export function loadSyxdManifest(distDir: string): SyxdManifest {
  const manifestPath = path.join(path.resolve(distDir), 'manifest.json');
  const raw = JSON.parse(fs.readFileSync(manifestPath, 'utf8')) as Partial<SyxdManifest>;
  if (raw.schema_version !== 1 || raw.format !== 'syxd-msgpack-zstd-v1' || !Array.isArray(raw.artifacts)) {
    throw new SyxdFormatError(
      'SYXD_INVALID_MANIFEST',
      'Invalid SynaptixData manifest.json (expected schema_version=1 and format="syxd-msgpack-zstd-v1").',
    );
  }
  return raw as SyxdManifest;
}

export function listSyxdWebTables(manifest: SyxdManifest): SyxdManifestArtifact[] {
  return manifest.artifacts.filter(
    (entry) =>
      entry.target === 'web' &&
      entry.relative_path.startsWith('web/') &&
      !entry.relative_path.startsWith('web/strings/'),
  );
}

export function loadSyxdWebTable(
  distDir: string,
  manifest: SyxdManifest,
  tableName: string,
): SyxdWebTablePayload | null {
  const entry = manifest.artifacts.find(
    (item) =>
      item.target === 'web' &&
      item.table === tableName &&
      item.relative_path.startsWith('web/') &&
      !item.relative_path.startsWith('web/strings/'),
  );
  if (!entry) return null;

  const fullPath = resolveContainedPath(distDir, entry.relative_path);
  const bytes = fs.readFileSync(fullPath);
  const decoded = decodeSyxdWebArtifact(bytes, entry.sha256) as Partial<SyxdWebTablePayload>;

  if (
    !decoded ||
    typeof decoded.table_name !== 'string' ||
    typeof decoded.schema_version !== 'number' ||
    !Array.isArray(decoded.rows)
  ) {
    throw new SyxdFormatError(
      'SYXD_INVALID_TABLE_PAYLOAD',
      `Decoded Web table "${tableName}" does not match WebTablePayload schema.`,
    );
  }

  return decoded as SyxdWebTablePayload;
}

export function loadSyxdWebStrings(
  distDir: string,
  manifest: SyxdManifest,
  locale: string,
  tableName: string,
): SyxdStringTablePayload | null {
  const expectedPrefix = `web/strings/${locale}/`;
  const entry = manifest.artifacts.find(
    (item) =>
      item.target === 'web' &&
      item.table === tableName &&
      item.relative_path.startsWith(expectedPrefix),
  );
  if (!entry) return null;

  const fullPath = resolveContainedPath(distDir, entry.relative_path);
  const bytes = fs.readFileSync(fullPath);
  const decoded = decodeSyxdWebArtifact(bytes, entry.sha256) as Partial<SyxdStringTablePayload>;

  if (
    !decoded ||
    typeof decoded.locale !== 'string' ||
    typeof decoded.table_name !== 'string' ||
    typeof decoded.schema_version !== 'number' ||
    !Array.isArray(decoded.entries)
  ) {
    throw new SyxdFormatError(
      'SYXD_INVALID_STRING_PAYLOAD',
      `Decoded Web string table "${locale}/${tableName}" does not match StringTablePayload schema.`,
    );
  }

  return decoded as SyxdStringTablePayload;
}

/**
 * Checks whether an optional `SynaptixData/dist` directory contains a valid
 * `manifest.json` with Web-target (`Visibility::Web`) artifacts.
 * Returns `null` if unset or unavailable so callers cleanly fall back to
 * tracked `services/platform-api/data/catalog/*.json`.
 */
export function probeOptionalSyxdWebCatalog(distDir: string | undefined): {
  distDir: string;
  manifest: SyxdManifest;
  webTables: SyxdManifestArtifact[];
} | null {
  const trimmed = distDir?.trim();
  if (!trimmed) return null;
  const resolved = path.resolve(trimmed);
  const manifestPath = path.join(resolved, 'manifest.json');
  if (!fs.existsSync(manifestPath)) return null;
  const manifest = loadSyxdManifest(resolved);
  const webTables = listSyxdWebTables(manifest);
  return { distDir: resolved, manifest, webTables };
}
