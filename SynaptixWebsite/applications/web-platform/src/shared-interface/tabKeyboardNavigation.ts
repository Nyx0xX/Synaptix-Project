import type React from 'react';

export function handleTabListKeyDown<T extends string>(
  event: React.KeyboardEvent<HTMLElement>,
  ids: readonly T[],
  activeId: T,
  onSelect: (id: T) => void,
  tabDomId: (id: T) => string,
): void {
  if (ids.length === 0) return;
  const currentIndex = Math.max(0, ids.indexOf(activeId));
  let nextIndex: number;
  switch (event.key) {
    case 'ArrowRight':
      nextIndex = (currentIndex + 1) % ids.length;
      break;
    case 'ArrowLeft':
      nextIndex = (currentIndex - 1 + ids.length) % ids.length;
      break;
    case 'Home':
      nextIndex = 0;
      break;
    case 'End':
      nextIndex = ids.length - 1;
      break;
    default:
      return;
  }
  event.preventDefault();
  const nextId = ids[nextIndex]!;
  onSelect(nextId);
  document.getElementById(tabDomId(nextId))?.focus();
}