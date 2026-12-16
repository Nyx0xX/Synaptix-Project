import React, { useCallback, useEffect, useRef, useState } from 'react';
import type { AuditLogEntry, AuditVerifyResult } from '@reforged-faith/shared-contracts';
import { ApiClientError, apiClient } from '../../../configuration/apiClient.js';

export interface StaffAuditSectionProps {
  auditLogs: AuditLogEntry[];
}

export function StaffAuditSection({ auditLogs }: StaffAuditSectionProps): React.ReactElement {
  const [verifyResult, setVerifyResult] = useState<AuditVerifyResult | null>(null);
  const [verifying, setVerifying] = useState(false);
  const [verifyError, setVerifyError] = useState<string | null>(null);
  const [verifiedAt, setVerifiedAt] = useState<string | null>(null);
  const mountedRef = useRef(true);
  const verifyAbortRef = useRef<AbortController | null>(null);

  useEffect(() => {
    mountedRef.current = true;
    return () => {
      mountedRef.current = false;
      verifyAbortRef.current?.abort();
    };
  }, []);

  const runVerification = useCallback(async () => {
    verifyAbortRef.current?.abort();
    const controller = new AbortController();
    verifyAbortRef.current = controller;
    setVerifying(true);
    setVerifyError(null);
    try {
      const res = await apiClient.get<AuditVerifyResult>('/administration/audit-logs/verify', {
        signal: controller.signal,
      });
      if (!mountedRef.current || controller.signal.aborted) return;
      setVerifyResult(res);
      setVerifiedAt(new Date().toLocaleTimeString());
    } catch (err) {
      if (!mountedRef.current || controller.signal.aborted) return;
      if (err instanceof DOMException && err.name === 'AbortError') return;
      const msg =
        err instanceof ApiClientError
          ? err.message
          : 'Unable to verify cryptographic audit chain.';
      setVerifyError(msg);
    } finally {
      if (mountedRef.current && verifyAbortRef.current === controller) {
        setVerifying(false);
      }
    }
  }, []);

  useEffect(() => {
    void runVerification();
  }, [runVerification, auditLogs.length]);

  const isIntact = verifyResult ? verifyResult.valid : !verifyError;
  const checkedCount = verifyResult?.checkedCount ?? auditLogs.length;

  return (
    <div style={{ display: 'grid', gap: '20px' }}>
      <section
        className="cp-showcase"
        aria-label="SHA-256 Tamper-Evident Chain Status"
        style={{
          padding: '22px 26px',
          borderColor: isIntact ? 'rgba(216, 176, 101, 0.42)' : 'rgba(201, 90, 90, 0.72)',
        }}
      >
        <div
          style={{
            display: 'flex',
            justifyContent: 'space-between',
            alignItems: 'center',
            flexWrap: 'wrap',
            gap: '16px',
          }}
        >
          <div style={{ minWidth: 0, flex: 1 }}>
            <div style={{ display: 'flex', alignItems: 'center', gap: '10px', flexWrap: 'wrap' }}>
              <span
                className="eyebrow"
                style={{ color: isIntact ? 'var(--cora-gold)' : '#e59a9a' }}
              >
                SHA-256 Tamper-Evident Chain Status
              </span>
              <span
                className={`cp-badge${isIntact ? ' is-gold' : ''}`}
                style={
                  !isIntact
                    ? {
                        borderColor: 'rgba(201, 90, 90, 0.72)',
                        color: '#e59a9a',
                        background: 'rgba(201, 90, 90, 0.12)',
                      }
                    : undefined
                }
              >
                {verifyError
                  ? 'VERIFICATION ERROR'
                  : isIntact
                    ? 'SHA-256 VERIFIED'
                    : 'TAMPER WARNING'}
              </span>
            </div>

            <h3
              style={{
                margin: '10px 0 6px',
                fontSize: 'clamp(18px, 2vw, 24px)',
                color: isIntact ? 'var(--cora-gold)' : '#f2a7a7',
              }}
            >
              {verifyError
                ? `Audit Chain Verification Error · ${verifyError}`
                : isIntact
                  ? `Chain Intact · ${checkedCount.toLocaleString()} Entries Cryptographically Verified`
                  : `Chain Integrity Broken · Hash Mismatch at Entry ${verifyResult?.brokenAtId ?? 'Unknown'}`}
            </h3>

            <p
              style={{
                margin: 0,
                fontSize: '11px',
                fontFamily: 'var(--tech)',
                color: 'var(--frost-400)',
                overflowWrap: 'anywhere',
              }}
            >
              Head SHA-256:{' '}
              <code style={{ color: 'var(--frost-200)' }}>
                {verifyResult?.headHash ?? 'GENESIS_HEAD'}
              </code>
              {verifiedAt ? ` · Verified at ${verifiedAt}` : ''}
            </p>
          </div>

          <button
            type="button"
            className="cta"
            disabled={verifying}
            onClick={() => void runVerification()}
          >
            {verifying ? 'Verifying…' : 'Re-Verify Chain'}
          </button>
        </div>
      </section>

      <div className="cp-table-wrap">
        <table className="cp-table">
          <thead>
            <tr>
              <th>Timestamp</th>
              <th>Actor</th>
              <th>Action</th>
              <th>Target</th>
              <th>Reason</th>
            </tr>
          </thead>
          <tbody>
            {auditLogs.length === 0 ? (
              <tr>
                <td colSpan={5} style={{ textAlign: 'center', color: 'var(--frost-400)' }}>
                  No audit log entries recorded.
                </td>
              </tr>
            ) : (
              auditLogs.map((l) => (
                <tr key={l.id}>
                  <td>{new Date(l.createdAt).toLocaleString()}</td>
                  <td>
                    {l.actorUsername} <span className="cp-badge is-gold">{l.actorRole}</span>
                  </td>
                  <td>
                    <span className="cp-badge">{l.action}</span>
                  </td>
                  <td>
                    {l.targetType}:{l.targetId}
                  </td>
                  <td>{l.reason}</td>
                </tr>
              ))
            )}
          </tbody>
        </table>
      </div>
    </div>
  );
}
