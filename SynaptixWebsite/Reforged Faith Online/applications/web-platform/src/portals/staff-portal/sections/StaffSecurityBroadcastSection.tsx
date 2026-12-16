import React, { useEffect, useRef, useState } from 'react';
import type {
  AdminIpBlockEntry,
  AdminWorldAnnounceResult,
  PopulationDisplayConfig,
} from '@reforged-faith/shared-contracts';
import { ApiClientError, apiClient } from '../../../configuration/apiClient.js';
import type { StaffFeedback } from '../types.js';

export interface StaffSecurityBroadcastSectionProps {
  ipBlocks: AdminIpBlockEntry[];
  canBroadcast: boolean;
  canManageFirewall: boolean;
  onFeedback: (feedback: StaffFeedback | null) => void;
  onRefreshBlocks: () => Promise<void>;
}

const QUICK_BROADCAST_PRESETS = [
  '[GM] Crag Mine Chip War begins in 10 minutes — rally at your Racial HQ!',
  '[Notice] Scheduled realm maintenance in 15 minutes. Please dock in safe sectors.',
  '[Event] High-purity Talic veins & Elan Pit Boss window are now active across Novus.',
] as const;

function formatTimestamp(iso: string | null | undefined): string {
  if (!iso) return 'Permanent';
  const ms = Date.parse(iso);
  if (Number.isNaN(ms)) return iso;
  return new Date(ms).toLocaleString([], {
    month: 'short',
    day: '2-digit',
    hour: '2-digit',
    minute: '2-digit',
  });
}

export function StaffSecurityBroadcastSection({
  ipBlocks,
  canBroadcast,
  canManageFirewall,
  onFeedback,
  onRefreshBlocks,
}: StaffSecurityBroadcastSectionProps): React.ReactElement {
  const [worldCode, setWorldCode] = useState(0);
  const [broadcastMessage, setBroadcastMessage] = useState('');
  const [sendingBroadcast, setSendingBroadcast] = useState(false);
  const [lastBroadcastInfo, setLastBroadcastInfo] = useState<string | null>(null);

  const [ipCidr, setIpCidr] = useState('');
  const [blockReason, setBlockReason] = useState('');
  const [expiresHoursInput, setExpiresHoursInput] = useState('');
  const [addingBlock, setAddingBlock] = useState(false);
  const [removingCidr, setRemovingCidr] = useState<string | null>(null);

  const [popConfig, setPopConfig] = useState<PopulationDisplayConfig>({
    enabled: false,
    dummyBase: 500,
    liveMultiplier: 5,
    bellatoShare: 34,
    coraShare: 35,
    accretiaShare: 31,
  });
  const [realOnline, setRealOnline] = useState(0);
  const [displayedOnline, setDisplayedOnline] = useState(0);
  const [savingPopConfig, setSavingPopConfig] = useState(false);
  const mountedRef = useRef(true);

  useEffect(() => {
    mountedRef.current = true;
    const controller = new AbortController();
    let active = true;
    void apiClient
      .get<{
        config: PopulationDisplayConfig;
        realOnline: number;
        displayedOnline: number;
      }>('/administration/settings/population-display', { signal: controller.signal })
      .then((res) => {
        if (!active || !res?.config) return;
        setPopConfig(res.config);
        setRealOnline(Number(res.realOnline ?? 0));
        setDisplayedOnline(Number(res.displayedOnline ?? 0));
      })
      .catch(() => undefined);
    return () => {
      active = false;
      mountedRef.current = false;
      controller.abort();
    };
  }, []);

  const handleSavePopulationConfig = async (event: React.FormEvent): Promise<void> => {
    event.preventDefault();
    onFeedback(null);
    setSavingPopConfig(true);
    try {
      const res = await apiClient.put<{
        config: PopulationDisplayConfig;
        realOnline: number;
        displayedOnline: number;
        auditId: string;
      }>('/administration/settings/population-display', popConfig);
      if (!mountedRef.current) return;
      setPopConfig(res.config);
      setRealOnline(res.realOnline);
      setDisplayedOnline(res.displayedOnline);
      onFeedback({
        type: 'success',
        text: `Novus Pulse display updated (${res.displayedOnline.toLocaleString()} displayed from ${res.realOnline} real). Audit ${res.auditId}.`,
      });
    } catch (err) {
      if (!mountedRef.current) return;
      const msg =
        err instanceof ApiClientError
          ? err.message
          : 'Unable to save population display settings.';
      onFeedback({ type: 'error', text: msg });
    } finally {
      if (mountedRef.current) setSavingPopConfig(false);
    }
  };

  const handleSendBroadcast = async (event: React.FormEvent): Promise<void> => {
    event.preventDefault();
    onFeedback(null);
    const trimmed = broadcastMessage.trim();
    if (trimmed.length < 2) {
      onFeedback({
        type: 'error',
        text: 'Enter a GM announcement message (2–200 characters).',
      });
      return;
    }

    setSendingBroadcast(true);
    try {
      const res = await apiClient.post<AdminWorldAnnounceResult>(
        `/administration/worlds/${worldCode}/announce`,
        { message: trimmed },
      );
      setBroadcastMessage('');
      const summary = `Notice broadcast to World #${res.worldCode} (sent_to: ${res.sentTo} session${
        res.sentTo === 1 ? '' : 's'
      }).`;
      setLastBroadcastInfo(summary);
      onFeedback({
        type: 'success',
        text: `${summary} Recorded in immutable audit chain (${res.auditId}).`,
      });
    } catch (err) {
      const msg =
        err instanceof ApiClientError ? err.message : 'Unable to send in-game GM notice.';
      onFeedback({ type: 'error', text: msg });
    } finally {
      setSendingBroadcast(false);
    }
  };

  const handleAddIpBlock = async (event: React.FormEvent): Promise<void> => {
    event.preventDefault();
    onFeedback(null);

    const trimmedCidr = ipCidr.trim();
    if (!trimmedCidr) {
      onFeedback({
        type: 'error',
        text: 'Enter an IPv4 address or CIDR block (e.g. 203.0.113.42/32).',
      });
      return;
    }

    const parsedHours =
      expiresHoursInput.trim().length > 0 ? Number(expiresHoursInput.trim()) : null;
    if (parsedHours !== null && (!Number.isInteger(parsedHours) || parsedHours < 1)) {
      onFeedback({
        type: 'error',
        text: 'Expiration hours must be a positive whole number or left blank for permanent.',
      });
      return;
    }

    setAddingBlock(true);
    try {
      const created = await apiClient.post<AdminIpBlockEntry>('/administration/firewall/blocks', {
        ipCidr: trimmedCidr,
        reason: blockReason.trim() || 'Blocked by Staff Admin',
        expiresHours: parsedHours,
      });
      setIpCidr('');
      setBlockReason('');
      setExpiresHoursInput('');
      await onRefreshBlocks();
      onFeedback({
        type: 'success',
        text: `Persisted firewall block for ${created.ipCidr} in synaptix_auth.ip_blocklist.`,
      });
    } catch (err) {
      const msg =
        err instanceof ApiClientError ? err.message : 'Unable to persist IP/CIDR block.';
      onFeedback({ type: 'error', text: msg });
    } finally {
      setAddingBlock(false);
    }
  };

  const handleRemoveIpBlock = async (targetCidr: string): Promise<void> => {
    onFeedback(null);
    setRemovingCidr(targetCidr);
    try {
      await apiClient.delete('/administration/firewall/blocks', {
        body: { ipCidr: targetCidr },
        query: { ip_cidr: targetCidr },
      });
      await onRefreshBlocks();
      onFeedback({
        type: 'success',
        text: `Removed ${targetCidr} from persistent IP blocklist.`,
      });
    } catch (err) {
      const msg =
        err instanceof ApiClientError ? err.message : 'Unable to unblock IP/CIDR entry.';
      onFeedback({ type: 'error', text: msg });
    } finally {
      setRemovingCidr(null);
    }
  };

  return (
    <div style={{ display: 'grid', gap: '24px' }}>
      <div className="store-layout">
        {canBroadcast ? (
          <section className="cp-showcase" aria-label="Send In-Game Notice">
            <span className="eyebrow" style={{ color: 'var(--cora-gold)' }}>
              ZoneServer Relay · World Notice Broadcast
            </span>
            <h3 style={{ marginTop: '6px' }}>Send In-Game GM Notice</h3>
            <p className="cp-showcase-lead">
              Forwards live system announcements directly to connected warriors via{' '}
              <code>POST /api/v1/worlds/0/announce</code>.
            </p>

            <div
              style={{
                display: 'flex',
                flexWrap: 'wrap',
                gap: '8px',
                marginTop: '14px',
                marginBottom: '14px',
              }}
            >
              {QUICK_BROADCAST_PRESETS.map((preset, idx) => (
                <button
                  key={idx}
                  type="button"
                  className="cp-badge pointer"
                  style={{
                    cursor: 'pointer',
                    background: 'rgba(10, 16, 28, 0.65)',
                    color: 'var(--frost-200)',
                  }}
                  onClick={() => setBroadcastMessage(preset)}
                >
                  Preset #{idx + 1}
                </button>
              ))}
            </div>

            <form onSubmit={(e) => void handleSendBroadcast(e)} className="login-form">
              <div style={{ display: 'grid', gridTemplateColumns: '140px 1fr', gap: '12px' }}>
                <div>
                  <label htmlFor="gm-world-code">World Slot</label>
                  <select
                    id="gm-world-code"
                    value={worldCode}
                    onChange={(e) => setWorldCode(Number(e.target.value))}
                    style={{
                      width: '100%',
                      padding: '10px 12px',
                      background: 'rgba(5, 9, 16, 0.72)',
                      border: '1px solid var(--rule)',
                      color: 'var(--frost-100)',
                    }}
                  >
                    <option value={0}>0 · RF NOVUS</option>
                  </select>
                </div>
                <div>
                  <label htmlFor="gm-notice-msg">
                    Announcement Message ({broadcastMessage.trim().length}/200)
                  </label>
                  <input
                    id="gm-notice-msg"
                    type="text"
                    required
                    minLength={2}
                    maxLength={200}
                    value={broadcastMessage}
                    onChange={(e) => setBroadcastMessage(e.target.value)}
                    placeholder="[GM] Enter in-game notice for all active sectors..."
                  />
                </div>
              </div>

              {lastBroadcastInfo ? (
                <p className="order-note" style={{ color: 'var(--cora-gold)', marginTop: '6px' }}>
                  {lastBroadcastInfo}
                </p>
              ) : null}

              <button
                type="submit"
                className="cta"
                disabled={sendingBroadcast || broadcastMessage.trim().length < 2}
                style={{ marginTop: '10px', justifyContent: 'center' }}
              >
                {sendingBroadcast ? 'Broadcasting to World...' : 'Send In-Game Notice'}
              </button>
            </form>
          </section>
        ) : null}

      {canManageFirewall ? (
          <aside className="order-panel" aria-label="Add Persistent IP Block">
            <span className="eyebrow">PostgreSQL 17 · ip_blocklist</span>
            <h3>Persistent IP Firewall</h3>
            <form onSubmit={(e) => void handleAddIpBlock(e)} className="login-form">
              <label htmlFor="fw-ip-cidr">IPv4 Address or CIDR</label>
              <input
                id="fw-ip-cidr"
                type="text"
                required
                value={ipCidr}
                onChange={(e) => setIpCidr(e.target.value)}
                placeholder="203.0.113.42/32 or 198.51.100.0/24"
              />
              <label htmlFor="fw-reason">Block Reason</label>
              <input
                id="fw-reason"
                type="text"
                maxLength={128}
                value={blockReason}
                onChange={(e) => setBlockReason(e.target.value)}
                placeholder="Brute-force / RMT botnet / packet flood"
              />
              <label htmlFor="fw-expires-hours">Expires In Hours (Optional)</label>
              <input
                id="fw-expires-hours"
                type="number"
                min={1}
                max={87600}
                value={expiresHoursInput}
                onChange={(e) => setExpiresHoursInput(e.target.value)}
                placeholder="Leave blank for permanent CIDR block"
              />
              <p className="order-note" style={{ marginTop: '2px' }}>
                Enforced across TCP 10001 Lobby &amp; HTTP Client Auth via PostgreSQL CIDR matching.
              </p>
              <button
                type="submit"
                className="cta"
                disabled={addingBlock || !ipCidr.trim()}
                style={{ width: '100%', justifyContent: 'center', marginTop: '8px' }}
              >
                {addingBlock ? 'Persisting Block...' : 'Block IP / CIDR'}
              </button>
            </form>
          </aside>
        ) : null}
      </div>

      {canBroadcast ? (
        <section className="cp-showcase" aria-label="Public Population Display Boost">
          <div
            style={{
              display: 'flex',
              justifyContent: 'space-between',
              alignItems: 'flex-start',
              flexWrap: 'wrap',
              gap: '12px',
            }}
          >
            <div>
              <span className="eyebrow" style={{ color: 'var(--cora-gold)' }}>
                Players Online · Public Telemetry Multiplier
              </span>
              <h3 style={{ marginTop: '6px' }}>Public Population Display Boost</h3>
              <p className="cp-showcase-lead">
                Formula: Display = Dummy Base + (Real Online × Multiplier). Real Online:{' '}
                <strong style={{ color: 'var(--frost-100)' }}>{realOnline}</strong> · Public
                Display:{' '}
                <strong style={{ color: 'var(--cora-gold)' }}>
                  {popConfig.enabled
                    ? Math.round(popConfig.dummyBase + realOnline * popConfig.liveMultiplier).toLocaleString()
                    : realOnline.toLocaleString()}
                </strong>{' '}
                (Synced: {displayedOnline.toLocaleString()})
              </p>
            </div>
            <label
              style={{
                display: 'inline-flex',
                alignItems: 'center',
                gap: '8px',
                fontSize: '11px',
                letterSpacing: '0.14em',
                textTransform: 'uppercase',
                color: popConfig.enabled ? 'var(--cora-gold)' : 'var(--frost-400)',
                cursor: 'pointer',
              }}
            >
              <input
                type="checkbox"
                checked={popConfig.enabled}
                onChange={(e) =>
                  setPopConfig((prev) => ({ ...prev, enabled: e.target.checked }))
                }
              />
              {popConfig.enabled ? 'Boost Active' : 'Real Count Only'}
            </label>
          </div>

          <form
            onSubmit={(e) => void handleSavePopulationConfig(e)}
            className="login-form"
            style={{ marginTop: '14px' }}
          >
            <div
              style={{
                display: 'grid',
                gridTemplateColumns: 'repeat(auto-fit, minmax(160px, 1fr))',
                gap: '12px',
              }}
            >
              <div>
                <label htmlFor="pop-dummy-base">Dummy Base Players</label>
                <input
                  id="pop-dummy-base"
                  type="number"
                  min={0}
                  max={50000}
                  value={popConfig.dummyBase}
                  onChange={(e) =>
                    setPopConfig((prev) => ({
                      ...prev,
                      dummyBase: Math.max(0, Number(e.target.value) || 0),
                    }))
                  }
                />
              </div>
              <div>
                <label htmlFor="pop-live-mult">Live Multiplier (×)</label>
                <input
                  id="pop-live-mult"
                  type="number"
                  min={1}
                  max={100}
                  step="0.5"
                  value={popConfig.liveMultiplier}
                  onChange={(e) =>
                    setPopConfig((prev) => ({
                      ...prev,
                      liveMultiplier: Math.max(1, Number(e.target.value) || 1),
                    }))
                  }
                />
              </div>
              <div>
                <label htmlFor="pop-share-b">Bellato / Cora / Accretia %</label>
                <div style={{ display: 'grid', gridTemplateColumns: '1fr 1fr 1fr', gap: '6px' }}>
                  <input
                    id="pop-share-b"
                    type="number"
                    min={0}
                    max={100}
                    value={popConfig.bellatoShare}
                    onChange={(e) =>
                      setPopConfig((prev) => ({
                        ...prev,
                        bellatoShare: Math.max(0, Math.min(100, Number(e.target.value) || 0)),
                      }))
                    }
                    aria-label="Bellato Share Percent"
                  />
                  <input
                    id="pop-share-c"
                    type="number"
                    min={0}
                    max={100}
                    value={popConfig.coraShare}
                    onChange={(e) =>
                      setPopConfig((prev) => ({
                        ...prev,
                        coraShare: Math.max(0, Math.min(100, Number(e.target.value) || 0)),
                      }))
                    }
                    aria-label="Cora Share Percent"
                  />
                  <input
                    id="pop-share-a"
                    type="number"
                    min={0}
                    max={100}
                    value={popConfig.accretiaShare}
                    onChange={(e) =>
                      setPopConfig((prev) => ({
                        ...prev,
                        accretiaShare: Math.max(0, Math.min(100, Number(e.target.value) || 0)),
                      }))
                    }
                    aria-label="Accretia Share Percent"
                  />
                </div>
              </div>
            </div>

            <button
              type="submit"
              className="cta"
              disabled={savingPopConfig}
              style={{ marginTop: '14px', justifyContent: 'center' }}
            >
              {savingPopConfig ? 'Saving Display Policy...' : 'Save Population Display Policy'}
            </button>
          </form>
        </section>
      ) : null}

      {canManageFirewall ? (
        <section aria-label="Persistent IP Blocklist" style={{ display: 'grid', gap: '12px' }}>
          <div
            style={{
              display: 'flex',
              justifyContent: 'space-between',
              alignItems: 'center',
              flexWrap: 'wrap',
              gap: '12px',
            }}
          >
            <div>
              <span className="eyebrow" style={{ color: 'var(--cora-gold)' }}>
                Active Network Perimeter · Database CIDR Rules
              </span>
              <h3 style={{ margin: '6px 0 0', font: '500 22px var(--display)' }}>
                Persistent IP Blocklist ({ipBlocks.length})
              </h3>
            </div>
            <button
              type="button"
              className="cta"
              style={{ padding: '7px 14px', fontSize: '9px' }}
              onClick={() => void onRefreshBlocks()}
            >
              Refresh Blocklist
            </button>
          </div>

          <div className="cp-table-wrap">
            <table className="cp-table">
              <thead>
                <tr>
                  <th>CIDR / IPv4</th>
                  <th>Reason</th>
                  <th>Created</th>
                  <th>Expires</th>
                  <th style={{ textAlign: 'right' }}>Action</th>
                </tr>
              </thead>
              <tbody>
                {ipBlocks.length === 0 ? (
                  <tr>
                    <td colSpan={5} style={{ textAlign: 'center', color: 'var(--frost-400)' }}>
                      No persistent CIDR blocks active in synaptix_auth.ip_blocklist.
                    </td>
                  </tr>
                ) : (
                  ipBlocks.map((entry) => {
                    const busy = removingCidr === entry.ipCidr;
                    return (
                      <tr key={`${entry.id}-${entry.ipCidr}`}>
                        <td>
                          <strong style={{ color: 'var(--frost-100)' }}>{entry.ipCidr}</strong>
                        </td>
                        <td>{entry.reason || 'Blocked by Staff Admin'}</td>
                        <td>{formatTimestamp(entry.createdAt)}</td>
                        <td>
                          <span className={`cp-badge${entry.expiresAt ? '' : ' is-gold'}`}>
                            {formatTimestamp(entry.expiresAt)}
                          </span>
                        </td>
                        <td style={{ textAlign: 'right' }}>
                          <button
                            type="button"
                            className="cta"
                            disabled={busy}
                            style={{
                              padding: '6px 12px',
                              fontSize: '9px',
                              borderColor: 'rgba(230, 106, 84, 0.5)',
                              color: '#f3c0b6',
                              background: 'rgba(201, 90, 90, 0.12)',
                            }}
                            onClick={() => void handleRemoveIpBlock(entry.ipCidr)}
                          >
                            {busy ? 'Unblocking...' : 'Unblock'}
                          </button>
                        </td>
                      </tr>
                    );
                  })
                )}
              </tbody>
            </table>
          </div>
        </section>
      ) : null}
    </div>
  );
}
