import * as THREE from 'three';

export interface IdleRigProfile {
  breath?: number;
  sway?: number;
  wind?: number;
  flap?: number;
  flapSpeed?: number;
  armLife?: number;
  /** Keep RF LOBBYSTAND Biped clavicle/upperarm/forearm bones 100% untouched. */
  preserveArms?: boolean;
}

const _euler = new THREE.Euler();
const _quat = new THREE.Quaternion();

/**
 * Procedural Bip01 skeletal idle animation rig for RF Online 4.15 character
 * and Animus models that ship without embedded glTF animation clips.
 * Features organic multi-harmonic respiration, head stabilization, feathered
 * wing buoyancy, and layered Ether wind turbulence.
 */
export class IdleRig {
  private readonly profile: Required<IdleRigProfile>;
  private readonly spine: THREE.Bone[] = [];
  private readonly pony: THREE.Bone[] = [];
  private readonly skirt: THREE.Bone[] = [];
  private readonly wing: THREE.Bone[] = [];
  private readonly tail: THREE.Bone[] = [];
  private readonly horn: THREE.Bone[] = [];
  private readonly arm: THREE.Bone[] = [];
  private neck: THREE.Bone | null = null;
  private head: THREE.Bone | null = null;
  private readonly rest = new Map<THREE.Bone, THREE.Quaternion>();
  private readonly phase = Math.random() * Math.PI * 2;

  constructor(root: THREE.Object3D, profile: IdleRigProfile = {}) {
    this.profile = {
      breath: profile.breath ?? 1,
      sway: profile.sway ?? 1,
      wind: profile.wind ?? 1,
      flap: profile.flap ?? 0.6,
      flapSpeed: profile.flapSpeed ?? 1.0,
      armLife: profile.preserveArms ? 0 : (profile.armLife ?? 1),
      preserveArms: profile.preserveArms ?? false,
    };

    root.traverse((obj) => {
      if (!(obj instanceof THREE.Bone)) return;
      const name = (obj.name || '').toLowerCase();
      if (name.includes('nub')) return;

      let bucket: THREE.Bone[] | null = null;
      if (name.includes('ponytail')) bucket = this.pony;
      else if (name.includes('skirt')) bucket = this.skirt;
      else if (name.includes('wing') || name.includes('shield')) bucket = this.wing;
      else if (name.includes('horn')) bucket = this.horn;
      else if (name.includes('tail')) bucket = this.tail;
      else if (name.includes('spine')) bucket = this.spine;
      else if (/\bneck\b|neck/.test(name)) {
        this.neck = obj;
        this.rest.set(obj, obj.quaternion.clone());
        return;
      } else if (/head$/.test(name)) {
        this.head = obj;
        this.rest.set(obj, obj.quaternion.clone());
        return;
      } else if (
        !this.profile.preserveArms &&
        this.profile.armLife > 0 &&
        (name.includes('upperarm') || name.includes('forearm') || name.includes('clavicle'))
      ) {
        bucket = this.arm;
      }

      if (!bucket) return;
      bucket.push(obj);
      this.rest.set(obj, obj.quaternion.clone());
    });

    // Deepest spine joint first so respiration cascades upward organically.
    this.spine.sort((a, b) => a.name.length - b.name.length);
  }

  private apply(bone: THREE.Bone, x: number, y: number, z: number): void {
    const rest = this.rest.get(bone);
    if (!rest) return;
    _euler.set(x, y, z);
    _quat.setFromEuler(_euler);
    bone.quaternion.copy(rest).multiply(_quat);
  }

  /** Restores all driven bones cleanly to their rest quaternions (e.g. reduced-motion or pause). */
  public reset(): void {
    for (const [bone, quat] of this.rest) {
      bone.quaternion.copy(quat);
    }
  }

  public update(t: number): void {
    const p = this.profile;
    const T = t + this.phase;

    // Asymmetric inhale/exhale respiration curve with subtle lower-lung pause
    const breathCycle = T * 1.02;
    const breath = Math.sin(breathCycle) + 0.22 * Math.sin(breathCycle * 2.0 - 0.55);
    const gust = 0.85 + 0.25 * Math.sin(T * 0.37) + 0.12 * Math.sin(T * 0.89 + 1.4);

    for (let i = 0; i < this.spine.length; i++) {
      const b = this.spine[i]!;
      const lag = i * 0.18;
      const localBreath =
        Math.sin(breathCycle - lag) + 0.22 * Math.sin((breathCycle - lag) * 2.0 - 0.55);
      const weight = Math.max(0.45, 1 - i * 0.16);
      this.apply(
        b,
        localBreath * 0.0155 * p.breath * weight,
        Math.sin(T * 0.27 + i * 0.45) * 0.0085 * p.sway,
        Math.sin(T * 0.41 + i * 0.65) * 0.0115 * p.sway,
      );
    }

    if (this.neck) {
      this.apply(
        this.neck,
        Math.sin(T * 0.48) * 0.012 - breath * 0.004 * p.breath,
        Math.sin(T * 0.31) * 0.022 * p.sway,
        Math.sin(T * 0.23 + 0.4) * 0.008 * p.sway,
      );
    }
    if (this.head) {
      // Counter-balance chest respiration slightly so gaze feels poised and attentive
      this.apply(
        this.head,
        Math.sin(T * 0.44 + 1.2) * 0.018 - breath * 0.0075 * p.breath,
        (Math.sin(T * 0.29 + 0.7) * 0.044 + Math.sin(T * 0.13 + 2.1) * 0.016) * p.sway,
        Math.sin(T * 0.25) * 0.014 * p.sway,
      );
    }

    if (p.wind > 0) {
      const w = p.wind * gust;
      for (let i = 0; i < this.pony.length; i++) {
        const b = this.pony[i]!;
        const lag = i * 0.58;
        this.apply(
          b,
          (-0.08 + Math.sin(T * 2.05 - lag) * 0.072 + Math.sin(T * 3.6 - lag * 1.4) * 0.022) * w,
          Math.sin(T * 1.28 - lag * 0.7) * 0.04 * w,
          (Math.sin(T * 1.72 - lag * 1.1) * 0.064 + Math.cos(T * 2.9 - lag) * 0.018) * w,
        );
      }

      for (let i = 0; i < this.skirt.length; i++) {
        const b = this.skirt[i]!;
        const lag = i * 0.65;
        this.apply(
          b,
          (0.016 + Math.sin(T * 1.38 - lag) * 0.046 + Math.sin(T * 2.7 - lag) * 0.012) * w,
          0,
          Math.sin(T * 1.08 - lag * 0.8) * 0.034 * w,
        );
      }
    }

    if (p.flap > 0) {
      const fs = p.flapSpeed;
      const a = p.flap;
      for (let i = 0; i < this.wing.length; i++) {
        const b = this.wing[i]!;
        const lag = i * 0.42;
        const primary = Math.sin(T * 0.96 * fs - lag);
        const feather = Math.sin(T * 1.92 * fs - lag * 1.3 + 0.6) * 0.24;
        this.apply(
          b,
          (primary * 0.052 + feather * 0.025) * a,
          (Math.sin(T * 0.62 * fs - lag * 0.7) * 0.064) * a,
          (Math.sin(T * 1.18 * fs - lag * 0.9) * 0.088 + feather * 0.032) * a,
        );
      }
    }

    for (let i = 0; i < this.horn.length; i++) {
      const b = this.horn[i]!;
      this.apply(b, Math.sin(T * 0.71 + i) * 0.026, 0, Math.sin(T * 0.57 + i * 0.7) * 0.03);
    }

    for (let i = 0; i < this.tail.length; i++) {
      const b = this.tail[i]!;
      const lag = i * 0.65;
      this.apply(
        b,
        Math.sin(T * 0.84 - lag) * 0.046,
        Math.sin(T * 0.62 - lag * 0.8) * 0.056,
        Math.sin(T * 1.15 - lag) * 0.018,
      );
    }

    if (!p.preserveArms && p.armLife > 0) {
      const a = p.armLife;
      for (let i = 0; i < this.arm.length; i++) {
        const b = this.arm[i]!;
        this.apply(
          b,
          Math.sin(T * 0.64 + i * 1.3) * 0.011 * a,
          Math.sin(T * 0.46 + i * 0.85) * 0.013 * a,
          (breath * 0.0085 + Math.sin(T * 0.55 + i * 1.05) * 0.01) * a,
        );
      }
    }
  }
}
