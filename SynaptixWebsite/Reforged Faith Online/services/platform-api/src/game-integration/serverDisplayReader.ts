import fs from 'node:fs';

export interface ServerDisplaySnapshot {
  available: boolean;
  sourcePath: string;
  service: {
    open: boolean;
    service: boolean;
    maxUser: number;
    limUser: number;
  };
  user: {
    total: number;
    bellato: number;
    cora: number;
    accretia: number;
  };
  performance: {
    mainFps: number;
    dbFps: number;
    dbWaitWork: number;
  };
  maps: Record<string, number>;
}

const DEFAULT_SNAPSHOT = (sourcePath: string): ServerDisplaySnapshot => ({
  available: false,
  sourcePath,
  service: {
    open: true,
    service: true,
    maxUser: 2532,
    limUser: 1337,
  },
  user: {
    total: 0,
    bellato: 0,
    cora: 0,
    accretia: 0,
  },
  performance: {
    mainFps: 0,
    dbFps: 15,
    dbWaitWork: 0,
  },
  maps: {},
});

export class ServerDisplayReader {
  private readonly iniPath: string;

  constructor(iniPath: string) {
    this.iniPath = iniPath;
  }

  public read(): ServerDisplaySnapshot {
    if (!fs.existsSync(this.iniPath)) {
      return DEFAULT_SNAPSHOT(this.iniPath);
    }

    try {
      const content = fs.readFileSync(this.iniPath, 'utf8');
      return this.parseIni(content);
    } catch {
      return DEFAULT_SNAPSHOT(this.iniPath);
    }
  }

  private parseIni(content: string): ServerDisplaySnapshot {
    const sections: Record<string, Record<string, string>> = {};
    let currentSection = '';

    for (const rawLine of content.split(/\r?\n/)) {
      const line = rawLine.trim();
      if (!line || line.startsWith(';') || line.startsWith('#')) continue;

      if (line.startsWith('[') && line.endsWith(']')) {
        currentSection = line.slice(1, -1).trim().toUpperCase();
        sections[currentSection] ??= {};
        continue;
      }

      const eqIndex = line.indexOf('=');
      if (eqIndex <= 0 || !currentSection) continue;
      const key = line.slice(0, eqIndex).trim();
      const val = line.slice(eqIndex + 1).trim();
      sections[currentSection]![key] = val;
    }

    const svc = sections['SERVICE'] ?? {};
    const usr = sections['USER'] ?? {};
    const perf = sections['PERFORMANCE'] ?? {};
    const rawMap = sections['MAP'] ?? {};

    const maps: Record<string, number> = {};
    for (const [key, val] of Object.entries(rawMap)) {
      if (key === 'MapNum') continue;
      const parsed = Number(val);
      if (Number.isFinite(parsed)) {
        maps[key] = parsed;
      }
    }

    return {
      available: true,
      sourcePath: this.iniPath,
      service: {
        open: (svc['Open'] ?? '1') === '1',
        service: (svc['Service'] ?? '1') === '1',
        maxUser: Number(svc['Max_User'] ?? 2532) || 2532,
        limUser: Number(svc['Lim_User'] ?? 1337) || 1337,
      },
      user: {
        total: Number(usr['UserNum'] ?? 0) || 0,
        bellato: Number(usr['B_Num'] ?? 0) || 0,
        cora: Number(usr['C_Num'] ?? 0) || 0,
        accretia: Number(usr['A_Num'] ?? 0) || 0,
      },
      performance: {
        mainFps: Number(perf['MainFPS'] ?? 0) || 0,
        dbFps: Number(perf['DBFPS'] ?? 15) || 15,
        dbWaitWork: Number(perf['DBWaitWork'] ?? 0) || 0,
      },
      maps,
    };
  }
}
