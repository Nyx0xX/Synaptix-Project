import React, { useCallback, useEffect, useRef, useState } from 'react';
import type { CharacterSummary, SupportTicket } from '@reforged-faith/shared-contracts';
import { ApiClientError, apiClient } from '../../../configuration/apiClient.js';
import type { NotificationEntry, PortalFeedback, TicketMessage } from '../types.js';

interface TicketThreadPayload {
  ticket: SupportTicket;
  messages: TicketMessage[];
  discordSynced?: boolean;
  discordOpen?: boolean | null;
}

export interface SupportTabProps {
  tickets: SupportTicket[];
  characters?: CharacterSummary[];
  notifications: NotificationEntry[];
  onFeedback: (feedback: PortalFeedback | null) => void;
  onRefresh: () => Promise<void>;
  onMarkNotificationRead: (id: string) => Promise<void>;
}

const POLL_INTERVAL_MS = 8000;

function threadSignature(thread: TicketThreadPayload): string {
  const last = thread.messages[thread.messages.length - 1];
  return [
    thread.ticket.status,
    thread.ticket.updatedAt,
    thread.messages.length,
    last?.id ?? '',
    thread.discordSynced ? 1 : 0,
    thread.discordOpen === false ? 0 : 1,
  ].join('|');
}

function formatRoleLabel(role: string | null | undefined): string {
  if (!role) return '';
  if (role === 'discord_staff') return 'Discord Staff';
  return role.replace(/_/g, ' ').toUpperCase();
}

export const SupportTab = React.memo(function SupportTab({
  tickets,
  characters = [],
  notifications,
  onFeedback,
  onRefresh,
  onMarkNotificationRead,
}: SupportTabProps): React.ReactElement {
  const mountedRef = useRef(true);
  const threadAbortRef = useRef<AbortController | null>(null);

  useEffect(() => {
    mountedRef.current = true;
    return () => {
      mountedRef.current = false;
      threadAbortRef.current?.abort();
    };
  }, []);
  const [ticketCategory, setTicketCategory] =
    useState<SupportTicket['category']>('TECHNICAL');
  const [ticketPriority, setTicketPriority] = useState<SupportTicket['priority']>('NORMAL');
  const [ticketCharacter, setTicketCharacter] = useState('');
  const [ticketSubject, setTicketSubject] = useState('');
  const [ticketDescription, setTicketDescription] = useState('');
  const [submittingTicket, setSubmittingTicket] = useState(false);

  const [selectedTicketId, setSelectedTicketId] = useState<string | null>(null);
  const [threadCache, setThreadCache] = useState<Record<string, TicketThreadPayload>>({});
  const [syncingThread, setSyncingThread] = useState(false);
  const [replyBody, setReplyBody] = useState('');
  const [sendingReply, setSendingReply] = useState(false);
  const [closingTicket, setClosingTicket] = useState(false);

  const ticketThread = selectedTicketId ? (threadCache[selectedTicketId] ?? null) : null;
  const unreadCount = notifications.filter((n) => !n.isRead).length;

  const threadCacheRef = useRef(threadCache);
  threadCacheRef.current = threadCache;
  const [syncInterrupted, setSyncInterrupted] = useState(false);
  const messageListRef = useRef<HTMLDivElement | null>(null);
  const stickToBottomRef = useRef(true);
  const lastScrolledTicketRef = useRef<string | null>(null);

  const fetchThread = useCallback(
    async (ticketId: string, showSpinner = false): Promise<boolean> => {
      threadAbortRef.current?.abort();
      const controller = new AbortController();
      threadAbortRef.current = controller;
      if (showSpinner) setSyncingThread(true);
      try {
        const thread = await apiClient.get<TicketThreadPayload>(`/account/tickets/${ticketId}`, {
          signal: controller.signal,
        });
        if (!mountedRef.current || controller.signal.aborted) return false;
        const previous = threadCacheRef.current[ticketId];
        if (previous && previous.ticket.status !== thread.ticket.status) {
          void onRefresh();
        }
        if (!previous || threadSignature(previous) !== threadSignature(thread)) {
          setThreadCache((prev) => ({ ...prev, [ticketId]: thread }));
        }
        return true;
      } catch {
        return false;
      } finally {
        if (showSpinner && mountedRef.current && threadAbortRef.current === controller) {
          setSyncingThread(false);
        }
      }
    },
    [onRefresh]
  );

  // Fetch thread immediately upon selection
  useEffect(() => {
    if (!selectedTicketId) return;
    void fetchThread(selectedTicketId, true);
  }, [selectedTicketId, fetchThread]);

  // Live two-way Discord polling while viewing an open Discord-linked ticket
  const activeTicketStatus = ticketThread?.ticket.status;
  const activeDiscordChannelId = ticketThread?.ticket.discordChannelId;
  useEffect(() => {
    setSyncInterrupted(false);
    if (!selectedTicketId || !activeDiscordChannelId || activeTicketStatus === 'CLOSED') {
      return;
    }
    let cancelled = false;
    let inFlight = false;
    let failures = 0;
    let timer: number | null = null;

    const schedule = (): void => {
      if (cancelled) return;
      timer = window.setTimeout(() => void poll(), POLL_INTERVAL_MS);
    };

    const poll = async (): Promise<void> => {
      timer = null;
      if (cancelled || inFlight) return;
      if (document.hidden) {
        schedule();
        return;
      }
      inFlight = true;
      const ok = await fetchThread(selectedTicketId, false);
      inFlight = false;
      if (cancelled) return;
      if (ok) {
        failures = 0;
        setSyncInterrupted(false);
      } else {
        failures += 1;
        if (failures >= 2) setSyncInterrupted(true);
      }
      schedule();
    };

    const onVisibilityChange = (): void => {
      if (document.hidden || cancelled || inFlight) return;
      if (timer !== null) {
        window.clearTimeout(timer);
        timer = null;
      }
      void poll();
    };

    document.addEventListener('visibilitychange', onVisibilityChange);
    schedule();
    return () => {
      cancelled = true;
      document.removeEventListener('visibilitychange', onVisibilityChange);
      if (timer !== null) window.clearTimeout(timer);
    };
  }, [selectedTicketId, activeDiscordChannelId, activeTicketStatus, fetchThread]);

  const threadMessageCount = ticketThread?.messages.length ?? 0;
  const lastMessageId = ticketThread?.messages[threadMessageCount - 1]?.id ?? null;
  useEffect(() => {
    const list = messageListRef.current;
    if (!list || !selectedTicketId) return;
    const initialLoad = lastScrolledTicketRef.current !== selectedTicketId;
    if (initialLoad || stickToBottomRef.current) {
      list.scrollTop = list.scrollHeight;
      stickToBottomRef.current = true;
      lastScrolledTicketRef.current = selectedTicketId;
    }
  }, [selectedTicketId, threadMessageCount, lastMessageId]);

  const handleMessageListScroll = (event: React.UIEvent<HTMLDivElement>): void => {
    const el = event.currentTarget;
    stickToBottomRef.current = el.scrollHeight - el.scrollTop - el.clientHeight <= 60;
  };

  const handleCreateTicket = async (event: React.FormEvent): Promise<void> => {
    event.preventDefault();
    onFeedback(null);
    setSubmittingTicket(true);
    try {
      const created = await apiClient.post<SupportTicket>('/account/tickets', {
        category: ticketCategory,
        priority: ticketPriority,
        subject: ticketSubject.trim(),
        description: ticketDescription.trim(),
        ...(ticketCharacter ? { characterName: ticketCharacter } : {}),
      });
      if (!mountedRef.current) return;
      const discordSuffix = created.discordChannelName
        ? ` · Synced to Discord (#${created.discordChannelName})`
        : '';
      onFeedback({
        type: 'success',
        text: `Support ticket ${created.id} submitted${discordSuffix}.`,
      });
      setTicketSubject('');
      setTicketDescription('');
      setSelectedTicketId(created.id);
      await onRefresh();
    } catch (err) {
      if (!mountedRef.current) return;
      const msg = err instanceof ApiClientError ? err.message : 'Unable to submit ticket.';
      onFeedback({ type: 'error', text: msg });
    } finally {
      if (mountedRef.current) setSubmittingTicket(false);
    }
  };

  const handleReplyTicket = async (event: React.FormEvent): Promise<void> => {
    event.preventDefault();
    if (!selectedTicketId || !replyBody.trim()) return;
    onFeedback(null);
    setSendingReply(true);
    try {
      await apiClient.post(`/account/tickets/${selectedTicketId}/messages`, {
        body: replyBody.trim(),
      });
      if (!mountedRef.current) return;
      setReplyBody('');
      await fetchThread(selectedTicketId, false);
    } catch (err) {
      if (!mountedRef.current) return;
      const msg = err instanceof ApiClientError ? err.message : 'Failed to post reply.';
      onFeedback({ type: 'error', text: msg });
    } finally {
      if (mountedRef.current) setSendingReply(false);
    }
  };

  const handleCloseTicket = async (): Promise<void> => {
    if (!selectedTicketId || closingTicket) return;
    onFeedback(null);
    setClosingTicket(true);
    try {
      await apiClient.post(`/account/tickets/${selectedTicketId}/close`, {});
      if (!mountedRef.current) return;
      onFeedback({
        type: 'success',
        text: `Ticket ${selectedTicketId} closed${ticketThread?.ticket.discordChannelName ? ' on Web & Discord' : ''}.`,
      });
      await fetchThread(selectedTicketId, false);
      await onRefresh();
    } catch (err) {
      if (!mountedRef.current) return;
      const msg = err instanceof ApiClientError ? err.message : 'Failed to close ticket.';
      onFeedback({ type: 'error', text: msg });
    } finally {
      if (mountedRef.current) setClosingTicket(false);
    }
  };

  return (
    <div className="store-layout">
      <div style={{ display: 'grid', gap: '24px' }}>
        <div>
          <span className="eyebrow" style={{ display: 'block', marginBottom: '12px' }}>
            Your Support Tickets · Discord Two-Way Sync
          </span>
          <div className="cp-table-wrap">
            <table className="cp-table">
              <thead>
                <tr>
                  <th>Ticket</th>
                  <th>Subject</th>
                  <th>Category</th>
                  <th>Status</th>
                  <th>Updated</th>
                </tr>
              </thead>
              <tbody>
                {tickets.length === 0 ? (
                  <tr>
                    <td colSpan={5} style={{ textAlign: 'center', color: 'var(--frost-400)' }}>
                      No support tickets submitted yet.
                    </td>
                  </tr>
                ) : (
                  tickets.map((t) => {
                    const isSelected = t.id === selectedTicketId;
                    return (
                      <tr
                        key={t.id}
                        style={{
                          cursor: 'pointer',
                          background: isSelected ? 'rgba(216, 176, 101, 0.08)' : undefined,
                        }}
                        tabIndex={0}
                        aria-current={isSelected ? 'true' : undefined}
                        onClick={() => setSelectedTicketId(t.id)}
                        onKeyDown={(event) => {
                          if (event.key === 'Enter' || event.key === ' ') {
                            event.preventDefault();
                            setSelectedTicketId(t.id);
                          }
                        }}
                      >
                        <td style={{ whiteSpace: 'nowrap', fontSize: '11px' }}>
                          <strong style={{ color: 'var(--frost-100)' }}>{t.id}</strong>
                          {t.discordChannelName ? (
                            <div
                              style={{
                                fontSize: '10px',
                                color: '#8ea1e1',
                                marginTop: '2px',
                              }}
                            >
                              #{t.discordChannelName}
                            </div>
                          ) : null}
                        </td>
                        <td>
                          {t.subject}
                          {t.characterName ? (
                            <span
                              style={{
                                marginLeft: '8px',
                                fontSize: '10px',
                                color: 'var(--frost-400)',
                              }}
                            >
                              [{t.characterName}]
                            </span>
                          ) : null}
                        </td>
                        <td>{t.category.replace(/_/g, ' ')}</td>
                        <td>
                          <span
                            className={`cp-badge${t.status === 'CLOSED' ? '' : ' is-gold'}`}
                          >
                            {t.status}
                          </span>
                        </td>
                        <td>{new Date(t.updatedAt).toLocaleDateString()}</td>
                      </tr>
                    );
                  })
                )}
              </tbody>
            </table>
          </div>
        </div>

        {ticketThread ? (
          <section className="cp-showcase">
            <div
              style={{
                display: 'flex',
                justifyContent: 'space-between',
                alignItems: 'flex-start',
                gap: '12px',
                flexWrap: 'wrap',
              }}
            >
              <div>
                <div style={{ display: 'flex', alignItems: 'center', gap: '8px', flexWrap: 'wrap' }}>
                  <span className="eyebrow" style={{ color: 'var(--cora-gold)' }}>
                    {ticketThread.ticket.id} · {ticketThread.ticket.status}
                  </span>
                  {ticketThread.ticket.discordChannelName ? (
                    <span
                      style={{
                        display: 'inline-flex',
                        alignItems: 'center',
                        gap: '5px',
                        padding: '2px 8px',
                        fontSize: '10px',
                        letterSpacing: '0.08em',
                        textTransform: 'uppercase',
                        borderRadius: '2px',
                        border: '1px solid rgba(88, 101, 242, 0.5)',
                        background: 'rgba(88, 101, 242, 0.16)',
                        color: '#b8c3ff',
                      }}
                    >
                      <span
                        style={{
                          width: '6px',
                          height: '6px',
                          borderRadius: '50%',
                          background:
                            ticketThread.ticket.status === 'CLOSED' ||
                            ticketThread.discordOpen === false
                              ? '#95a5a6'
                              : '#57f287',
                        }}
                      />
                      #{ticketThread.ticket.discordChannelName}
                      {ticketThread.discordSynced ? ' · Live' : ''}
                    </span>
                  ) : null}
                  {syncInterrupted ? (
                    <span className="cp-badge" role="status">
                      Live sync interrupted. Retrying…
                    </span>
                  ) : null}
                </div>
                <h3 style={{ marginTop: '4px' }}>{ticketThread.ticket.subject}</h3>
              </div>

              <div style={{ display: 'flex', gap: '8px', flexWrap: 'wrap' }}>
                {ticketThread.ticket.discordChannelId ? (
                  <button
                    type="button"
                    onClick={() => void fetchThread(ticketThread.ticket.id, true)}
                    disabled={syncingThread}
                    style={{
                      padding: '6px 12px',
                      fontSize: '10px',
                      letterSpacing: '0.14em',
                      textTransform: 'uppercase',
                      background: 'rgba(88, 101, 242, 0.16)',
                      border: '1px solid rgba(88, 101, 242, 0.45)',
                      color: '#c7d0ff',
                      cursor: syncingThread ? 'wait' : 'pointer',
                    }}
                  >
                    {syncingThread ? 'Syncing...' : 'Sync Discord'}
                  </button>
                ) : null}
                {ticketThread.ticket.status !== 'CLOSED' ? (
                  <button
                    type="button"
                    onClick={() => void handleCloseTicket()}
                    disabled={closingTicket}
                    style={{
                      padding: '6px 12px',
                      fontSize: '10px',
                      letterSpacing: '0.14em',
                      textTransform: 'uppercase',
                      background: 'rgba(201, 90, 90, 0.14)',
                      border: '1px solid rgba(201, 90, 90, 0.45)',
                      color: '#f2b8b8',
                      cursor: closingTicket ? 'wait' : 'pointer',
                    }}
                  >
                    {closingTicket ? 'Closing...' : 'Close Ticket'}
                  </button>
                ) : null}
              </div>
            </div>

            <div
              ref={messageListRef}
              onScroll={handleMessageListScroll}
              aria-live="polite"
              style={{
                marginTop: '14px',
                display: 'grid',
                gap: '10px',
                maxHeight: '300px',
                overflowY: 'auto',
              }}
            >
              {ticketThread.messages.map((msg) => {
                const isStaffMsg = Boolean(msg.sender_role);
                const isDiscordMsg = msg.source === 'discord';
                return (
                  <div
                    key={msg.id}
                    style={{
                      padding: '10px 12px',
                      border: '1px solid var(--rule)',
                      borderLeft: isStaffMsg
                        ? '3px solid #5865f2'
                        : '3px solid rgba(216, 176, 101, 0.55)',
                      background: isStaffMsg
                        ? 'rgba(88, 101, 242, 0.08)'
                        : 'rgba(4, 7, 13, 0.55)',
                      fontSize: '12px',
                    }}
                  >
                    <div
                      style={{
                        display: 'flex',
                        justifyContent: 'space-between',
                        gap: '8px',
                        color: 'var(--frost-400)',
                        fontSize: '11px',
                      }}
                    >
                      <div style={{ display: 'flex', alignItems: 'center', gap: '6px', flexWrap: 'wrap' }}>
                        <strong style={{ color: isStaffMsg ? '#c7d0ff' : 'var(--frost-100)' }}>
                          {msg.sender_username}
                        </strong>
                        {msg.sender_role ? (
                          <span
                            style={{
                              padding: '1px 6px',
                              fontSize: '9px',
                              letterSpacing: '0.08em',
                              textTransform: 'uppercase',
                              borderRadius: '2px',
                              background: 'rgba(88, 101, 242, 0.22)',
                              color: '#c7d0ff',
                            }}
                          >
                            {formatRoleLabel(msg.sender_role)}
                          </span>
                        ) : null}
                        {isDiscordMsg ? (
                          <span style={{ fontSize: '10px', color: '#8ea1e1' }}>via Discord</span>
                        ) : null}
                      </div>
                      <span>{new Date(msg.created_at).toLocaleString()}</span>
                    </div>
                    <p style={{ marginTop: '6px', whiteSpace: 'pre-wrap' }}>{msg.body}</p>
                  </div>
                );
              })}
            </div>

            {ticketThread.ticket.status === 'CLOSED' ? (
              <p
                style={{
                  marginTop: '14px',
                  padding: '10px 12px',
                  fontSize: '12px',
                  color: 'var(--frost-400)',
                  border: '1px dashed var(--rule)',
                  background: 'rgba(4, 7, 13, 0.45)',
                }}
              >
                This support ticket is closed. Submit a new ticket on the right if you need further
                assistance.
              </p>
            ) : (
              <form onSubmit={handleReplyTicket} className="login-form" style={{ marginTop: '14px' }}>
                <input
                  type="text"
                  value={replyBody}
                  onChange={(e) => setReplyBody(e.target.value)}
                  disabled={sendingReply}
                  placeholder={
                    ticketThread.ticket.discordChannelId
                      ? 'Write a reply (relayed live to Discord)...'
                      : 'Write a reply to staff...'
                  }
                />
                <button type="submit" className="cta" disabled={sendingReply}>
                  {sendingReply ? 'Sending...' : 'Send Reply'}
                </button>
              </form>
            )}
          </section>
        ) : null}

        <div>
          <span className="eyebrow" style={{ display: 'block', marginBottom: '12px' }}>
            Notifications ({unreadCount} unread)
          </span>
          <div className="cp-grid">
            {notifications.map((notif) => (
              <div
                key={notif.id}
                style={{
                  padding: '14px',
                  border: '1px solid var(--rule)',
                  background: 'rgba(7, 12, 21, 0.55)',
                  opacity: notif.isRead ? 0.6 : 1,
                }}
              >
                <div style={{ display: 'flex', justifyContent: 'space-between', gap: '8px' }}>
                  <strong style={{ fontSize: '13px' }}>{notif.title}</strong>
                  {!notif.isRead ? (
                    <button
                      type="button"
                      onClick={() => void onMarkNotificationRead(notif.id)}
                      style={{
                        background: 'none',
                        border: 0,
                        color: 'var(--cora-gold)',
                        fontSize: '10px',
                        letterSpacing: '0.14em',
                        textTransform: 'uppercase',
                        cursor: 'pointer',
                      }}
                    >
                      Mark Read
                    </button>
                  ) : null}
                </div>
                <p style={{ marginTop: '6px', fontSize: '12px', color: 'var(--frost-200)' }}>
                  {notif.message}
                </p>
              </div>
            ))}
          </div>
        </div>
      </div>

      <aside className="order-panel" aria-label="Submit Support Ticket">
        <span className="eyebrow">Covenant Desk · Discord Bridge</span>
        <h3>Submit Support Ticket</h3>
        <p className="order-note" style={{ marginTop: '6px' }}>
          Tickets automatically open a dedicated Discord support channel so Staff can reply live
          from Discord or the Web Portal.
        </p>
        <form onSubmit={handleCreateTicket} className="login-form" style={{ marginTop: '12px' }}>
          <label htmlFor="tkt-cat">Category</label>
          <select
            id="tkt-cat"
            value={ticketCategory}
            onChange={(e) => setTicketCategory(e.target.value as SupportTicket['category'])}
          >
            <option value="TECHNICAL">General / Technical</option>
            <option value="BUG_REPORT">Bug Report</option>
            <option value="BILLING">Billing</option>
            <option value="APPEAL">Account / Ban Appeal</option>
            <option value="PLAYER_REPORT">Player Report</option>
          </select>

          {characters.length > 0 ? (
            <>
              <label htmlFor="tkt-char">Character (Optional)</label>
              <select
                id="tkt-char"
                value={ticketCharacter}
                onChange={(e) => setTicketCharacter(e.target.value)}
              >
                <option value="">-- Account-wide / None --</option>
                {characters.map((ch) => (
                  <option key={ch.serial} value={ch.name}>
                    {ch.name} (Lv.{ch.level} {ch.className})
                  </option>
                ))}
              </select>
            </>
          ) : null}

          <label htmlFor="tkt-prio">Priority</label>
          <select
            id="tkt-prio"
            value={ticketPriority}
            onChange={(e) => setTicketPriority(e.target.value as SupportTicket['priority'])}
          >
            <option value="LOW">Low</option>
            <option value="NORMAL">Normal</option>
            <option value="HIGH">High</option>
            <option value="URGENT">Urgent</option>
          </select>

          <label htmlFor="tkt-sub">Subject</label>
          <input
            id="tkt-sub"
            type="text"
            required
            minLength={4}
            value={ticketSubject}
            onChange={(e) => setTicketSubject(e.target.value)}
            placeholder="Short issue summary"
          />

          <label htmlFor="tkt-desc">Description</label>
          <textarea
            id="tkt-desc"
            required
            minLength={10}
            rows={4}
            value={ticketDescription}
            onChange={(e) => setTicketDescription(e.target.value)}
            placeholder="Describe your issue in detail..."
          />

          <button type="submit" className="cta" disabled={submittingTicket} style={{ marginTop: '8px' }}>
            {submittingTicket ? 'Creating Ticket...' : 'Submit Ticket'}
          </button>
        </form>
      </aside>
    </div>
  );
});
