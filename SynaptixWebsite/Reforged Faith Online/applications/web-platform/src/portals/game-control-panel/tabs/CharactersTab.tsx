import React, { useCallback, useEffect, useRef, useState } from 'react';
import {
  RACE_TO_FACTION,
  type CharacterFullDetails,
  type CharacterSummary,
  type CharacterUnstuckResult,
} from '@reforged-faith/shared-contracts';
import { ApiClientError, apiClient } from '../../../configuration/apiClient.js';
import { navigateTo } from '../../../configuration/navigation.js';
import { CharacterEquipmentInspector } from '../components/CharacterEquipmentInspector.js';
import type { PortalFeedback } from '../types.js';

export interface CharactersTabProps {
  characters: CharacterSummary[];
  selectedSerial: number | null;
  characterDetails: CharacterFullDetails | null;
  characterLoading: boolean;
  onSelectCharacter: (serial: number) => void;
  onFeedback?: (feedback: PortalFeedback | null) => void;
  onRefreshCharacter?: (serial: number) => Promise<void>;
}

export const CharactersTab = React.memo(function CharactersTab({
  characters,
  selectedSerial,
  characterDetails,
  characterLoading,
  onSelectCharacter,
  onFeedback,
  onRefreshCharacter,
}: CharactersTabProps): React.ReactElement {
  const [unstuckSubmitting, setUnstuckSubmitting] = useState<boolean>(false);
  const [unstuckFeedback, setUnstuckFeedback] = useState<PortalFeedback | null>(null);
  const [syncingLiveDb, setSyncingLiveDb] = useState<boolean>(false);
  const mountedRef = useRef(true);

  useEffect(() => {
    mountedRef.current = true;
    return () => {
      mountedRef.current = false;
    };
  }, []);

  useEffect(() => {
    setUnstuckFeedback(null);
  }, [selectedSerial]);

  const handleShareArmory = useCallback((characterName: string): void => {
    const armoryPath = `/armory/${encodeURIComponent(characterName)}`;
    if (typeof window !== 'undefined' && navigator.clipboard?.writeText) {
      void navigator.clipboard
        .writeText(`${window.location.origin}${armoryPath}`)
        .catch(() => undefined);
    }
    navigateTo(armoryPath);
  }, []);

  const handleSyncLiveDb = useCallback(async (): Promise<void> => {
    if (!characterDetails || !onRefreshCharacter) return;
    setSyncingLiveDb(true);
    try {
      await onRefreshCharacter(characterDetails.serial);
      if (!mountedRef.current) return;
      onFeedback?.({
        type: 'success',
        text: `Synchronized live RF_WORLD equipment, bags, and trunk for ${characterDetails.name}.`,
      });
    } catch (err) {
      if (!mountedRef.current) return;
      const msg =
        err instanceof ApiClientError ? err.message : 'Unable to sync character from live DB.';
      onFeedback?.({ type: 'error', text: msg });
    } finally {
      if (mountedRef.current) setSyncingLiveDb(false);
    }
  }, [characterDetails, onFeedback, onRefreshCharacter]);

  const handleUnstuckCharacter = useCallback(
    async (serial: number): Promise<void> => {
      setUnstuckFeedback(null);
      onFeedback?.(null);
      setUnstuckSubmitting(true);
      try {
        await apiClient.post<CharacterUnstuckResult>(`/account/characters/${serial}/unstuck`, {});
        if (!mountedRef.current) return;
        const successFeedback: PortalFeedback = {
          type: 'success',
          text: 'Character relocated safely to Racial HQ',
        };
        setUnstuckFeedback(successFeedback);
        onFeedback?.(successFeedback);
        await onRefreshCharacter?.(serial);
      } catch (err) {
        if (!mountedRef.current) return;
        const msg =
          err instanceof ApiClientError
            ? err.message
            : 'Unable to relocate character to Racial HQ.';
        const errorFeedback: PortalFeedback = { type: 'error', text: msg };
        setUnstuckFeedback(errorFeedback);
        onFeedback?.(errorFeedback);
      } finally {
        if (mountedRef.current) setUnstuckSubmitting(false);
      }
    },
    [onFeedback, onRefreshCharacter]
  );

  return (
    <div style={{ display: 'grid', gap: '24px' }}>
      <div className="package-options" role="group" aria-label="Select Character">
        {characters.map((char) => (
          <button
            key={char.serial}
            type="button"
            aria-pressed={char.serial === selectedSerial}
            onClick={() => onSelectCharacter(char.serial)}
          >
            <span className="package-check" aria-hidden="true" />
            <strong>{char.name}</strong>
            <span>
              Lv.{char.level} {char.className}
            </span>
            <small>
              {RACE_TO_FACTION[char.race]} ·{' '}
              <span style={{ color: char.online ? 'var(--cora-gold)' : 'inherit' }}>
                {char.online ? 'Online in Novus' : 'Offline'}
              </span>
            </small>
          </button>
        ))}
      </div>

      {characterLoading && !characterDetails ? (
        <p style={{ color: 'var(--frost-400)', fontSize: '14px' }}>
          Decoding character equipment &amp; 3D archetype...
        </p>
      ) : characterDetails ? (
        <CharacterEquipmentInspector
          character={characterDetails}
          showTrunkTab
          onShareArmory={handleShareArmory}
          onUnstuckCharacter={handleUnstuckCharacter}
          unstuckSubmitting={unstuckSubmitting}
          unstuckFeedback={unstuckFeedback}
          onSyncLiveDb={onRefreshCharacter ? handleSyncLiveDb : undefined}
          syncingLiveDb={syncingLiveDb}
        />
      ) : (
        <p style={{ color: 'var(--frost-400)', fontSize: '14px' }}>
          No characters found on this account.
        </p>
      )}
    </div>
  );
});
