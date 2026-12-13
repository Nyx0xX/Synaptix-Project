<script lang="ts">
  import { bgm } from '../core/stores/bgm.svelte';
  import { theme } from '../core/stores/theme.svelte';

  const src = $derived(theme.asset('bgm'));
  let audio = $state<HTMLAudioElement>();

  function sync(): void {
    if (!audio || !src) return;
    audio.volume = 0.4;
    if (bgm.muted) {
      audio.pause();
      return;
    }
    if (audio.paused) {
      void audio.play().catch(() => { /* retried on first gesture if blocked */ });
    }
  }

  $effect(() => {
    void src;
    void bgm.muted;
    if (!audio || !src) return;
    audio.volume = 0.4;
    if (bgm.muted) {
      audio.pause();
      return;
    }

    let listenersActive = false;
    const clearListeners = () => {
      if (!listenersActive) return;
      listenersActive = false;
      window.removeEventListener('pointerdown', onGesture);
      window.removeEventListener('keydown', onGesture);
    };
    const onGesture = () => {
      if (!audio || bgm.muted || !audio.paused) { clearListeners(); return; }
      void audio.play().then(clearListeners).catch(() => { /* keep listening until playback succeeds */ });
    };

    void audio.play().catch(() => {
      // Fallback for plain browser dev sessions where autoplay still needs a gesture.
      if (!bgm.muted && !listenersActive) {
        listenersActive = true;
        window.addEventListener('pointerdown', onGesture);
        window.addEventListener('keydown', onGesture);
      }
    });

    return clearListeners;
  });
</script>

{#if src}<audio bind:this={audio} {src} loop preload="auto" oncanplay={sync}></audio>{/if}
