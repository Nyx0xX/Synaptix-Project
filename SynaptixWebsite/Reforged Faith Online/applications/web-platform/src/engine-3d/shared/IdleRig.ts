import * as THREE from 'three';

export interface IdleRigProfile {
  breath?: number;
  sway?: number;
  wind?: number;
  flap?: number;
  flapSpeed?: number;
  armLife?: number;
}

const _euler = new THREE.Euler();
const _quat = new THREE.Quaternion();

/**
 * Procedural Bip01 skeletal idle animation rig for RF Online 4.15 character
 * and Animus models that ship without embedded glTF animation clips.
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
      armLife: profile.armLife ?? 1,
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
        name.includes('upperarm') ||
        name.includes('forearm') ||
        name.includes('clavicle')
      ) {
        bucket = this.arm;
      }

      if (!bucket) return;
      bucket.push(obj);
      this.rest.set(obj, obj.quaternion.clone());
    });

    // Deepest spine joint first so respiration cascades upward.
    this.spine.sort((a, b) => a.name.length - b.name.length);
  }

  private apply(bone: THREE.Bone, x: number, y: number, z: number): void {
    const rest = this.rest.get(bone);
    if (!rest) return;
    _euler.set(x, y, z);
    _quat.setFromEuler(_euler);
    bone.quaternion.copy(rest).multiply(_quat);
  }

  public update(t: number): void {
    const p = this.profile;
    const T = t + this.phase;

    const breath = Math.sin(T * 1.08);
    this.spine.forEach((b, i) => {
      this.apply(
        b,
        breath * 0.017 * p.breath * (1 - i * 0.16),
        Math.sin(T * 0.29 + i * 0.5) * 0.009 * p.sway,
        Math.sin(T * 0.43 + i * 0.7) * 0.013 * p.sway,
      );
    });

    if (this.neck) {
      this.apply(this.neck, Math.sin(T * 0.51) * 0.014, Math.sin(T * 0.33) * 0.024, 0);
    }
    if (this.head) {
      this.apply(
        this.head,
        Math.sin(T * 0.47 + 1.3) * 0.021 - breath * 0.006,
        Math.sin(T * 0.31 + 0.7) * 0.052,
        Math.sin(T * 0.26) * 0.016,
      );
    }

    this.pony.forEach((b, i) => {
      const w = p.wind;
      this.apply(
        b,
        (-0.1 + Math.sin(T * 2.15 + i * 0.95) * 0.085) * w,
        Math.sin(T * 1.33 + i * 0.6) * 0.045 * w,
        Math.sin(T * 1.77 + i * 1.25) * 0.075 * w,
      );
    });

    this.skirt.forEach((b, i) => {
      const w = p.wind;
      this.apply(
        b,
        (0.018 + Math.sin(T * 1.42 + i * 1.1) * 0.052) * w,
        0,
        Math.sin(T * 1.11 + i * 0.8) * 0.038 * w,
      );
    });

    const fs = p.flapSpeed;
    this.wing.forEach((b, i) => {
      const a = p.flap;
      this.apply(
        b,
        Math.sin(T * 0.92 * fs + i * 0.65) * 0.055 * a,
        Math.sin(T * 0.61 * fs + i * 0.4) * 0.07 * a,
        Math.sin(T * 1.21 * fs + i * 0.85) * 0.095 * a,
      );
    });

    this.horn.forEach((b, i) =>
      this.apply(b, Math.sin(T * 0.73 + i) * 0.03, 0, Math.sin(T * 0.59 + i * 0.7) * 0.035),
    );
    this.tail.forEach((b, i) =>
      this.apply(b, Math.sin(T * 0.83 + i * 0.9) * 0.05, Math.sin(T * 0.64 + i) * 0.06, 0),
    );

    this.arm.forEach((b, i) => {
      const a = p.armLife;
      this.apply(
        b,
        Math.sin(T * 0.67 + i * 1.4) * 0.013 * a,
        Math.sin(T * 0.49 + i * 0.9) * 0.015 * a,
        (breath * 0.01 + Math.sin(T * 0.58 + i * 1.1) * 0.012) * a,
      );
    });
  }
}
