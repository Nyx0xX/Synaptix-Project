import { createPlatformApp } from './app.js';

const ctx = createPlatformApp();

const server = ctx.app.listen(ctx.env.PORT, () => {
  console.log(
    `[platform-api] Listening on http://localhost:${ctx.env.PORT} (driver=${ctx.gameGateway.driverName}, readOnly=${ctx.gameGateway.isReadOnly()})`,
  );
});

server.keepAliveTimeout = 60_000;
server.headersTimeout = 65_000;
server.requestTimeout = 120_000;

let shuttingDown = false;

const shutdown = (exitCode: number): void => {
  if (shuttingDown) return;
  shuttingDown = true;

  server.close(async () => {
    try {
      await ctx.close();
    } finally {
      process.exit(exitCode);
    }
  });
  server.closeIdleConnections();
  setTimeout(() => server.closeAllConnections(), 5_000).unref();
  setTimeout(() => process.exit(exitCode || 1), 10_000).unref();
};

process.on('SIGINT', () => shutdown(0));
process.on('SIGTERM', () => shutdown(0));
process.on('unhandledRejection', (reason) => {
  console.error('[platform-api] Unhandled rejection:', reason);
  shutdown(1);
});
process.on('uncaughtException', (err) => {
  console.error('[platform-api] Uncaught exception:', err);
  shutdown(1);
});