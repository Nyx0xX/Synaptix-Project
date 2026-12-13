import fs from 'node:fs';
import path from 'node:path';
import { loadEnvironment } from '../configuration/environment.js';
import { openSqliteDatabase } from '../database/sqliteConnection.js';

function timestamp(date: Date): string {
  const pad = (value: number): string => String(value).padStart(2, '0');
  return (
    `${date.getFullYear()}${pad(date.getMonth() + 1)}${pad(date.getDate())}` +
    `-${pad(date.getHours())}${pad(date.getMinutes())}${pad(date.getSeconds())}`
  );
}

const env = loadEnvironment();
const backupDir = path.resolve(path.dirname(env.PLATFORM_SQLITE_PATH), '..', 'backups');
fs.mkdirSync(backupDir, { recursive: true });

const outputPath = path.join(backupDir, `platform-${timestamp(new Date())}.sqlite`);
const db = openSqliteDatabase(env.PLATFORM_SQLITE_PATH);
try {
  db.exec(`VACUUM INTO '${outputPath.replace(/'/g, "''")}'`);
} finally {
  db.close();
}

console.log(`[backup] Platform database written to ${outputPath}`);