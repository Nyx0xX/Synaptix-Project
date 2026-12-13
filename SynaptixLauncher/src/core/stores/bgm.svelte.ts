const KEY = 'synaptix.bgm.muted';

function read(): boolean {
  try { return localStorage.getItem(KEY) === '1'; } catch { return false; }
}

/** Launcher background music (the pack's optional `assets.bgm`); the mute choice is per viewer. */
class BgmStore {
  muted = $state(read());

  setMuted(value: boolean): void {
    this.muted = value;
    try { localStorage.setItem(KEY, value ? '1' : '0'); } catch { /* storage unavailable: choice lasts this session */ }
  }
}

export const bgm = new BgmStore();
