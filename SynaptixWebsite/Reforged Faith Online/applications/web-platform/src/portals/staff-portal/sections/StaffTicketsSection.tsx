import React, { useCallback, useEffect, useRef, useState } from 'react';
import type { SupportTicket } from '@reforged-faith/shared-contracts';
import { ApiClientError, apiClient } from '../../../configuration/apiClient.js';
import type { TicketMessage } from '../../game-control-panel/types.js';
import type { StaffFeedback } from '../types.js';

interface StaffTicketThreadPayload {
  ticket: SupportTicket;
  messages: TicketMessage[];
  discordSynced?: boolean;
  discordOpen?: boolean | null;
}

export interface StaffTicketsSectionProps {
  tickets: SupportTicket[];
  canRespond: boolean;
  onFeedback: (feedback: StaffFeedback | null) => void;
  onRefresh: () => Promise<void>;
}

export function StaffTicketsSection({
  tickets,
  canRespond,
  onFeedback,
  onRefresh,
}: StaffTicketsSectionProps): React.ReactElement {
  const [replyTicketId, setReplyTicketId] = useState('');
  const [replyText, setReplyText] = useState('');
  const [replyStatus, setReplyStatus] = useState<SupportTicket['status']>('IN_PROGRESS');
  const [thread, setThread] = useState<StaffTicketThreadPayload | null>(null);
  const [syncing, setSyncing] = useState(false);
  const mountedRef = useRef(true);
  const threadAbortRef = useRef<AbortController | null>(null);

  useEffect(() => {
    mountedRef.current = true;
    return () => {
      mountedRef.current = false;
      threadAbortRef.current?.abort();
    };
  }, []);

  const loadThread = useCallback(async (ticketId: string): Promise<void> => {
    threadAbortRef.current?.abort();
    const controller = new AbortController();
    threadAbortRef.current = controller;
    setSyncing(true);
    try {
      const data = await apiClient.get<StaffTicketThreadPayload>(
        `/administration/tickets/${ticketId}`,
        { signal: controller.signal }
      );
      if (!mountedRef.current || controller.signal.aborted) return;
      setThread(data);
    } catch {
      if (!mountedRef.current || controller.signal.aborted) return;
      setThread(null);
    } finally {
      if (mountedRef.current && threadAbortRef.current === controller) {
        setSyncing(false);
      }
    }
  }, []);

  useEffect(() => {
    if (!replyTicketId) {
      setThread(null);
      return;
    }
    void loadThread(replyTicketId);
  }, [replyTicketId, loadThread]);

  const handleTicketReply = async (event: React.FormEvent): Promise<void> => {
    event.preventDefault();
    if (!replyTicketId) return;
    onFeedback(null);
    try {
      await apiClient.post(`/administration/tickets/${replyTicketId}/reply`, {
        body: replyText.trim(),
        status: replyStatus,
      });
      onFeedback({ type: 'success', text: `Replied to ticket ${replyTicketId}.` });
      setReplyText('');
      await Promise.all([onRefresh(), loadThread(replyTicketId)]);
    } catch (err) {
      const msg = err instanceof ApiClientError ? err.message : 'Failed to reply to ticket.';
      onFeedback({ type: 'error', text: msg });
    }
  };

  return (
    <div className="store-layout">
      <div className="cp-table-wrap">
        <table className="cp-table">
          <thead>
            <tr>
              <th>Ticket</th>
              <th>Player</th>
              <th>Subject</th>
              <th>Category</th>
              <th>Status</th>
            </tr>
          </thead>
          <tbody>
            {tickets.length === 0 ? (
              <tr>
                <td colSpan={5} style={{ textAlign: 'center', color: 'var(--frost-400)' }}>
                  No support tickets in queue.
                </td>
              </tr>
            ) : (
              tickets.map((t) => (
                <tr
                  key={t.id}
                  tabIndex={0}
                  aria-current={t.id === replyTicketId ? 'true' : undefined}
                  style={{
                    cursor: 'pointer',
                    background: t.id === replyTicketId ? 'rgba(216, 176, 101, 0.08)' : undefined,
                  }}
                  onClick={() => setReplyTicketId(t.id)}
                  onKeyDown={(event) => {
                    if (event.key === 'Enter' || event.key === ' ') {
                      event.preventDefault();
                      setReplyTicketId(t.id);
                    }
                  }}
                >
                  <td style={{ whiteSpace: 'nowrap', fontSize: '11px' }}>
                    <strong>{t.id}</strong>
                    {t.discordChannelName ? (
                      <div style={{ fontSize: '10px', color: '#8ea1e1', marginTop: '2px' }}>
                        #{t.discordChannelName}
                      </div>
                    ) : null}
                  </td>
                  <td>
                    {t.username}
                    {t.characterName ? (
                      <div style={{ fontSize: '10px', color: 'var(--frost-400)' }}>
                        {t.characterName}
                      </div>
                    ) : null}
                  </td>
                  <td>{t.subject}</td>
                  <td>{t.category}</td>
                  <td>
                    <span className={`cp-badge${t.status === 'RESOLVED' ? ' is-gold' : ''}`}>
                      {t.status}
                    </span>
                  </td>
                </tr>
              ))
            )}
          </tbody>
        </table>
      </div>

      {canRespond ? (
        <aside className="order-panel" aria-label="Ticket Reply">
          <div style={{ display: 'flex', justifyContent: 'space-between', alignItems: 'center', gap: '8px' }}>
            <span className="eyebrow">Support Desk · Discord Sync</span>
            {replyTicketId ? (
              <button
                type="button"
                onClick={() => void loadThread(replyTicketId)}
                disabled={syncing}
                style={{
                  background: 'rgba(88, 101, 242, 0.16)',
                  border: '1px solid rgba(88, 101, 242, 0.45)',
                  color: '#c7d0ff',
                  padding: '3px 8px',
                  fontSize: '10px',
                  letterSpacing: '0.1em',
                  textTransform: 'uppercase',
                  cursor: syncing ? 'wait' : 'pointer',
                }}
              >
                {syncing ? 'Syncing...' : 'Sync'}
              </button>
            ) : null}
          </div>
          <h3>{replyTicketId ? `Ticket ${replyTicketId}` : 'Select a Ticket'}</h3>
          {replyTicketId ? (
            <>
              {thread ? (
                <div
                  style={{
                    marginTop: '10px',
                    display: 'grid',
                    gap: '8px',
                    maxHeight: '220px',
                    overflowY: 'auto',
                  }}
                >
                  {thread.messages.map((msg) => (
                    <div
                      key={msg.id}
                      style={{
                        padding: '8px 10px',
                        border: '1px solid var(--rule)',
                        background: msg.sender_role
                          ? 'rgba(88, 101, 242, 0.1)'
                          : 'rgba(4, 7, 13, 0.55)',
                        fontSize: '11px',
                      }}
                    >
                      <div
                        style={{
                          display: 'flex',
                          justifyContent: 'space-between',
                          color: 'var(--frost-400)',
                          fontSize: '10px',
                        }}
                      >
                        <strong style={{ color: 'var(--frost-100)' }}>
                          {msg.sender_username}
                          {msg.source === 'discord' ? ' (Discord)' : ''}
                        </strong>
                        <span>{new Date(msg.created_at).toLocaleTimeString()}</span>
                      </div>
                      <p style={{ marginTop: '4px', whiteSpace: 'pre-wrap' }}>{msg.body}</p>
                    </div>
                  ))}
                </div>
              ) : null}

              <form onSubmit={handleTicketReply} className="login-form" style={{ marginTop: '12px' }}>
                <input
                  type="text"
                  required
                  value={replyText}
                  onChange={(e) => setReplyText(e.target.value)}
                  placeholder="Staff response (also relayed to Discord)..."
                />
                <select
                  value={replyStatus}
                  onChange={(e) => setReplyStatus(e.target.value as SupportTicket['status'])}
                >
                  <option value="IN_PROGRESS">IN_PROGRESS</option>
                  <option value="RESOLVED">RESOLVED</option>
                  <option value="CLOSED">CLOSED</option>
                </select>
                <button type="submit" className="cta">
                  Send Reply
                </button>
              </form>
            </>
          ) : (
            <p className="order-note" style={{ marginTop: '8px' }}>
              Click any ticket row to inspect Discord + Web messages, respond, and update status.
            </p>
          )}
        </aside>
      ) : null}
    </div>
  );
}
