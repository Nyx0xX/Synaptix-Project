<script lang="ts">
  import { theme } from '../core/stores/theme.svelte';

  let canvas = $state<HTMLCanvasElement>();
  const enabled = $derived(theme.current?.manifest.features.particles ?? false);
  const COUNT = 64;

  interface Mote { x: number; y: number; r: number; v: number; phase: number; a: number }

  $effect(() => {
    void theme.current; // re-read the pack colour after a switch
    if (!enabled || !canvas) return;
    const ctx = canvas.getContext('2d');
    if (!ctx) return;
    const cv = canvas;
    const rgb = getComputedStyle(document.documentElement).getPropertyValue('--mote-colour').trim() || '200, 200, 200';
    const reduce = matchMedia('(prefers-reduced-motion: reduce)').matches;
    const motes: Mote[] = Array.from({ length: COUNT }, () => ({
      x: Math.random(), y: Math.random(), r: 0.5 + Math.random() * 1.6,
      v: 0.00001 + Math.random() * 0.000035, phase: Math.random() * 6.28, a: 0.15 + Math.random() * 0.5,
    }));

    let w = 0, h = 0, raf = 0, last = performance.now();
    const fit = () => {
      const dpr = Math.min(devicePixelRatio || 1, 2);
      w = cv.clientWidth; h = cv.clientHeight;
      cv.width = w * dpr; cv.height = h * dpr;
      ctx.setTransform(dpr, 0, 0, dpr, 0, 0);
    };
    const draw = (now: number) => {
      const dt = Math.min(now - last, 64); last = now;
      ctx.clearRect(0, 0, w, h);
      for (const m of motes) {
        if (!reduce) {
          m.y -= m.v * dt;
          m.x += Math.sin(now * 0.0004 + m.phase) * 0.00008 * dt;
          if (m.y < -0.02) { m.y = 1.02; m.x = Math.random(); }
        }
        const twinkle = reduce ? 1 : 0.65 + 0.35 * Math.sin(now * 0.002 + m.phase);
        ctx.fillStyle = `rgba(${rgb}, ${m.a * twinkle})`;
        ctx.beginPath();
        ctx.arc(m.x * w, m.y * h, m.r, 0, 6.2832);
        ctx.fill();
      }
      if (!reduce) raf = requestAnimationFrame(draw);
    };

    const ro = new ResizeObserver(() => { fit(); if (reduce) draw(performance.now()); });
    ro.observe(cv);
    fit();
    draw(last);
    return () => { cancelAnimationFrame(raf); ro.disconnect(); };
  });
</script>

{#if enabled}<canvas bind:this={canvas} aria-hidden="true"></canvas>{/if}

<style>
  canvas { position: absolute; inset: 0; width: 100%; height: 100%; pointer-events: none; }
</style>
