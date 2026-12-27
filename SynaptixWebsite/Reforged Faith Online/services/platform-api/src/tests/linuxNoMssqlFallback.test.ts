import assert from 'node:assert/strict';
import test from 'node:test';
import { loadEnvironment } from '../configuration/environment.js';
import { ItemCodeDecoder } from '../game-integration/itemCodeDecoder.js';
import { MssqlAoP415GameDriver } from '../game-integration/mssqlGameDriver.js';
import { ServerDisplayReader } from '../game-integration/serverDisplayReader.js';

const TEST_JWT_SECRET = 'linux-nomssql-test-secret-0123456789-abcdefghij';

test('synaptix driver on Linux without RF_MSSQL_PASSWORD never spawns sqlcmd and degrades reads gracefully', async () => {
  const env = loadEnvironment({
    NODE_ENV: 'test',
    JWT_SECRET: TEST_JWT_SECRET,
    RF_GAME_DRIVER: 'synaptix',
    RF_ALLOW_LIVE_WRITES: 'true',
    RF_MSSQL_HOST: '127.0.0.1',
    RF_MSSQL_USER: '',
    RF_MSSQL_PASSWORD: '',
  });

  const driver = new MssqlAoP415GameDriver(
    env,
    new ItemCodeDecoder(env.CATALOG_DIR),
    new ServerDisplayReader(''),
    undefined,
    undefined,
    'linux',
  );

  try {
    assert.deepEqual(await driver.getCharactersByAccount(1001), []);
    assert.equal(await driver.getCharacterDetails(1001, 1), null);
    assert.equal(await driver.getPublicCharacterArmory('Aurelia'), null);
    assert.deepEqual(await driver.lookupCharacters('Aurelia'), []);
    assert.deepEqual(await driver.getLeaderboards('level', 10), []);

    await assert.rejects(
      () => driver.unstuckCharacterToHq(1001, 1),
      (err: unknown) =>
        Boolean(
          err &&
            typeof err === 'object' &&
            'statusCode' in err &&
            (err as { statusCode: number }).statusCode === 503 &&
            'code' in err &&
            (err as { code: string }).code === 'GAME_DB_UNAVAILABLE',
        ),
    );
  } finally {
    await driver.close();
  }
});
