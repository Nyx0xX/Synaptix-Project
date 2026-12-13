import type { PatchProgress } from '../types/ipc';

const FILES = ['Data/Maps/ether_gate.map', 'Data/Textures/lobby_sky.dds', 'Synaptix/Synaptix.dll', 'System/R3Engine.dll'];
const TOTAL = 24;

/** Walks checking → downloading → idle. `?patch=hold` freezes it mid-download for visual checks. */
export function startPatchSimulation(emit: (p: PatchProgress) => void): null {
  const hold = new URLSearchParams(location.search).get('patch') === 'hold';
  let pct = 0;
  emit({ phase: 'checking', percent: 0, file: '', done: 0, total: TOTAL, speedBps: 0, etaSec: 0 });
  setTimeout(() => {
    const timer = setInterval(() => {
      pct = hold ? 42 : Math.min(100, pct + 2.5);
      const done = Math.floor((pct / 100) * TOTAL);
      emit({
        phase: pct >= 100 ? 'idle' : 'downloading',
        percent: pct,
        file: FILES[done % FILES.length],
        done,
        total: TOTAL,
        speedBps: 3_400_000 + Math.sin(pct) * 600_000,
        etaSec: Math.round((100 - pct) * 0.4),
      });
      if (pct >= 100 || hold) clearInterval(timer);
    }, 280);
  }, 900);
  return null;
}
