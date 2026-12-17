<script lang="ts">
  export type BrandEmblemVariant = 'hex-seal' | 'ether-crest';

  interface Props {
    variant: BrandEmblemVariant;
    size?: number;
    active?: boolean;
    scan?: boolean;
    label?: string;
    class?: string;
  }

  let {
    variant,
    size = 28,
    active = false,
    scan = false,
    label,
    class: className = '',
  }: Props = $props();

  const uid = $props.id();
</script>

{#if variant === 'hex-seal'}
  <svg
    class="brand-emblem hex-seal {className}"
    class:is-active={active}
    class:is-scanning={scan || active}
    viewBox="0 0 120 120"
    width={size}
    height={size}
    fill="none"
    role={label ? 'img' : undefined}
    aria-label={label}
    aria-hidden={label ? undefined : 'true'}
  >
    <defs>
      <linearGradient id={`hex-fill-${uid}`} x1="60" y1="22" x2="60" y2="98" gradientUnits="userSpaceOnUse">
        <stop offset="0%" stop-color="#181f2e" stop-opacity="0.94" />
        <stop offset="100%" stop-color="#0b0e14" stop-opacity="0.96" />
      </linearGradient>
      <radialGradient id={`hex-glow-${uid}`} cx="50%" cy="50%" r="50%">
        <stop offset="0%" stop-color="var(--accent-bright, #f0c975)" stop-opacity="0.30" />
        <stop offset="65%" stop-color="var(--accent, #d4a84f)" stop-opacity="0.08" />
        <stop offset="100%" stop-color="var(--accent, #d4a84f)" stop-opacity="0" />
      </radialGradient>
    </defs>

    <!-- Subtle radial core glow -->
    <circle class="hex-glow" cx="60" cy="60" r="36" fill={`url(#hex-glow-${uid})`} />

    <!-- Optional rotating 4-segment scanning arc (r * 1.38 = 52.4, 3.6s revolution) -->
    {#if scan || active}
      <g class="hex-scan-arc" stroke="var(--accent, #d4a84f)" stroke-width="2.1" stroke-linecap="round">
        <path d="M 112.40 60.00 A 52.4 52.4 0 0 0 109.22 42.03" stroke-opacity="0.70" />
        <path d="M 109.22 42.03 A 52.4 52.4 0 0 0 100.08 26.24" stroke-opacity="0.525" />
        <path d="M 100.08 26.24 A 52.4 52.4 0 0 0 86.07 14.55" stroke-opacity="0.35" />
        <path d="M 86.07 14.55 A 52.4 52.4 0 0 0 68.91 8.36" stroke-opacity="0.175" />
      </g>
    {/if}

    <!-- Pointy-top 6-sided outer hexagon shield (r = 38) -->
    <polygon
      points="60,22 92.91,41 92.91,79 60,98 27.09,79 27.09,41"
      fill={`url(#hex-fill-${uid})`}
      stroke="var(--accent, #d4a84f)"
      stroke-opacity="0.6"
      stroke-width="2.2"
      stroke-linejoin="round"
    />

    <!-- Inner hairline hexagon (0.7r = 26.6) -->
    <polygon
      points="60,33.4 83.04,46.7 83.04,73.3 60,86.6 36.96,73.3 36.96,46.7"
      fill="none"
      stroke="#eef2f7"
      stroke-opacity="0.16"
      stroke-width="1.35"
      stroke-linejoin="round"
    />

    <!-- Centered pulsing 4-point star (outer = 0.5r = 19, inner = 0.17r = 6.46) -->
    <path
      class="hex-star"
      d="M60 41 L64.57 55.43 L79 60 L64.57 64.57 L60 79 L55.43 64.57 L41 60 L55.43 55.43 Z"
      fill="var(--accent-bright, #f0c975)"
      fill-opacity="0.92"
      stroke="var(--accent, #d4a84f)"
      stroke-opacity="0.9"
      stroke-width="1.1"
      stroke-linejoin="round"
    />
  </svg>
{:else}
  <!-- Canonical 120x120 Ether Crest (Crest.svelte geometry bound to Obsidian-Gold tokens) -->
  <svg
    class="brand-emblem ether-crest {className}"
    class:is-active={active}
    viewBox="0 0 120 120"
    width={size}
    height={size}
    fill="none"
    role={label ? 'img' : undefined}
    aria-label={label}
    aria-hidden={label ? undefined : 'true'}
  >
    <defs>
      <radialGradient id={`ether-glow-${uid}`} cx="50%" cy="50%" r="50%">
        <stop offset="0%" stop-color="var(--accent-bright, #f0c975)" stop-opacity="0.34" />
        <stop offset="55%" stop-color="var(--accent, #d4a84f)" stop-opacity="0.12" />
        <stop offset="100%" stop-color="var(--accent, #d4a84f)" stop-opacity="0" />
      </radialGradient>
    </defs>

    <circle class="ether-glow" cx="60" cy="60" r="56" fill={`url(#ether-glow-${uid})`} />
    <circle cx="60" cy="60" r="48" stroke="var(--accent, #d4a84f)" stroke-opacity="0.18" stroke-width="1.8" />
    <circle
      class="ether-dashes"
      cx="60"
      cy="60"
      r="48"
      stroke="var(--accent, #d4a84f)"
      stroke-opacity="0.48"
      stroke-width="2"
      stroke-dasharray="6.7 1.68 6.7 10.05"
    />
    <g stroke="var(--accent, #d4a84f)" stroke-opacity="0.62" stroke-width="2" stroke-linecap="round">
      <line x1="60" y1="12" x2="60" y2="23" />
      <line x1="60" y1="97" x2="60" y2="108" />
      <line x1="12" y1="60" x2="23" y2="60" />
      <line x1="97" y1="60" x2="108" y2="60" />
    </g>
    <path
      class="ether-star"
      d="M60 19 L72 48 L101 60 L72 72 L60 101 L48 72 L19 60 L48 48 Z"
      fill="var(--accent, #d4a84f)"
      fill-opacity="0.18"
      stroke="var(--accent, #d4a84f)"
      stroke-opacity="0.95"
      stroke-width="2.1"
      stroke-linejoin="round"
    />
    <circle cx="60" cy="60" r="16" stroke="var(--accent, #d4a84f)" stroke-opacity="0.52" stroke-width="1.8" />
    <circle cx="60" cy="60" r="7.8" fill="var(--accent, #d4a84f)" fill-opacity="0.92" />
    <circle cx="60" cy="60" r="3.2" fill="var(--accent-bright, #f0c975)" fill-opacity="0.95" />
  </svg>
{/if}

<style>
  .brand-emblem {
    display: block;
    flex: none;
  }

  .hex-star,
  .hex-glow,
  .hex-scan-arc,
  .ether-dashes,
  .ether-star,
  .ether-glow {
    transform-box: view-box;
    transform-origin: center;
  }

  /* Hex Seal motion (GPU-composited transform & opacity only) */
  .hex-star {
    animation: hex-star-pulse 3.2s ease-in-out infinite;
  }

  .hex-glow {
    animation: hex-glow-pulse 3.2s ease-in-out infinite;
  }

  .hex-scan-arc {
    animation: emblem-spin 3.6s linear infinite;
  }

  /* Ether Crest ambient motion (Crest.svelte parity: 44s ring / 9s star) */
  .ether-dashes {
    animation: emblem-spin 44s linear infinite;
  }

  .ether-star {
    animation: ether-star-breathe 9s ease-in-out infinite;
  }

  .ether-glow {
    animation: ether-glow-breathe 9s ease-in-out infinite;
  }

  /* Active verifying / signing spin */
  .ether-crest.is-active .ether-dashes {
    animation: emblem-spin 4.2s linear infinite;
  }

  .ether-crest.is-active .ether-star {
    animation: ether-star-active 2.6s ease-in-out infinite;
  }

  @keyframes emblem-spin {
    to {
      transform: rotate(360deg);
    }
  }

  @keyframes hex-star-pulse {
    0%, 100% {
      transform: scale(0.96);
      opacity: 0.84;
    }
    50% {
      transform: scale(1.04);
      opacity: 1;
    }
  }

  @keyframes hex-glow-pulse {
    0%, 100% {
      transform: scale(0.92);
      opacity: 0.62;
    }
    50% {
      transform: scale(1.06);
      opacity: 1;
    }
  }

  @keyframes ether-star-breathe {
    0%, 100% {
      transform: rotate(0deg) scale(1);
      opacity: 0.88;
    }
    50% {
      transform: rotate(180deg) scale(1.03);
      opacity: 1;
    }
  }

  @keyframes ether-star-active {
    0% {
      transform: rotate(0deg) scale(1);
      opacity: 0.92;
    }
    50% {
      transform: rotate(180deg) scale(1.05);
      opacity: 1;
    }
    100% {
      transform: rotate(360deg) scale(1);
      opacity: 0.92;
    }
  }

  @keyframes ether-glow-breathe {
    0%, 100% {
      transform: scale(0.96);
      opacity: 0.78;
    }
    50% {
      transform: scale(1.04);
      opacity: 1;
    }
  }

  @media (prefers-reduced-motion: reduce) {
    .hex-star,
    .hex-glow,
    .hex-scan-arc,
    .ether-dashes,
    .ether-star,
    .ether-glow {
      animation: none !important;
    }
  }
</style>
