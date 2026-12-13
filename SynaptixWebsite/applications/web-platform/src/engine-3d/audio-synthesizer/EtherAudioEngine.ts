/**
 * Procedural Web Audio API soundscape for Reforged Faith Online — Ether of Heaven.
 * Generates an arctic wind bed, Decem D-minor drone, summon riser, invocation bell chord,
 * and restrained metallic UI feedback without external audio files.
 */

export type AudioCameraMode = 'hero' | 'aerial';
export type AnimusAudioKey = 'isis' | 'paimon' | 'hecate' | 'inanna';

export const SUMMON_CHORD_ROOTS: Record<AnimusAudioKey, number> = {
  isis: 277.2,
  paimon: 146.8,
  hecate: 207.7,
  inanna: 246.9,
};

interface AudioBusNodes {
  wind: GainNode | null;
  windLP: BiquadFilterNode[];
  whistle: GainNode | null;
  hiss: GainNode | null;
  pad: GainNode | null;
  padLP: BiquadFilterNode | null;
  groan: GainNode | null;
}

export class EtherAudioEngine {
  private ctx: AudioContext | null = null;
  private master: GainNode | null = null;
  private comp: DynamicsCompressorNode | null = null;
  private noiseBuffer: AudioBuffer | null = null;
  private built = false;
  private disposed = false;
  private enabled = false;
  private mode: AudioCameraMode = 'hero';

  private readonly activeSources: AudioScheduledSourceNode[] = [];
  private readonly bus: AudioBusNodes = {
    wind: null,
    windLP: [],
    whistle: null,
    hiss: null,
    pad: null,
    padLP: null,
    groan: null,
  };

  public get isEnabled(): boolean {
    return this.enabled;
  }

  public get isBuilt(): boolean {
    return this.built;
  }

  private getNoiseBuffer(): AudioBuffer {
    if (this.noiseBuffer) return this.noiseBuffer;
    if (!this.ctx) throw new Error('AudioContext not initialized');

    const len = this.ctx.sampleRate * 5;
    const buf = this.ctx.createBuffer(1, len, this.ctx.sampleRate);
    const data = buf.getChannelData(0);
    let last = 0;
    for (let i = 0; i < len; i++) {
      const w = Math.random() * 2 - 1;
      last = (last + 0.021 * w) / 1.021;
      data[i] = last * 3.4;
    }
    this.noiseBuffer = buf;
    return buf;
  }

  private createNoiseSource(rate = 1, offset = 0): AudioBufferSourceNode {
    if (!this.ctx) throw new Error('AudioContext not initialized');
    const src = this.ctx.createBufferSource();
    src.buffer = this.getNoiseBuffer();
    src.loop = true;
    src.playbackRate.value = rate;
    src.start(0, offset);
    this.activeSources.push(src);
    return src;
  }

  private createLfo(
    freq: number,
    amount: number,
    target: AudioParam,
    shape: OscillatorType = 'sine',
  ): OscillatorNode {
    if (!this.ctx) throw new Error('AudioContext not initialized');
    const osc = this.ctx.createOscillator();
    osc.type = shape;
    osc.frequency.value = freq;
    const gain = this.ctx.createGain();
    gain.gain.value = amount;
    osc.connect(gain).connect(target);
    osc.start();
    this.activeSources.push(osc);
    return osc;
  }

  /** Lazily constructs the Web Audio graph on user gesture. */
  public build(): boolean {
    if (this.disposed) return false;
    if (this.built) return true;

    const AudioCtx =
      window.AudioContext ||
      (window as unknown as { webkitAudioContext?: typeof AudioContext }).webkitAudioContext;
    if (!AudioCtx) return false;

    this.ctx = new AudioCtx();

    // Soft limiter so summon chords never clip the storm bed.
    this.comp = this.ctx.createDynamicsCompressor();
    this.comp.threshold.value = -16;
    this.comp.knee.value = 24;
    this.comp.ratio.value = 4;
    this.comp.attack.value = 0.006;
    this.comp.release.value = 0.35;
    this.comp.connect(this.ctx.destination);

    this.master = this.ctx.createGain();
    this.master.gain.value = 0;
    this.master.connect(this.comp);

    // Wind bed: two decorrelated halves panned wide.
    const windSum = this.ctx.createGain();
    windSum.gain.value = 0.5;
    windSum.connect(this.master);
    this.bus.wind = windSum;
    this.bus.windLP = [];

    [-0.72, 0.72].forEach((pan, i) => {
      if (!this.ctx) return;
      const lp = this.ctx.createBiquadFilter();
      lp.type = 'lowpass';
      lp.frequency.value = 460;
      lp.Q.value = 0.8;
      this.bus.windLP.push(lp);

      this.createLfo(0.063 + i * 0.019, 300, lp.frequency);

      const swell = this.ctx.createGain();
      swell.gain.value = 0.62;
      this.createLfo(0.041 + i * 0.013, 0.3, swell.gain);

      const panner = this.ctx.createStereoPanner
        ? this.ctx.createStereoPanner()
        : this.ctx.createGain();
      if ('pan' in panner) {
        panner.pan.value = pan;
      }

      this.createNoiseSource(1 + i * 0.07, i * 2.3).connect(lp);
      lp.connect(swell).connect(panner).connect(windSum);
    });

    // Whistle: wind cutting across the platform's lattice.
    const whis = this.ctx.createBiquadFilter();
    whis.type = 'bandpass';
    whis.frequency.value = 1180;
    whis.Q.value = 11;
    this.createLfo(0.047, 430, whis.frequency);
    const whisGain = this.ctx.createGain();
    whisGain.gain.value = 0.006;
    this.createLfo(0.037, 0.0034, whisGain.gain);
    this.bus.whistle = whisGain;
    this.createNoiseSource(0.8, 1.1).connect(whis);
    whis.connect(whisGain).connect(this.master);

    // Ice crystals hissing past the lens.
    const hp = this.ctx.createBiquadFilter();
    hp.type = 'highpass';
    hp.frequency.value = 3600;
    const hiss = this.ctx.createGain();
    hiss.gain.value = 0.045;
    this.createLfo(0.055, 0.016, hiss.gain);
    this.bus.hiss = hiss;
    this.createNoiseSource(1.7, 3.4).connect(hp);
    hp.connect(hiss).connect(this.master);

    // Decem drone: D-minor pad, barely moving.
    const padGain = this.ctx.createGain();
    padGain.gain.value = 0.055;
    this.bus.pad = padGain;
    const padLP = this.ctx.createBiquadFilter();
    padLP.type = 'lowpass';
    padLP.frequency.value = 900;
    this.createLfo(0.012, 240, padLP.frequency);
    this.bus.padLP = padLP;
    padLP.connect(padGain).connect(this.master);

    [73.42, 110.0, 146.83, 220.0, 329.63].forEach((freq, i) => {
      if (!this.ctx) return;
      const osc = this.ctx.createOscillator();
      osc.type = i > 2 ? 'sine' : 'triangle';
      osc.frequency.value = freq * (1 + (i % 2 ? 0.0018 : -0.0015));
      const gain = this.ctx.createGain();
      gain.gain.value = 0.34 / (i + 1);
      this.createLfo(0.031 + i * 0.011, gain.gain.value * 0.7, gain.gain);
      osc.connect(gain).connect(padLP);
      osc.start();
      this.activeSources.push(osc);
    });

    // Structural groan under load.
    const groan = this.ctx.createOscillator();
    groan.type = 'sine';
    groan.frequency.value = 41;
    const groanG = this.ctx.createGain();
    groanG.gain.value = 0.03;
    this.createLfo(0.021, 0.016, groanG.gain);
    this.createLfo(0.009, 2.4, groan.frequency);
    groan.connect(groanG).connect(this.master);
    groan.start();
    this.activeSources.push(groan);
    this.bus.groan = groanG;

    this.built = true;
    this.setMode(this.mode, true);
    return true;
  }

  /** Adjusts wind exposure based on camera altitude ('hero' vs 'aerial'). */
  public setCameraMode(mode: AudioCameraMode, instant = false): void {
    this.setMode(mode, instant);
  }

  public setMode(mode: AudioCameraMode, instant = false): void {
    this.mode = mode;
    if (!this.ctx || !this.bus.wind || !this.bus.hiss || !this.bus.whistle || !this.bus.pad || !this.bus.groan) {
      return;
    }
    const t = this.ctx.currentTime;
    const dur = instant ? 0.01 : 2.4;
    const aerial = mode === 'aerial';
    const ramp = (param: AudioParam, value: number) => {
      param.cancelScheduledValues(t);
      param.setValueAtTime(param.value, t);
      param.linearRampToValueAtTime(value, t + dur);
    };

    this.bus.windLP.forEach((lp) => ramp(lp.frequency, aerial ? 760 : 460));
    ramp(this.bus.wind.gain, aerial ? 0.78 : 0.5);
    ramp(this.bus.hiss.gain, aerial ? 0.082 : 0.045);
    ramp(this.bus.whistle.gain, aerial ? 0.03 : 0.006);
    ramp(this.bus.pad.gain, aerial ? 0.034 : 0.055);
    ramp(this.bus.groan.gain, aerial ? 0.012 : 0.03);
  }

  public setEnabled(next: boolean): boolean {
    if (this.disposed) return false;
    if (next && !this.build()) return false;
    if (!this.ctx || !this.master) {
      this.enabled = false;
      return false;
    }

    if (next && this.ctx.state === 'suspended') {
      void this.ctx.resume();
    }

    this.enabled = next;
    const now = this.ctx.currentTime;
    this.master.gain.cancelScheduledValues(now);
    this.master.gain.setValueAtTime(this.master.gain.value, now);
    this.master.gain.linearRampToValueAtTime(this.enabled ? 0.34 : 0, now + 1.3);
    return this.enabled;
  }

  public toggle(): boolean {
    return this.setEnabled(!this.enabled);
  }

  public suspend(): void {
    try {
      if (this.ctx && this.ctx.state === 'running') {
        void this.ctx.suspend().catch(() => undefined);
      }
    } catch {
      // Ignore suspend failures.
    }
  }

  public resume(): void {
    try {
      if (this.enabled && this.ctx && this.ctx.state === 'suspended') {
        void this.ctx.resume().catch(() => undefined);
      }
    } catch {
      // Ignore resume failures.
    }
  }

  /** Band-passed noise riser swelling into a summoning strike. */
  public playRiser(lead = 0.85): void {
    if (!this.ctx || !this.master || !this.enabled) return;
    const now = this.ctx.currentTime;
    const bp = this.ctx.createBiquadFilter();
    bp.type = 'bandpass';
    bp.Q.value = 5;
    bp.frequency.setValueAtTime(320, now);
    bp.frequency.exponentialRampToValueAtTime(4200, now + lead);

    const g = this.ctx.createGain();
    g.gain.setValueAtTime(0.0001, now);
    g.gain.exponentialRampToValueAtTime(0.14, now + lead * 0.92);
    g.gain.exponentialRampToValueAtTime(0.0001, now + lead + 0.3);

    const src = this.ctx.createBufferSource();
    src.buffer = this.getNoiseBuffer();
    src.loop = true;
    src.playbackRate.value = 1.25;
    src.connect(bp).connect(g).connect(this.master);
    src.start(now, 0.4);
    src.stop(now + lead + 0.4);
  }

  /** Bell-like invocation chord struck on Animus summon. */
  public playSummonChord(root = 220): void {
    if (!this.ctx || !this.master || !this.enabled) return;
    const now = this.ctx.currentTime;

    [1, 1.5, 2, 3].forEach((mul, i) => {
      if (!this.ctx || !this.master) return;
      const osc = this.ctx.createOscillator();
      osc.type = i === 0 ? 'triangle' : 'sine';
      osc.frequency.value = root * mul;
      const g = this.ctx.createGain();
      g.gain.setValueAtTime(0, now);
      g.gain.linearRampToValueAtTime(0.14 / (i + 1), now + 0.03 + i * 0.015);
      g.gain.exponentialRampToValueAtTime(0.0001, now + 2.6 + i * 0.3);
      osc.connect(g).connect(this.master);
      osc.start(now);
      osc.stop(now + 3.2);
    });

    // Detuned upper partials for bell sustain.
    [4.04, 5.96, 8.08].forEach((mul, i) => {
      if (!this.ctx || !this.master) return;
      const osc = this.ctx.createOscillator();
      osc.type = 'sine';
      osc.frequency.value = root * mul;
      const g = this.ctx.createGain();
      g.gain.setValueAtTime(0, now);
      g.gain.linearRampToValueAtTime(0.028 / (i + 1), now + 0.12 + i * 0.06);
      g.gain.exponentialRampToValueAtTime(0.0001, now + 4.4 + i * 0.6);
      osc.connect(g).connect(this.master);
      osc.start(now);
      osc.stop(now + 5.2);
    });

    // Sub impact under the chord.
    const sub = this.ctx.createOscillator();
    sub.type = 'sine';
    sub.frequency.setValueAtTime(90, now);
    sub.frequency.exponentialRampToValueAtTime(38, now + 0.7);
    const sg = this.ctx.createGain();
    sg.gain.setValueAtTime(0.3, now);
    sg.gain.exponentialRampToValueAtTime(0.0001, now + 1.3);
    sub.connect(sg).connect(this.master);
    sub.start(now);
    sub.stop(now + 1.4);
  }

  public playAnimusChord(key: AnimusAudioKey): void {
    this.playSummonChord(SUMMON_CHORD_ROOTS[key] ?? 220);
  }

  /** Restrained struck-metal UI feedback. */
  public playBlip(freq = 2100, level = 0.03, decay = 0.09): void {
    if (!this.ctx || !this.master || !this.enabled) return;
    const now = this.ctx.currentTime;
    const osc = this.ctx.createOscillator();
    osc.type = 'triangle';
    osc.frequency.setValueAtTime(freq, now);
    osc.frequency.exponentialRampToValueAtTime(freq * 0.72, now + decay);

    const bp = this.ctx.createBiquadFilter();
    bp.type = 'bandpass';
    bp.frequency.value = freq;
    bp.Q.value = 2.2;

    const g = this.ctx.createGain();
    g.gain.setValueAtTime(level, now);
    g.gain.exponentialRampToValueAtTime(0.0001, now + decay);

    osc.connect(bp).connect(g).connect(this.master);
    osc.start(now);
    osc.stop(now + decay + 0.02);
  }

  public playTick(): void {
    this.playBlip(2450, 0.016, 0.055);
  }

  public playPress(): void {
    this.playBlip(1560, 0.038, 0.13);
  }

  /** Ultra-subtle brushed-metal hover micro-tick, gated behind audioEnabled. */
  public playHover(): void {
    if (!this.ctx || !this.master || !this.enabled) return;
    this.playBlip(2850, 0.009, 0.035);
  }

  /** Restrained metallic fifth chime on tab/portal switch, gated behind audioEnabled. */
  public playTabSwitch(): void {
    if (!this.ctx || !this.master || !this.enabled) return;
    this.playBlip(1320, 0.02, 0.085);
    const now = this.ctx.currentTime;
    const osc = this.ctx.createOscillator();
    osc.type = 'sine';
    osc.frequency.setValueAtTime(1980, now + 0.018);
    const g = this.ctx.createGain();
    g.gain.setValueAtTime(0.0001, now);
    g.gain.linearRampToValueAtTime(0.014, now + 0.025);
    g.gain.exponentialRampToValueAtTime(0.0001, now + 0.12);
    osc.connect(g).connect(this.master);
    osc.start(now + 0.018);
    osc.stop(now + 0.14);
  }

  /** Crystalline Talic resonance chime scaled by upgrade tier (+0..+7), gated behind audioEnabled. */
  public playTalicChime(tier: number): void {
    if (!this.ctx || !this.master || !this.enabled) return;
    const clamped = Math.max(0, Math.min(7, Math.round(tier)));
    const now = this.ctx.currentTime;
    const baseFreq = 523.25 * (1 + clamped * 0.075);
    const partials = clamped >= 4 ? [1, 1.5, 2.02] : [1, 1.5];

    partials.forEach((mul, idx) => {
      if (!this.ctx || !this.master) return;
      const osc = this.ctx.createOscillator();
      osc.type = idx === 0 ? 'triangle' : 'sine';
      osc.frequency.setValueAtTime(baseFreq * mul, now + idx * 0.015);
      const g = this.ctx.createGain();
      const peak = (0.026 + clamped * 0.002) / (idx + 1);
      g.gain.setValueAtTime(0.0001, now + idx * 0.015);
      g.gain.linearRampToValueAtTime(peak, now + idx * 0.015 + 0.012);
      g.gain.exponentialRampToValueAtTime(0.0001, now + 0.24 + clamped * 0.03 + idx * 0.04);
      osc.connect(g).connect(this.master);
      osc.start(now + idx * 0.015);
      osc.stop(now + 0.52);
    });
  }

  /** Stops all active oscillators/sources and closes the AudioContext. */
  public dispose(): void {
    if (this.disposed) return;
    this.disposed = true;
    this.enabled = false;
    this.built = false;

    for (const src of this.activeSources) {
      try {
        src.stop();
      } catch {
        // Ignore already-stopped nodes.
      }
      try {
        src.disconnect();
      } catch {
        // Ignore already-disconnected nodes.
      }
    }
    this.activeSources.length = 0;

    try {
      this.master?.disconnect();
      this.comp?.disconnect();
    } catch {
      // Ignore disconnect errors.
    }

    if (this.ctx && this.ctx.state !== 'closed') {
      void this.ctx.close().catch(() => undefined);
    }

    this.ctx = null;
    this.master = null;
    this.comp = null;
    this.noiseBuffer = null;
    this.bus.wind = null;
    this.bus.windLP = [];
    this.bus.whistle = null;
    this.bus.hiss = null;
    this.bus.pad = null;
    this.bus.padLP = null;
    this.bus.groan = null;
  }
}
