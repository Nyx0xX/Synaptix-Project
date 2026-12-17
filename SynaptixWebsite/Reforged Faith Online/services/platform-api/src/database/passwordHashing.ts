import crypto from 'node:crypto';
import { promisify } from 'node:util';
import { AppError } from '../middlewares/responseEnvelope.js';

const pbkdf2Async = promisify(crypto.pbkdf2);

const KEY_LENGTH = 64;
const DIGEST = 'sha512';
export const PBKDF2_ITERATIONS = 210_000;
const MIN_VERIFY_ITERATIONS = 100_000;
const MAX_VERIFY_ITERATIONS = 1_000_000;
export const MAX_PASSWORD_BYTES = 128;
export const EXTERNAL_AUTH_PASSWORD_SENTINEL = '$external$synaptix-auth$v1';

const PBKDF2_MAX_CONCURRENCY = 3;
const PBKDF2_MAX_QUEUE = 64;

let activePbkdf2Workers = 0;
const pbkdf2WaitQueue: Array<() => void> = [];

async function acquirePbkdf2Slot(): Promise<void> {
  if (activePbkdf2Workers < PBKDF2_MAX_CONCURRENCY) {
    activePbkdf2Workers += 1;
    return;
  }
  if (pbkdf2WaitQueue.length >= PBKDF2_MAX_QUEUE) {
    throw new AppError(
      503,
      'AUTH_BUSY',
      'Authentication service is temporarily busy. Please retry shortly.',
    );
  }
  await new Promise<void>((resolve) => {
    pbkdf2WaitQueue.push(resolve);
  });
}

function releasePbkdf2Slot(): void {
  const next = pbkdf2WaitQueue.shift();
  if (next) {
    next();
  } else {
    activePbkdf2Workers = Math.max(0, activePbkdf2Workers - 1);
  }
}

async function withPbkdf2Slot<T>(task: () => Promise<T>): Promise<T> {
  await acquirePbkdf2Slot();
  try {
    return await task();
  } finally {
    releasePbkdf2Slot();
  }
}

function assertPasswordByteLength(password: string): void {
  if (Buffer.byteLength(password, 'utf8') > MAX_PASSWORD_BYTES) {
    throw new AppError(
      400,
      'PASSWORD_TOO_LONG',
      `Password must not exceed ${MAX_PASSWORD_BYTES} bytes.`,
    );
  }
}

/**
 * Synchronous PBKDF2 helper strictly for one-time startup/seed/test fixtures.
 * Never call from HTTP request handlers — use async `hashPassword` instead.
 */
export function hashPasswordSync(password: string): string {
  assertPasswordByteLength(password);
  const salt = crypto.randomBytes(16).toString('hex');
  const derived = crypto.pbkdf2Sync(password, salt, PBKDF2_ITERATIONS, KEY_LENGTH, DIGEST);
  return `pbkdf2$${PBKDF2_ITERATIONS}$${salt}$${derived.toString('hex')}`;
}

export async function hashPassword(password: string): Promise<string> {
  assertPasswordByteLength(password);
  const salt = crypto.randomBytes(16).toString('hex');
  const derived = await withPbkdf2Slot(() =>
    pbkdf2Async(password, salt, PBKDF2_ITERATIONS, KEY_LENGTH, DIGEST),
  );
  return `pbkdf2$${PBKDF2_ITERATIONS}$${salt}$${derived.toString('hex')}`;
}

export async function verifyPassword(password: string, storedHash: string): Promise<boolean> {
  if (!storedHash || storedHash.startsWith('$external$')) {
    return false;
  }
  if (Buffer.byteLength(password, 'utf8') > MAX_PASSWORD_BYTES) {
    return false;
  }

  const parts = storedHash.split('$');
  if (parts.length !== 4 || parts[0] !== 'pbkdf2') {
    return false;
  }

  const iterations = Number(parts[1]);
  const salt = parts[2];
  const expectedHex = parts[3];

  if (
    !Number.isInteger(iterations) ||
    iterations < MIN_VERIFY_ITERATIONS ||
    iterations > MAX_VERIFY_ITERATIONS ||
    !salt ||
    !expectedHex ||
    expectedHex.length % 2 !== 0 ||
    !/^[0-9a-fA-F]+$/.test(expectedHex)
  ) {
    return false;
  }

  const expected = Buffer.from(expectedHex, 'hex');
  if (expected.length !== KEY_LENGTH) {
    return false;
  }

  const derived = await withPbkdf2Slot(() =>
    pbkdf2Async(password, salt, iterations, KEY_LENGTH, DIGEST),
  );

  if (derived.length !== expected.length) {
    return false;
  }

  return crypto.timingSafeEqual(derived, expected);
}

export function sha256Hex(value: string): string {
  return crypto.createHash('sha256').update(value, 'utf8').digest('hex');
}
