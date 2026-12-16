import React, { useId, useMemo, useState } from 'react';
import type { PopulationHistoryPoint } from '@reforged-faith/shared-contracts';

export interface PopulationHistoryChartProps {
  points: PopulationHistoryPoint[];
  loading?: boolean;
  compact?: boolean;
  onClickCompact?: () => void;
}

interface NormalizedSample extends PopulationHistoryPoint {
  total: number;
}

function formatShortTime(iso: string): string {
  const ms = Date.parse(iso);
  if (Number.isNaN(ms)) return 'Now';
  return new Date(ms).toLocaleTimeString([], {
    hour: '2-digit',
    minute: '2-digit',
  });
}

function buildPolyline(
  samples: NormalizedSample[],
  pick: (s: NormalizedSample) => number,
  width: number,
  height: number,
  padX: number,
  padTop: number,
  padBottom: number,
  yMax: number,
): string {
  const innerW = width - padX * 2;
  const innerH = height - padTop - padBottom;
  const denom = Math.max(1, samples.length - 1);

  return samples
    .map((sample, idx) => {
      const x = padX + (idx / denom) * innerW;
      const ratio = yMax > 0 ? Math.min(1, Math.max(0, pick(sample) / yMax)) : 0;
      const y = padTop + innerH - ratio * innerH;
      return `${x.toFixed(1)},${y.toFixed(1)}`;
    })
    .join(' ');
}

function buildAreaPath(
  samples: NormalizedSample[],
  pick: (s: NormalizedSample) => number,
  width: number,
  height: number,
  padX: number,
  padTop: number,
  padBottom: number,
  yMax: number,
): string {
  if (samples.length === 0) return '';
  const innerW = width - padX * 2;
  const innerH = height - padTop - padBottom;
  const baselineY = padTop + innerH;
  const denom = Math.max(1, samples.length - 1);

  const coords = samples.map((sample, idx) => {
    const x = padX + (idx / denom) * innerW;
    const ratio = yMax > 0 ? Math.min(1, Math.max(0, pick(sample) / yMax)) : 0;
    const y = padTop + innerH - ratio * innerH;
    return { x, y };
  });

  const first = coords[0]!;
  const last = coords[coords.length - 1]!;
  const lineSegments = coords.map((pt) => `L ${pt.x.toFixed(1)} ${pt.y.toFixed(1)}`).join(' ');
  return `M ${first.x.toFixed(1)} ${baselineY.toFixed(1)} ${lineSegments} L ${last.x.toFixed(1)} ${baselineY.toFixed(1)} Z`;
}

export const PopulationHistoryChart = React.memo(function PopulationHistoryChart({
  points,
  loading = false,
  compact = false,
  onClickCompact,
}: PopulationHistoryChartProps): React.ReactElement {
  const [hoverIndex, setHoverIndex] = useState<number | null>(null);
  const gradientUid = useId().replace(/:/g, '');
  const compactGradId = `etherPulseCompactGrad-${gradientUid}`;
  const fullGradId = `novusPopAreaGrad-${gradientUid}`;

  const samples = useMemo<NormalizedSample[]>(() => {
    const mapped = points.map((p) => {
      const raceSum = p.bellato + p.cora + p.accretia;
      return {
        ...p,
        total: Math.max(p.avgUsers, raceSum),
      };
    });

    if (mapped.length === 1) {
      const single = mapped[0]!;
      const prevTime = new Date(
        (Number.isNaN(Date.parse(single.recordedAt)) ? Date.now() : Date.parse(single.recordedAt)) -
          5 * 60_000,
      ).toISOString();
      return [{ ...single, id: 0, recordedAt: prevTime }, single];
    }

    return mapped;
  }, [points]);

  const stats = useMemo(() => {
    if (samples.length === 0) {
      return { latest: 0, peak: 0, avg: 0, worldName: 'RF NOVUS', scaleMax: 10 };
    }
    const latestSample = samples[samples.length - 1]!;
    let peak = 0;
    let sum = 0;
    for (const s of samples) {
      const candidatePeak = Math.max(s.total, s.maxUsers);
      if (candidatePeak > peak) peak = candidatePeak;
      sum += s.total;
    }
    const avg = Math.round(sum / samples.length);
    const scaleMax = Math.max(8, Math.ceil(peak * 1.2));
    return {
      latest: latestSample.total,
      peak,
      avg,
      worldName: latestSample.worldName || 'RF NOVUS',
      scaleMax,
    };
  }, [samples]);

  if (compact) {
    const width = 188;
    const height = 30;
    const latestSample = samples[samples.length - 1];
    const linePts =
      samples.length > 0
        ? buildPolyline(samples, (s) => s.total, width, height, 2, 4, 3, stats.scaleMax)
        : '';
    const areaPath =
      samples.length > 0
        ? buildAreaPath(samples, (s) => s.total, width, height, 2, 4, 3, stats.scaleMax)
        : '';

    const b = latestSample?.bellato ?? 0;
    const c = latestSample?.cora ?? 0;
    const a = latestSample?.accretia ?? 0;
    const raceSum = Math.max(1, b + c + a);
    const bPct = (b / raceSum) * 100;
    const cPct = (c / raceSum) * 100;
    const aPct = Math.max(0, 100 - bPct - cPct);

    return (
      <button
        type="button"
        onClick={onClickCompact}
        className="novus-pulse-ribbon pointer"
        aria-label="View Live Realm Population History"
      >
        <div className="novus-pulse-head">
          <span className="eyebrow">
            <i className="players-online-dot" aria-hidden="true" />
            Players Online
          </span>
          <span className="novus-pulse-arrow" aria-hidden="true">
            →
          </span>
        </div>

        <div className="novus-pulse-figure">
          <strong>{stats.latest.toLocaleString()}</strong>
          <span>In-Game · RF Novus</span>
        </div>

        <svg
          viewBox={`0 0 ${width} ${height}`}
          width="100%"
          height={height}
          preserveAspectRatio="none"
          aria-hidden="true"
          style={{ display: 'block', overflow: 'visible' }}
        >
          <defs>
            <linearGradient id={compactGradId} x1="0" y1="0" x2="0" y2="1">
              <stop offset="0%" stopColor="rgba(216, 176, 101, 0.28)" />
              <stop offset="100%" stopColor="rgba(216, 176, 101, 0.0)" />
            </linearGradient>
          </defs>
          {areaPath ? <path d={areaPath} fill={`url(#${compactGradId})`} /> : null}
          {linePts ? (
            <polyline
              fill="none"
              stroke="#d8b065"
              strokeWidth="1.35"
              points={linePts}
            />
          ) : null}
        </svg>

        <div className="novus-pulse-factions" aria-hidden="true">
          <i style={{ width: `${bPct.toFixed(1)}%`, background: '#8fc9ea' }} />
          <i style={{ width: `${cPct.toFixed(1)}%`, background: '#d8b065' }} />
          <i style={{ width: `${aPct.toFixed(1)}%`, background: '#e66a54' }} />
        </div>
      </button>
    );
  }

  const width = 760;
  const height = 224;
  const padX = 36;
  const padTop = 18;
  const padBottom = 30;
  const innerW = width - padX * 2;
  const innerH = height - padTop - padBottom;

  const totalArea = buildAreaPath(
    samples,
    (s) => s.total,
    width,
    height,
    padX,
    padTop,
    padBottom,
    stats.scaleMax,
  );
  const totalLine = buildPolyline(
    samples,
    (s) => s.total,
    width,
    height,
    padX,
    padTop,
    padBottom,
    stats.scaleMax,
  );
  const bellatoLine = buildPolyline(
    samples,
    (s) => s.bellato,
    width,
    height,
    padX,
    padTop,
    padBottom,
    stats.scaleMax,
  );
  const coraLine = buildPolyline(
    samples,
    (s) => s.cora,
    width,
    height,
    padX,
    padTop,
    padBottom,
    stats.scaleMax,
  );
  const accretiaLine = buildPolyline(
    samples,
    (s) => s.accretia,
    width,
    height,
    padX,
    padTop,
    padBottom,
    stats.scaleMax,
  );

  const activeIdx =
    hoverIndex !== null && hoverIndex >= 0 && hoverIndex < samples.length
      ? hoverIndex
      : samples.length > 0
        ? samples.length - 1
        : null;
  const activeSample = activeIdx !== null ? samples[activeIdx] : null;
  const activeX =
    activeIdx !== null && samples.length > 1
      ? padX + (activeIdx / (samples.length - 1)) * innerW
      : padX + innerW;

  const handleSvgPointerMove = (event: React.PointerEvent<SVGSVGElement>): void => {
    if (samples.length === 0) return;
    const svg = event.currentTarget;
    let relX: number;
    const ctm = svg.getScreenCTM?.();
    if (ctm && typeof svg.createSVGPoint === 'function') {
      const pt = svg.createSVGPoint();
      pt.x = event.clientX;
      pt.y = event.clientY;
      relX = pt.matrixTransform(ctm.inverse()).x;
    } else {
      const rect = svg.getBoundingClientRect();
      if (rect.width <= 0) return;
      relX = ((event.clientX - rect.left) / rect.width) * width;
    }
    const clamped = Math.max(padX, Math.min(width - padX, relX));
    const idx = Math.round(((clamped - padX) / innerW) * Math.max(1, samples.length - 1));
    setHoverIndex(Math.max(0, Math.min(samples.length - 1, idx)));
  };

  return (
    <section
      className="cp-showcase"
      aria-label="Live Population History Chart"
      style={{ marginTop: '20px', padding: '20px 22px' }}
    >
      <div
        style={{
          display: 'flex',
          justifyContent: 'space-between',
          alignItems: 'flex-start',
          flexWrap: 'wrap',
          gap: '14px',
          marginBottom: '14px',
        }}
      >
        <div>
          <span className="eyebrow" style={{ color: 'var(--cora-gold)' }}>
            5-Minute Telemetry Archive · {stats.worldName}
          </span>
          <h4
            style={{
              margin: '6px 0 4px',
              fontFamily: 'var(--display)',
              fontSize: '20px',
              fontWeight: 500,
              color: 'var(--frost-100)',
            }}
          >
            Tri-Faction Population History
          </h4>
        </div>

        <div style={{ display: 'flex', flexWrap: 'wrap', gap: '8px', alignItems: 'center' }}>
          <span className="cp-badge is-gold">Peak: {stats.peak.toLocaleString()}</span>
          <span className="cp-badge">Avg: {stats.avg.toLocaleString()}</span>
          <span className="cp-badge">{points.length} Snapshots</span>
        </div>
      </div>

      {loading && samples.length === 0 ? (
        <p style={{ color: 'var(--frost-400)', fontSize: '13px', margin: '18px 0' }}>
          Synchronizing 5-minute population history from Synaptix-AuthServer...
        </p>
      ) : samples.length === 0 ? (
        <p style={{ color: 'var(--frost-400)', fontSize: '13px', margin: '18px 0' }}>
          Awaiting initial population snapshot from Synaptix-AuthServer.
        </p>
      ) : (
        <>
          <div
            style={{
              display: 'flex',
              justifyContent: 'space-between',
              alignItems: 'center',
              flexWrap: 'wrap',
              gap: '12px',
              padding: '8px 12px',
              marginBottom: '10px',
              background: 'rgba(5, 9, 16, 0.52)',
              border: '1px solid var(--rule)',
              fontSize: '11px',
              fontVariantNumeric: 'tabular-nums',
            }}
          >
            <span style={{ color: 'var(--frost-300)' }}>
              {activeSample ? formatShortTime(activeSample.recordedAt) : 'Latest'}
            </span>
            <div style={{ display: 'flex', flexWrap: 'wrap', gap: '14px' }}>
              <span style={{ color: 'var(--frost-100)' }}>
                Total: <strong>{activeSample?.total ?? 0}</strong>
              </span>
              <span style={{ color: '#8fc9ea' }}>
                Bellato: <strong>{activeSample?.bellato ?? 0}</strong>
              </span>
              <span style={{ color: '#d8b065' }}>
                Cora: <strong>{activeSample?.cora ?? 0}</strong>
              </span>
              <span style={{ color: '#e66a54' }}>
                Accretia: <strong>{activeSample?.accretia ?? 0}</strong>
              </span>
            </div>
          </div>

          <div style={{ width: '100%', overflow: 'hidden' }}>
            <svg
              viewBox={`0 0 ${width} ${height}`}
              preserveAspectRatio="xMidYMid meet"
              role="img"
              aria-label="Tri-faction online player population history chart"
              onPointerMove={handleSvgPointerMove}
              onPointerLeave={() => setHoverIndex(null)}
              style={{
                display: 'block',
                width: '100%',
                height: 'auto',
                maxHeight: '280px',
                aspectRatio: `${width} / ${height}`,
                cursor: 'crosshair',
              }}
            >
              <defs>
                <linearGradient id={fullGradId} x1="0" y1="0" x2="0" y2="1">
                  <stop offset="0%" stopColor="rgba(216, 176, 101, 0.24)" />
                  <stop offset="100%" stopColor="rgba(216, 176, 101, 0.01)" />
                </linearGradient>
              </defs>

              {[0, 0.5, 1].map((tick) => {
                const y = padTop + innerH - tick * innerH;
                const val = Math.round(tick * stats.scaleMax);
                return (
                  <g key={tick}>
                    <line
                      x1={padX}
                      y1={y}
                      x2={width - padX}
                      y2={y}
                      stroke="rgba(255, 255, 255, 0.08)"
                      strokeDasharray={tick === 0 ? undefined : '3 4'}
                    />
                    <text
                      x={padX - 8}
                      y={y + 3}
                      textAnchor="end"
                      fill="rgba(195, 207, 224, 0.58)"
                      fontSize="9.5"
                    >
                      {val}
                    </text>
                  </g>
                );
              })}

              {totalArea ? <path d={totalArea} fill={`url(#${fullGradId})`} /> : null}
              {totalLine ? (
                <polyline
                  fill="none"
                  stroke="rgba(242, 238, 229, 0.85)"
                  strokeWidth="1.8"
                  points={totalLine}
                />
              ) : null}
              {bellatoLine ? (
                <polyline
                  fill="none"
                  stroke="#8fc9ea"
                  strokeWidth="1.35"
                  strokeOpacity="0.9"
                  points={bellatoLine}
                />
              ) : null}
              {coraLine ? (
                <polyline
                  fill="none"
                  stroke="#d8b065"
                  strokeWidth="1.5"
                  strokeOpacity="0.95"
                  points={coraLine}
                />
              ) : null}
              {accretiaLine ? (
                <polyline
                  fill="none"
                  stroke="#e66a54"
                  strokeWidth="1.35"
                  strokeOpacity="0.9"
                  points={accretiaLine}
                />
              ) : null}

              {activeSample ? (
                <line
                  x1={activeX}
                  y1={padTop}
                  x2={activeX}
                  y2={padTop + innerH}
                  stroke="rgba(216, 176, 101, 0.45)"
                  strokeDasharray="2 3"
                />
              ) : null}

              <text
                x={padX}
                y={height - 8}
                textAnchor="start"
                fill="rgba(195, 207, 224, 0.58)"
                fontSize="9.5"
              >
                {formatShortTime(samples[0]!.recordedAt)}
              </text>
              <text
                x={width - padX}
                y={height - 8}
                textAnchor="end"
                fill="rgba(216, 176, 101, 0.85)"
                fontSize="9.5"
              >
                {formatShortTime(samples[samples.length - 1]!.recordedAt)} · LIVE
              </text>
            </svg>
          </div>
        </>
      )}
    </section>
  );
});
