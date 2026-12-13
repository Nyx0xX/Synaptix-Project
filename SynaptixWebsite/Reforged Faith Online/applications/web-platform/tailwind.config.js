/** @type {import('tailwindcss').Config} */
export default {
  content: [
    './index.html',
    './src/**/*.{js,ts,jsx,tsx}',
    '../../packages/design-system/src/**/*.{js,ts,jsx,tsx}',
  ],
  theme: {
    extend: {
      fontFamily: {
        display: ['var(--rfo-font-display)', 'Cinzel', 'serif'],
        serif: ['var(--rfo-font-serif)', 'Cormorant Garamond', 'serif'],
        sans: ['var(--rfo-font-sans)', 'Space Grotesk', 'system-ui', 'sans-serif'],
      },
      colors: {
        abyss: 'var(--rfo-bg-abyss, #04070d)',
        surface: 'var(--rfo-bg-surface, #070c15)',
        elevated: 'var(--rfo-bg-elevated, #0b1220)',
        gold: 'var(--rfo-accent-gold, #d8b065)',
        ice: 'var(--rfo-accent-secondary, #8fc9ea)',
      },
    },
  },
  plugins: [],
};
