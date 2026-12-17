/**
 * Procedural Web Audio API soundscape for Reforged Faith Online — Ether of Heaven & Cauldron of Ash.
 * Generates dual-theme arctic/volcanic ambient beds, Decem D-minor drone, crystalline dais hum,
 * movement-reactive wind/hover layers, summon risers, invocation bell chords, exploration SFX,
 * and restrained metallic UI feedback without external audio files.
 */

export type AudioCameraMode = 'hero' | 'aerial';
export type AnimusAudioKey = 'isis' | 'paimon' | 'hecate' | 'inanna';
export type AudioThemeId = 'ether-of-heaven' | 'cauldron-of-ash';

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
  dais: GainNode | null;
  daisProx: GainNode | null;
  daisLP: BiquadFilterNode | null;
  volcanicRumble: GainNode | null;
  volcanicLP: BiquadFilterNode | null;
  emberCrackle: GainNode | null;
  moveWindGain: GainNode | null;
  moveWindBP: BiquadFilterNode | null;
  hoverShimmer: GainNode | null;
}

export class EtherAudioEngine {
  private ctx: AudioContext | null = null;
  private master: GainNode | null = null;
  private comp: DynamicsCompressorNode | null = null;
  private noiseBuffer: AudioBuffer | null = null;
  private crackleBuffer: AudioBuffer | null = null;
  private built = false;
  private disposed = false;
  private enabled = false;
  private mode: AudioCameraMode = 'hero';
  private theme: AudioThemeId = 'ether-of-heaven';

  private lastMoveSpeed = 0;
  private lastHovering = false;
  private lastDaisProximity = 1;

  private readonly activeSources: AudioScheduledSourceNode[] = [];
  private readonly bus: AudioBusNodes = {
    wind: null,
    windLP: [],
    whistle: null,
    hiss: null,
    pad: null,
    padLP: null,
    groan: null,
    dais: null,
    daisProx: null,
    daisLP: null,
    volcanicRumble: null,
    volcanicLP: null,
    emberCrackle: null,
    moveWindGain: null,
    moveWindBP: null,
    hoverShimmer: null,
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

  /** Procedural sparse ember/cinder crackle buffer for Cauldron of Ash. */
  private getCrackleBuffer(): AudioBuffer {
    if (this.crackleBuffer) return this.crackleBuffer;
    if (!this.ctx) throw new Error('AudioContext not initialized');

    const sampleRate = this.ctx.sampleRate;
    const len = sampleRate * 4;
    const buf = this.ctx.createBuffer(1, len, sampleRate);
    const data = buf.getChannelData(0);

    // Scatter delicate micro-cinder pops with short exponential tails.
    const popCount = 84;
    for (let p = 0; p < popCount; p++) {
      const start = Math.floor(Math.random() * (len - 256));
      const amp = 0.18 + Math.random() * 0.65;
      const decaySamples = Math.floor(18 + Math.random() * 95);
      const polarity = Math.random() > 0.5 ? 1 : -1;
      for (let j = 0; j < decaySamples && start + j < len; j++) {
        const env = Math.exp((-j / decaySamples) * 5.2);
        const grit = (Math.random() * 2 - 1) * 0.55 + polarity * 0.45;
        data[start + j] = (data[start + j] ?? 0) + grit * amp * env;
      }
    }

    // Clamp softly to avoid clipping inside the buffer.
    for (let i = 0; i < len; i++) {
      const v = data[i] ?? 0;
      if (v > 0.95) data[i] = 0.95;
      else if (v < -0.95) data[i] = -0.95;
    }

    this.crackleBuffer = buf;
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

    // Crystalline dais harmonic hum: soft shimmering D-minor fifth, ducked when exploring far away.
    const daisLP = this.ctx.createBiquadFilter();
    daisLP.type = 'lowpass';
    daisLP.frequency.value = 2600;
    daisLP.Q.value = 0.7;
    this.bus.daisLP = daisLP;

    const daisGain = this.ctx.createGain();
    daisGain.gain.value = 0.036;
    this.bus.dais = daisGain;

    const daisProx = this.ctx.createGain();
    daisProx.gain.value = 1;
    this.bus.daisProx = daisProx;

    daisLP.connect(daisGain).connect(daisProx).connect(this.master);

    [293.66, 440.0, 587.33, 880.0].forEach((freq, i) => {
      if (!this.ctx) return;
      const osc = this.ctx.createOscillator();
      osc.type = 'sine';
      osc.frequency.value = freq * (1 + (i % 2 ? 0.0022 : -0.0019));
      const shimmer = this.ctx.createGain();
      const base = i < 2 ? 0.28 : 0.11 / (i - 1);
      shimmer.gain.value = base;
      this.createLfo(0.08 + i * 0.031, base * 0.35, shimmer.gain);
      osc.connect(shimmer).connect(daisLP);
      osc.start();
      this.activeSources.push(osc);
    });

    // Volcanic deep basalt magma rumble (initialized at gain 0 for v1, crossfaded in for v2).
    const volcanicLP = this.ctx.createBiquadFilter();
    volcanicLP.type = 'lowpass';
    volcanicLP.frequency.value = 95;
    volcanicLP.Q.value = 1.6;
    this.createLfo(0.067, 26, volcanicLP.frequency);
    this.bus.volcanicLP = volcanicLP;

    const volcanicSwell = this.ctx.createGain();
    volcanicSwell.gain.value = 0.82;
    this.createLfo(0.033, 0.22, volcanicSwell.gain);

    const volcanicBus = this.ctx.createGain();
    volcanicBus.gain.value = 0;
    this.bus.volcanicRumble = volcanicBus;

    this.createNoiseSource(0.42, 0.7).connect(volcanicLP);
    volcanicLP.connect(volcanicSwell).connect(volcanicBus).connect(this.master);

    [36.71, 55.0].forEach((freq, i) => {
      if (!this.ctx) return;
      const sub = this.ctx.createOscillator();
      sub.type = i === 0 ? 'sine' : 'triangle';
      sub.frequency.value = freq;
      this.createLfo(0.017 + i * 0.009, 1.4, sub.frequency);
      const subGain = this.ctx.createGain();
      subGain.gain.value = i === 0 ? 0.24 : 0.08;
      this.createLfo(0.043 + i * 0.015, subGain.gain.value * 0.45, subGain.gain);
      sub.connect(subGain).connect(volcanicBus);
      sub.start();
      this.activeSources.push(sub);
    });

    // Delicate ember crackle layer (initialized at gain 0 for v1, crossfaded in for v2).
    const emberBP = this.ctx.createBiquadFilter();
    emberBP.type = 'bandpass';
    emberBP.frequency.value = 3400;
    emberBP.Q.value = 1.1;
    this.createLfo(0.11, 720, emberBP.frequency);

    const emberSwell = this.ctx.createGain();
    emberSwell.gain.value = 0.85;
    this.createLfo(0.071, 0.25, emberSwell.gain);

    const emberBus = this.ctx.createGain();
    emberBus.gain.value = 0;
    this.bus.emberCrackle = emberBus;

    const crackleSrc = this.ctx.createBufferSource();
    crackleSrc.buffer = this.getCrackleBuffer();
    crackleSrc.loop = true;
    crackleSrc.playbackRate.value = 0.94;
    crackleSrc.start(0, 0.3);
    this.activeSources.push(crackleSrc);
    crackleSrc.connect(emberBP).connect(emberSwell).connect(emberBus).connect(this.master);

    // Movement-reactive wind rush layer (modulated via setMovementSpeed).
    const moveWindBP = this.ctx.createBiquadFilter();
    moveWindBP.type = 'bandpass';
    moveWindBP.frequency.value = 540;
    moveWindBP.Q.value = 1.4;
    this.bus.moveWindBP = moveWindBP;

    const moveWindGain = this.ctx.createGain();
    moveWindGain.gain.value = 0;
    this.bus.moveWindGain = moveWindGain;

    this.createNoiseSource(1.32, 1.8).connect(moveWindBP);
    moveWindBP.connect(moveWindGain).connect(this.master);

    // Airy wing shimmer layer while hovering in Explore Mode.
    const hoverAirBP = this.ctx.createBiquadFilter();
    hoverAirBP.type = 'bandpass';
    hoverAirBP.frequency.value = 2650;
    hoverAirBP.Q.value = 2.8;
    this.createLfo(0.19, 320, hoverAirBP.frequency);

    const hoverBus = this.ctx.createGain();
    hoverBus.gain.value = 0;
    this.bus.hoverShimmer = hoverBus;

    const hoverAirGain = this.ctx.createGain();
    hoverAirGain.gain.value = 0.48;
    this.createNoiseSource(1.55, 2.7).connect(hoverAirBP);
    hoverAirBP.connect(hoverAirGain).connect(hoverBus).connect(this.master);

    [587.33, 880.0].forEach((freq, i) => {
      if (!this.ctx) return;
      const osc = this.ctx.createOscillator();
      osc.type = 'sine';
      osc.frequency.value = freq * (i === 0 ? 1.001 : 0.9985);
      const g = this.ctx.createGain();
      g.gain.value = i === 0 ? 0.18 : 0.12;
      this.createLfo(0.24 + i * 0.09, g.gain.value * 0.4, g.gain);
      osc.connect(g).connect(hoverBus);
      osc.start();
      this.activeSources.push(osc);
    });

    this.built = true;
    this.applyAmbientMix(0.01);
    return true;
  }

  /** Applies combined camera mode + sanctuary theme crossfade targets cleanly. */
  private applyAmbientMix(dur: number): void {
    if (
      !this.ctx ||
      !this.bus.wind ||
      !this.bus.hiss ||
      !this.bus.whistle ||
      !this.bus.pad ||
      !this.bus.padLP ||
      !this.bus.groan ||
      !this.bus.dais ||
      !this.bus.daisLP ||
      !this.bus.volcanicRumble ||
      !this.bus.emberCrackle
    ) {
      return;
    }

    const t = this.ctx.currentTime;
    const aerial = this.mode === 'aerial';
    const isAsh = this.theme === 'cauldron-of-ash';

    const ramp = (param: AudioParam, value: number) => {
      param.cancelScheduledValues(t);
      param.setValueAtTime(param.value, t);
      param.linearRampToValueAtTime(value, t + dur);
    };

    const windCutoff = isAsh ? (aerial ? 440 : 280) : aerial ? 760 : 460;
    this.bus.windLP.forEach((lp) => ramp(lp.frequency, windCutoff));
    ramp(this.bus.wind.gain, isAsh ? (aerial ? 0.56 : 0.36) : aerial ? 0.78 : 0.5);
    ramp(this.bus.hiss.gain, isAsh ? (aerial ? 0.018 : 0.008) : aerial ? 0.082 : 0.045);
    ramp(this.bus.whistle.gain, isAsh ? (aerial ? 0.008 : 0.0035) : aerial ? 0.03 : 0.006);
    ramp(this.bus.pad.gain, isAsh ? (aerial ? 0.044 : 0.068) : aerial ? 0.034 : 0.055);
    ramp(this.bus.padLP.frequency, isAsh ? (aerial ? 520 : 410) : aerial ? 1020 : 900);
    ramp(this.bus.groan.gain, isAsh ? (aerial ? 0.024 : 0.046) : aerial ? 0.012 : 0.03);
    ramp(this.bus.dais.gain, isAsh ? (aerial ? 0.018 : 0.03) : aerial ? 0.022 : 0.036);
    ramp(this.bus.daisLP.frequency, isAsh ? 1550 : 2600);
    ramp(this.bus.volcanicRumble.gain, isAsh ? (aerial ? 0.14 : 0.24) : 0);
    ramp(this.bus.emberCrackle.gain, isAsh ? (aerial ? 0.032 : 0.055) : 0);
  }

  /** Adjusts wind exposure based on camera altitude ('hero' vs 'aerial'). */
  public setCameraMode(mode: AudioCameraMode, instant = false): void {
    this.setMode(mode, instant);
  }

  public setMode(mode: AudioCameraMode, instant = false): void {
    this.mode = mode;
    if (!this.ctx || !this.built) return;
    this.applyAmbientMix(instant ? 0.01 : 2.4);
  }

  /** Smoothly crossfades between Ether of Heaven (v1) and Cauldron of Ash (v2). */
  public setTheme(theme: AudioThemeId, instant = false): void {
    this.theme = theme;
    if (!this.ctx || !this.built) return;
    this.applyAmbientMix(instant ? 0.02 : 1.8);
  }

  /**
   * Frame-safe dynamic modulation for Playable Explore Mode.
   * Modulates gliding/dashing wind rush, hovering wing shimmer, and crystalline dais proximity.
   */
  public setMovementSpeed(normalizedSpeed: number, hovering = false, daisProximity = 1): void {
    if (!this.ctx || !this.enabled || !this.built) return;
    if (!this.bus.moveWindGain || !this.bus.moveWindBP || !this.bus.hoverShimmer || !this.bus.daisProx) {
      return;
    }

    const speed = Number.isFinite(normalizedSpeed)
      ? Math.max(0, Math.min(1, normalizedSpeed))
      : 0;
    const prox = Number.isFinite(daisProximity)
      ? Math.max(0, Math.min(1, daisProximity))
      : 1;

    if (
      Math.abs(speed - this.lastMoveSpeed) <= 0.015 &&
      hovering === this.lastHovering &&
      Math.abs(prox - this.lastDaisProximity) <= 0.015
    ) {
      return;
    }

    this.lastMoveSpeed = speed;
    this.lastHovering = hovering;
    this.lastDaisProximity = prox;

    const now = this.ctx.currentTime;
    const isAsh = this.theme === 'cauldron-of-ash';

    // Wind rush + bandpass brightness scale smoothly with velocity.
    const targetRushGain = speed * speed * (isAsh ? 0.17 : 0.22);
    const targetRushFreq = (isAsh ? 380 : 540) + speed * (isAsh ? 1150 : 1650);
    this.bus.moveWindGain.gain.setTargetAtTime(targetRushGain, now, 0.09);
    this.bus.moveWindBP.frequency.setTargetAtTime(targetRushFreq, now, 0.1);

    // Airy wing shimmer while hovering.
    const targetHoverGain = hovering ? 0.048 + speed * 0.026 : 0;
    this.bus.hoverShimmer.gain.setTargetAtTime(targetHoverGain, now, 0.14);

    // Gently swell crystalline dais harmonic hum near the center dais, ducking far away.
    const targetDaisProx = 0.24 + prox * 0.76;
    this.bus.daisProx.gain.setTargetAtTime(targetDaisProx, now, 0.25);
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

  /** Snappy swept high-velocity crystalline whoosh + soft sub-thump on dash. */
  public playDash(): void {
    if (!this.ctx || !this.master || !this.enabled) return;
    const now = this.ctx.currentTime;

    // Swept high-velocity crystalline air whoosh.
    const bp = this.ctx.createBiquadFilter();
    bp.type = 'bandpass';
    bp.Q.value = 2.6;
    bp.frequency.setValueAtTime(420, now);
    bp.frequency.exponentialRampToValueAtTime(3400, now + 0.09);
    bp.frequency.exponentialRampToValueAtTime(780, now + 0.32);

    const whooshGain = this.ctx.createGain();
    whooshGain.gain.setValueAtTime(0.0001, now);
    whooshGain.gain.linearRampToValueAtTime(0.16, now + 0.028);
    whooshGain.gain.exponentialRampToValueAtTime(0.0001, now + 0.34);

    const src = this.ctx.createBufferSource();
    src.buffer = this.getNoiseBuffer();
    src.loop = true;
    src.playbackRate.value = 1.65;
    src.connect(bp).connect(whooshGain).connect(this.master);
    src.start(now, 0.9);
    src.stop(now + 0.38);

    // Subtle crystalline edge harmonic.
    const edge = this.ctx.createOscillator();
    edge.type = 'sine';
    edge.frequency.setValueAtTime(1174.66, now);
    edge.frequency.exponentialRampToValueAtTime(783.99, now + 0.16);
    const edgeGain = this.ctx.createGain();
    edgeGain.gain.setValueAtTime(0.0001, now);
    edgeGain.gain.linearRampToValueAtTime(0.024, now + 0.014);
    edgeGain.gain.exponentialRampToValueAtTime(0.0001, now + 0.18);
    edge.connect(edgeGain).connect(this.master);
    edge.start(now);
    edge.stop(now + 0.2);

    // Soft sub-thump impulse.
    const sub = this.ctx.createOscillator();
    sub.type = 'sine';
    sub.frequency.setValueAtTime(112, now);
    sub.frequency.exponentialRampToValueAtTime(42, now + 0.19);
    const subGain = this.ctx.createGain();
    subGain.gain.setValueAtTime(0.0001, now);
    subGain.gain.linearRampToValueAtTime(0.18, now + 0.012);
    subGain.gain.exponentialRampToValueAtTime(0.0001, now + 0.22);
    sub.connect(subGain).connect(this.master);
    sub.start(now);
    sub.stop(now + 0.25);
  }

  /** Airy upward harmonic wing lift shimmer on jump / hover engage. */
  public playJumpHover(): void {
    if (!this.ctx || !this.master || !this.enabled) return;
    const now = this.ctx.currentTime;

    // Soft upward air sweep.
    const bp = this.ctx.createBiquadFilter();
    bp.type = 'bandpass';
    bp.Q.value = 3.2;
    bp.frequency.setValueAtTime(1250, now);
    bp.frequency.exponentialRampToValueAtTime(3600, now + 0.28);

    const airGain = this.ctx.createGain();
    airGain.gain.setValueAtTime(0.0001, now);
    airGain.gain.linearRampToValueAtTime(0.075, now + 0.06);
    airGain.gain.exponentialRampToValueAtTime(0.0001, now + 0.36);

    const src = this.ctx.createBufferSource();
    src.buffer = this.getNoiseBuffer();
    src.loop = true;
    src.playbackRate.value = 1.45;
    src.connect(bp).connect(airGain).connect(this.master);
    src.start(now, 2.1);
    src.stop(now + 0.4);

    // Ascending D-minor fifth + octave harmonic wing shimmer.
    [587.33, 880.0, 1174.66].forEach((freq, i) => {
      if (!this.ctx || !this.master) return;
      const start = now + i * 0.038;
      const osc = this.ctx.createOscillator();
      osc.type = 'sine';
      osc.frequency.setValueAtTime(freq * 0.96, start);
      osc.frequency.exponentialRampToValueAtTime(freq * 1.02, start + 0.26);

      const g = this.ctx.createGain();
      g.gain.setValueAtTime(0.0001, start);
      g.gain.linearRampToValueAtTime(0.028 / (i + 1), start + 0.035);
      g.gain.exponentialRampToValueAtTime(0.0001, start + 0.38 + i * 0.05);

      osc.connect(g).connect(this.master);
      osc.start(start);
      osc.stop(start + 0.52);
    });
  }

  /** Resonant radial shockwave pulse: deep clean sub drop + luminous crystalline bell sweep. */
  public playEtherNova(): void {
    if (!this.ctx || !this.master || !this.enabled) return;
    const now = this.ctx.currentTime;

    // Deep clean radial sub drop.
    const sub = this.ctx.createOscillator();
    sub.type = 'sine';
    sub.frequency.setValueAtTime(118, now);
    sub.frequency.exponentialRampToValueAtTime(34, now + 0.85);
    const subGain = this.ctx.createGain();
    subGain.gain.setValueAtTime(0.0001, now);
    subGain.gain.linearRampToValueAtTime(0.28, now + 0.025);
    subGain.gain.exponentialRampToValueAtTime(0.0001, now + 1.25);
    sub.connect(subGain).connect(this.master);
    sub.start(now);
    sub.stop(now + 1.32);

    // Sweeping luminous air bloom.
    const bp = this.ctx.createBiquadFilter();
    bp.type = 'bandpass';
    bp.Q.value = 3.8;
    bp.frequency.setValueAtTime(280, now);
    bp.frequency.exponentialRampToValueAtTime(4200, now + 0.42);
    bp.frequency.exponentialRampToValueAtTime(1100, now + 1.4);

    const bloomGain = this.ctx.createGain();
    bloomGain.gain.setValueAtTime(0.0001, now);
    bloomGain.gain.linearRampToValueAtTime(0.11, now + 0.08);
    bloomGain.gain.exponentialRampToValueAtTime(0.0001, now + 1.5);

    const src = this.ctx.createBufferSource();
    src.buffer = this.getNoiseBuffer();
    src.loop = true;
    src.playbackRate.value = 1.35;
    src.connect(bp).connect(bloomGain).connect(this.master);
    src.start(now, 1.4);
    src.stop(now + 1.6);

    // Sweeping crystalline D-minor bell partials.
    [293.66, 440.0, 587.33, 698.46, 880.0, 1318.51].forEach((freq, i) => {
      if (!this.ctx || !this.master) return;
      const start = now + i * 0.028;
      const osc = this.ctx.createOscillator();
      osc.type = i === 0 ? 'triangle' : 'sine';
      osc.frequency.setValueAtTime(freq * (i % 2 ? 1.003 : 0.997), start);

      const g = this.ctx.createGain();
      g.gain.setValueAtTime(0.0001, start);
      g.gain.linearRampToValueAtTime(0.068 / (i + 1), start + 0.04 + i * 0.012);
      g.gain.exponentialRampToValueAtTime(0.0001, start + 1.85 + i * 0.22);

      osc.connect(g).connect(this.master);
      osc.start(start);
      osc.stop(start + 3.2);
    });
  }

  /** Ascending D-minor pentatonic/mystic harmonic chime for shards 1..5. */
  public playShardCollect(index: number): void {
    if (!this.ctx || !this.master || !this.enabled) return;
    const step = Math.max(1, Math.min(5, Math.round(index)));
    const now = this.ctx.currentTime;

    // D-minor pentatonic ascending tones: D5, F5, G5, A5, D6.
    const scaleRoots = [587.33, 698.46, 783.99, 880.0, 1174.66];
    const root = scaleRoots[step - 1] ?? 587.33;

    // Progressively richer harmonic partials as shards 1..5 are collected.
    const partials =
      step >= 5
        ? [1, 1.5, 2.0, 3.01, 4.02]
        : step >= 3
          ? [1, 1.5, 2.0, 2.99]
          : [1, 1.5, 2.0];

    partials.forEach((mul, i) => {
      if (!this.ctx || !this.master) return;
      const start = now + i * 0.022;
      const osc = this.ctx.createOscillator();
      osc.type = i === 0 ? 'triangle' : 'sine';
      osc.frequency.setValueAtTime(root * mul, start);

      const g = this.ctx.createGain();
      const peak = (0.055 + step * 0.006) / (i + 1);
      const tail = 0.68 + step * 0.14 + i * 0.12;
      g.gain.setValueAtTime(0.0001, start);
      g.gain.linearRampToValueAtTime(peak, start + 0.015);
      g.gain.exponentialRampToValueAtTime(0.0001, start + tail);

      osc.connect(g).connect(this.master);
      osc.start(start);
      osc.stop(start + tail + 0.08);
    });
  }

  /** Majestic, restrained 5/5 celebratory golden resonance chord (cathedral bell swell). */
  public playSanctuaryAwaken(): void {
    if (!this.ctx || !this.master || !this.enabled) return;
    const now = this.ctx.currentTime;

    // Warm resonant D2 foundation.
    const foundation = this.ctx.createOscillator();
    foundation.type = 'sine';
    foundation.frequency.setValueAtTime(73.42, now);
    const fGain = this.ctx.createGain();
    fGain.gain.setValueAtTime(0.0001, now);
    fGain.gain.linearRampToValueAtTime(0.16, now + 0.28);
    fGain.gain.exponentialRampToValueAtTime(0.0001, now + 4.4);
    foundation.connect(fGain).connect(this.master);
    foundation.start(now);
    foundation.stop(now + 4.5);

    // Golden D-add9 / cathedral resolution voicing: D3, A3, D4, E4, F#4, A4, D5, A5.
    const voicing = [146.83, 220.0, 293.66, 329.63, 369.99, 440.0, 587.33, 880.0];
    voicing.forEach((freq, i) => {
      if (!this.ctx || !this.master) return;
      const start = now + i * 0.065;
      const osc = this.ctx.createOscillator();
      osc.type = i < 2 ? 'triangle' : 'sine';
      osc.frequency.setValueAtTime(freq * (i % 2 ? 1.0018 : 0.9984), start);

      const g = this.ctx.createGain();
      const peak = 0.082 / (1 + i * 0.42);
      g.gain.setValueAtTime(0.0001, start);
      g.gain.linearRampToValueAtTime(peak, start + 0.16 + i * 0.03);
      g.gain.exponentialRampToValueAtTime(0.0001, start + 3.8 + i * 0.25);

      osc.connect(g).connect(this.master);
      osc.start(start);
      osc.stop(start + 5.9);
    });

    // Delicate golden cathedral upper shimmer.
    [1760.0, 2349.32].forEach((freq, i) => {
      if (!this.ctx || !this.master) return;
      const start = now + 0.24 + i * 0.11;
      const osc = this.ctx.createOscillator();
      osc.type = 'sine';
      osc.frequency.setValueAtTime(freq, start);
      const g = this.ctx.createGain();
      g.gain.setValueAtTime(0.0001, start);
      g.gain.linearRampToValueAtTime(0.015 / (i + 1), start + 0.35);
      g.gain.exponentialRampToValueAtTime(0.0001, start + 4.4);
      osc.connect(g).connect(this.master);
      osc.start(start);
      osc.stop(start + 4.6);
    });
  }

  /** Sleek dimensional resonance warp sweep on portal entry. */
  public playPortalEnter(): void {
    if (!this.ctx || !this.master || !this.enabled) return;
    const now = this.ctx.currentTime;

    // Dual detuned dimensional harmonic glide.
    [220.0, 329.63].forEach((startFreq, i) => {
      if (!this.ctx || !this.master) return;
      const osc = this.ctx.createOscillator();
      osc.type = i === 0 ? 'triangle' : 'sine';
      osc.frequency.setValueAtTime(startFreq, now);
      osc.frequency.exponentialRampToValueAtTime(startFreq * 2.5, now + 0.42);
      osc.frequency.exponentialRampToValueAtTime(startFreq * 1.5, now + 1.05);

      const bp = this.ctx.createBiquadFilter();
      bp.type = 'bandpass';
      bp.Q.value = 3.0;
      bp.frequency.setValueAtTime(startFreq * 1.4, now);
      bp.frequency.exponentialRampToValueAtTime(startFreq * 4.2, now + 0.48);
      bp.frequency.exponentialRampToValueAtTime(startFreq * 2.0, now + 1.05);

      const g = this.ctx.createGain();
      g.gain.setValueAtTime(0.0001, now);
      g.gain.linearRampToValueAtTime(i === 0 ? 0.085 : 0.055, now + 0.12);
      g.gain.exponentialRampToValueAtTime(0.0001, now + 1.12);

      osc.connect(bp).connect(g).connect(this.master);
      osc.start(now);
      osc.stop(now + 1.18);
    });

    // Silky bandpass air warp sweep.
    const warpBP = this.ctx.createBiquadFilter();
    warpBP.type = 'bandpass';
    warpBP.Q.value = 4.2;
    warpBP.frequency.setValueAtTime(320, now);
    warpBP.frequency.exponentialRampToValueAtTime(4400, now + 0.45);
    warpBP.frequency.exponentialRampToValueAtTime(1050, now + 1.0);

    const warpGain = this.ctx.createGain();
    warpGain.gain.setValueAtTime(0.0001, now);
    warpGain.gain.linearRampToValueAtTime(0.11, now + 0.14);
    warpGain.gain.exponentialRampToValueAtTime(0.0001, now + 1.05);

    const src = this.ctx.createBufferSource();
    src.buffer = this.getNoiseBuffer();
    src.loop = true;
    src.playbackRate.value = 1.4;
    src.connect(warpBP).connect(warpGain).connect(this.master);
    src.start(now, 0.5);
    src.stop(now + 1.12);

    // Clean sub pulse anchoring the transition.
    const sub = this.ctx.createOscillator();
    sub.type = 'sine';
    sub.frequency.setValueAtTime(86, now);
    sub.frequency.exponentialRampToValueAtTime(44, now + 0.65);
    const subGain = this.ctx.createGain();
    subGain.gain.setValueAtTime(0.0001, now);
    subGain.gain.linearRampToValueAtTime(0.16, now + 0.05);
    subGain.gain.exponentialRampToValueAtTime(0.0001, now + 0.85);
    sub.connect(subGain).connect(this.master);
    sub.start(now);
    sub.stop(now + 0.92);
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

    const nodesToDisconnect: Array<AudioNode | null> = [
      this.bus.wind,
      ...this.bus.windLP,
      this.bus.whistle,
      this.bus.hiss,
      this.bus.pad,
      this.bus.padLP,
      this.bus.groan,
      this.bus.dais,
      this.bus.daisProx,
      this.bus.daisLP,
      this.bus.volcanicRumble,
      this.bus.volcanicLP,
      this.bus.emberCrackle,
      this.bus.moveWindGain,
      this.bus.moveWindBP,
      this.bus.hoverShimmer,
      this.master,
      this.comp,
    ];

    for (const node of nodesToDisconnect) {
      if (!node) continue;
      try {
        node.disconnect();
      } catch {
        // Ignore disconnect errors.
      }
    }

    if (this.ctx && this.ctx.state !== 'closed') {
      void this.ctx.close().catch(() => undefined);
    }

    this.ctx = null;
    this.master = null;
    this.comp = null;
    this.noiseBuffer = null;
    this.crackleBuffer = null;
    this.lastMoveSpeed = 0;
    this.lastHovering = false;
    this.lastDaisProximity = 1;
    this.bus.wind = null;
    this.bus.windLP = [];
    this.bus.whistle = null;
    this.bus.hiss = null;
    this.bus.pad = null;
    this.bus.padLP = null;
    this.bus.groan = null;
    this.bus.dais = null;
    this.bus.daisProx = null;
    this.bus.daisLP = null;
    this.bus.volcanicRumble = null;
    this.bus.volcanicLP = null;
    this.bus.emberCrackle = null;
    this.bus.moveWindGain = null;
    this.bus.moveWindBP = null;
    this.bus.hoverShimmer = null;
  }
}
