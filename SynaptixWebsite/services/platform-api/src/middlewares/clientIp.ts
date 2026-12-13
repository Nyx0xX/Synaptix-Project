export function extractClientIpv4(rawIp: string | undefined): string {
  if (!rawIp) return '127.0.0.1';
  const cleaned = rawIp.replace(/^::ffff:/i, '').trim();
  return /^\d{1,3}(\.\d{1,3}){3}$/.test(cleaned) ? cleaned : '127.0.0.1';
}
