import { createPlatformApp } from './app.js';
import { env } from './configuration/environment.js';
import { enforceStartupLicenseGate } from './security/synaptixLicense.js';

async function bootstrap(): Promise<void> {
  try {
    await enforceStartupLicenseGate(env);
  } catch (err) {
    console.error(
      '[platform-api] Startup aborted by SynaptixLicense gate:',
      err instanceof Error ? err.message : err,
    );
    process.exit(1);
  }

  const ctx = createPlatformApp();

  const server = ctx.app.listen(ctx.env.PORT, ctx.env.HOST, () => {
    console.log(
      `[platform-api] Listening on http://${ctx.env.HOST}:${ctx.env.PORT} (driver=${ctx.gameGateway.driverName}, readOnly=${ctx.gameGateway.isReadOnly()})`,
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
        await ctx.close?.();
      } catch (err) {
        console.error('[platform-api] Error during graceful shutdown:', err);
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
}

void bootstrap().catch((err) => {
  console.error('[platform-api] Fatal startup error:', err);
  process.exit(1);
});