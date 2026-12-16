import React, { useEffect, useRef } from 'react';

export interface AboutParchmentModalProps {
  open: boolean;
  onClose: () => void;
}

const COVENANT_PARAGRAPHS = [
  'Reforged Faith Online is an MMORPG rooted in the heritage of RF Online. For a time, it seemed that its story had reached its end. The battlefields fell silent. The signals faded. Across Novus, the places that had once carried the footsteps of thousands stood beneath an unfamiliar stillness.',
  'Yet high above that silence, around the frozen reaches of Ether, a final ember endured. A Cora Grazier, among the last inhabitants of Novus, refused to let the world she remembered disappear. Within the fortress, she searched for a way to carry its inheritance forward: its memories, its rivalries, and the bonds forged through years of war.',
  'She did not search alone. Paimon, Hecate, Inanna, and Isis remained at her side—the Animus she had summoned, nurtured, and protected through countless battles. Now their loyalty became her strength. Paimon guarded the ritual. Hecate sustained its fire. Inanna restored what the blizzard and exhaustion had taken. Isis held the darkness beyond the circle at bay.',
  'Under their sacred covenant with Decem, the Grazier began the work of inheritance. It demanded more than a single spell. Again and again the circle faltered; again and again, summoner and Animus gathered what strength remained. Across the ice of Ether, fragments of the old world answered their call.',
  'At last, the covenant held. What had nearly been lost could be carried into a new age. The legacy of RF Online endured, entrusted to those willing to give it life once more. From that act of faith, Reforged Faith Online was born.',
  'Now the paths of Novus open again. Return to a world that remembers, and become part of the story still to be written.',
];

function AboutParchmentModalComponent({
  open,
  onClose,
}: AboutParchmentModalProps): React.ReactElement {
  const dialogRef = useRef<HTMLDialogElement | null>(null);

  useEffect(() => {
    const dialog = dialogRef.current;
    if (!dialog) return;
    if (open && !dialog.open) {
      dialog.showModal();
    } else if (!open && dialog.open) {
      dialog.close();
    }
  }, [open]);

  return (
    <dialog
      ref={dialogRef}
      id="aboutParchmentDialog"
      className="site-panel about-parchment"
      aria-labelledby="aboutParchmentTitle"
      onCancel={(e) => {
        e.preventDefault();
        onClose();
      }}
      onClick={(e) => {
        if (e.target === dialogRef.current) {
          onClose();
        }
      }}
    >
      <button
        type="button"
        className="panel-close"
        aria-label="Close panel"
        onClick={onClose}
      >
        ×
      </button>
      <p className="eyebrow">Reforged Faith Online</p>
      <h2 id="aboutParchmentTitle">A covenant above Novus</h2>
      <div className="site-panel-body">
        {COVENANT_PARAGRAPHS.map((paragraph, idx) => (
          <p key={idx}>{paragraph}</p>
        ))}
      </div>
    </dialog>
  );
}

export const AboutParchmentModal = React.memo(AboutParchmentModalComponent);
