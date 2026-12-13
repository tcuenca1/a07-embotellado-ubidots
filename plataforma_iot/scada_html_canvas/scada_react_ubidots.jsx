// Componente React para Ubidots STEM -> "Build your own" (React HTML Canvas)
// Replica el sinóptico SCADA animado del Hemi 1 (Caso A07 — Grupo 8) conectado en vivo al ESP32
import React, { useEffect, useRef, useState } from 'react';
import { useWidgetEvents } from '@ubidots/react-html-canvas';

const SLOT = [210, 390, 570, 750, 930];
const PITCH = 180;
const BELT_Y = 300;
const EXIT_X = 1110;
const BOTTLE_D = 'M-6 208 L6 208 L6 222 Q17 230 17 244 L17 295 Q17 300 12 300 L-12 300 Q-17 300 -17 295 L-17 244 Q-17 230 -6 222 Z';

function chipStyle(state) {
  if (state === 'BLOQUEADA') return { fill: '#c62f2a', ink: '#ffffff', stroke: '#c62f2a' };
  if (state === 'RECHAZO' || state === 'FALTA TAPA' || state === 'SUBLLENADO' || state === 'DERRAME')
    return { fill: '#d9930d', ink: '#1b2229', stroke: '#d9930d' };
  if (/LLENANDO|TAPANDO|ETIQUETANDO/.test(state)) return { fill: '#e8f1fb', ink: '#2f6fb3', stroke: '#9db8d6' };
  if (state === 'OK' || state === 'LISTA') return { fill: '#e6f2ea', ink: '#2e7d4f', stroke: '#a3cbb1' };
  return { fill: '#e2e5e8', ink: '#4a5560', stroke: '#b4bcc4' };
}

export default function App() {
  const { lastValues } = useWidgetEvents();
  const [live, setLive] = useState({
    nivel: 95, vel: 0, ok: 0, rej: 0, est: 0, ack: 0, falla: 0, efi: 100
  });
  const [frame, setFrame] = useState({ phase: 0, beltX: 0, rollDeg: 0, cycleId: 0, exiting: [] });
  const stateRef = useRef(live);
  stateRef.current = live;

  useEffect(() => {
    if (!lastValues) return;
    const next = { ...stateRef.current };
    const items = Array.isArray(lastValues) ? lastValues : Object.values(lastValues);
    items.forEach((v) => {
      if (!v) return;
      const lbl = (v.label || v.variableLabel || v.name || '').toLowerCase();
      const val = Number(v.value ?? v.lastValue?.value);
      if (Number.isNaN(val)) return;
      if (lbl.includes('nivel_llenado')) next.nivel = val;
      else if (lbl.includes('velocidad_linea')) next.vel = val;
      else if (lbl.includes('envases_contados')) next.ok = Math.round(val);
      else if (lbl.includes('envases_rechazados')) next.rej = Math.round(val);
      else if (lbl.includes('estado_estaciones')) next.est = Math.round(val);
      else if (lbl.includes('estado_linea_ack')) next.ack = Math.round(val);
      else if (lbl.includes('codigo_falla')) next.falla = Math.round(val);
      else if (lbl.includes('eficiencia_pct')) next.efi = val;
    });
    setLive(next);
  }, [lastValues]);

  useEffect(() => {
    let rafId;
    let lastT = performance.now();
    let phase = 0;
    let beltX = 0;
    let rollDeg = 0;
    let cycleId = 0;
    let exiting = [];

    const tick = (now) => {
      const dt = Math.min(0.08, (now - lastT) / 1000);
      lastT = now;
      const s = stateRef.current;
      const running = s.ack === 1 && s.vel > 0.5 && s.falla !== 4;

      if (running) {
        const cyclesPerSec = s.vel / 60;
        phase += cyclesPerSec * dt;
        if (phase >= 1) {
          phase -= 1;
          cycleId += 1;
          const isReject = s.nivel < 85 || s.nivel > 98 || s.falla === 3;
          const cause = s.falla === 3 ? 'SIN TAPA' : (s.nivel < 85 ? 'NIVEL BAJO' : (s.nivel > 98 ? 'DERRAME' : ''));
          exiting = [...exiting.slice(-2), { id: cycleId, t: 0, reject: isReject, fill: s.nivel, cause }];
        }
        const TRANSFER = 0.38;
        if (phase < TRANSFER) {
          beltX = (beltX + (PITCH / TRANSFER) * cyclesPerSec * dt) % 30;
        } else {
          rollDeg = (rollDeg + 220 * dt) % 360;
        }
      }

      exiting = exiting
        .map((e) => ({ ...e, t: e.t + dt / 0.75 }))
        .filter((e) => e.t < 1);

      setFrame({ phase, beltX, rollDeg, cycleId, exiting });
      rafId = requestAnimationFrame(tick);
    };

    rafId = requestAnimationFrame(tick);
    return () => cancelAnimationFrame(rafId);
  }, []);

  const TRANSFER = 0.38;
  const running = live.ack === 1 && live.vel > 0.5 && live.falla !== 4;
  const moveFrac = running && frame.phase < TRANSFER ? frame.phase / TRANSFER : 1;
  const inWork = running && frame.phase >= TRANSFER;
  const workFrac = inWork ? (frame.phase - TRANSFER) / (1 - TRANSFER) : 0;

  const pct = Math.max(0, Math.min(100, live.nivel));
  const fillReject = pct < 85 || pct > 98;
  const isNoCap = live.falla === 3;
  const isBlocked = live.falla === 4;

  // Estados de chips
  const stFiller = isBlocked ? 'BLOQUEADA' : (inWork ? 'LLENANDO' : (running ? 'LISTA' : 'PARO'));
  const stCapper = isBlocked ? 'BLOQUEADA' : (isNoCap ? 'FALTA TAPA' : (inWork ? 'TAPANDO' : (running ? 'LISTA' : 'PARO')));
  const stLabel  = isBlocked ? 'BLOQUEADA' : (inWork ? 'ETIQUETANDO' : (running ? 'LISTA' : 'PARO'));
  const stInsp   = isBlocked ? 'BLOQUEADA' : ((fillReject || isNoCap) ? 'RECHAZO' : (running ? 'OK' : 'PARO'));

  const bannerMap = {
    0: running ? { title: 'PRODUCIENDO', bg: '#ecfdf3', border: '#2e7d4f', ink: '#14532d' }
               : { title: 'DETENIDA', bg: '#f1f5f9', border: '#64748b', ink: '#334155' },
    1: { title: 'ALARMA: SUBLLENADO (<85%)', bg: '#fffbeb', border: '#d9930d', ink: '#92400e' },
    2: { title: 'ALARMA: SOBRELLENADO (>98%)', bg: '#fef2f2', border: '#c62f2a', ink: '#991b1b' },
    3: { title: 'ALARMA: FALTA DE TAPAS', bg: '#fffbeb', border: '#d9930d', ink: '#92400e' },
    4: { title: 'BLOQUEADA — PARO DE SEGURIDAD', bg: '#fef2f2', border: '#c62f2a', ink: '#991b1b' }
  };
  const banner = bannerMap[live.falla] || bannerMap[0];

  // Botellas activas en las 5 posiciones (Entrada, Llenado, Tapado, Etiquetado, Inspección)
  const bottles = [
    { slot: 0, fill: 0, capped: false, labeled: false, reject: false, cause: '' },
    { slot: 1, fill: inWork ? pct * workFrac : (running ? 0 : pct), capped: false, labeled: false, reject: false, cause: '' },
    { slot: 2, fill: pct, capped: !isNoCap && (inWork ? workFrac > 0.55 : true), labeled: false, reject: isNoCap, cause: isNoCap ? 'SIN TAPA' : '' },
    { slot: 3, fill: pct, capped: !isNoCap, labeled: inWork ? workFrac > 0.5 : true, reject: isNoCap, cause: '' },
    { slot: 4, fill: pct, capped: !isNoCap, labeled: true, reject: fillReject || isNoCap, cause: isNoCap ? 'SIN TAPA' : (pct < 85 ? 'NIVEL BAJO' : (pct > 98 ? 'DERRAME' : '')) }
  ];

  const renderBottle = (b, x, y, opacity = 1, key) => {
    const h = (92 * Math.max(0, Math.min(100, b.fill))) / 100;
    return (
      <g key={key} transform={`translate(${x.toFixed(1)}, ${y.toFixed(1)})`} style={{ opacity }}>
        <rect x="-18" y={(300 - h).toFixed(1)} width="36" height={h.toFixed(1)} fill="#c9772b" clipPath="url(#a07-bclip)" />
        <path d={BOTTLE_D} fill="rgba(246,248,249,0.35)" stroke={b.reject ? '#c62f2a' : '#5f6b77'} strokeWidth={b.reject ? 2.8 : 1.5} />
        {b.labeled && <rect x="-17" y="252" width="34" height="26" fill="#e9d27a" stroke="#a68f2a" strokeWidth="0.8" />}
        {b.capped && <rect x="-8" y="199" width="16" height="10" rx="2" fill="#2b333b" />}
        {b.reject && b.cause && (
          <text x="0" y="191" textAnchor="middle" fill="#c62f2a" fontSize="11" fontWeight="700">✖ {b.cause}</text>
        )}
      </g>
    );
  };

  const renderChip = (x, y, text) => {
    const st = chipStyle(text);
    return (
      <g>
        <rect x={x - 52} y={y - 11} width="104" height="18" rx="3" fill={st.fill} stroke={st.stroke} />
        <text x={x} y={y + 2} textAnchor="middle" fill={st.ink} fontSize="10" fontWeight="700">{text}</text>
      </g>
    );
  };

  const F = SLOT[1], C = SLOT[2], L = SLOT[3], I = SLOT[4];
  const fillingNow = inWork && !isBlocked;
  const cappingNow = inWork && !isBlocked && !isNoCap;
  const flowRate = running ? Math.round(240 + live.vel * 2.2) : 0;

  return (
    <div style={{ fontFamily: 'Segoe UI, system-ui, sans-serif', background: '#f4f6f8', padding: '10px 12px', height: '100vh', boxSizing: 'border-box', display: 'flex', flexDirection: 'column', justifyContent: 'space-between' }}>
      {/* Barra superior estilo Hemi 1 */}
      <div style={{ display: 'flex', justifyContent: 'space-between', alignItems: 'center', background: banner.bg, borderLeft: `5px solid ${banner.border}`, border: `1px solid ${banner.border}44`, borderRadius: '6px', padding: '6px 12px' }}>
        <div>
          <span style={{ fontSize: '11px', fontWeight: 700, color: '#64748b', letterSpacing: '0.5px', display: 'block' }}>A07 · LÍNEA DE EMBOTELLADO AUTOMATIZADA (ESP32 REAL)</span>
          <span style={{ fontSize: '15px', fontWeight: 800, color: banner.ink }}>{banner.title}</span>
        </div>
        <div style={{ display: 'flex', gap: '14px', fontSize: '12px', color: '#334155', fontWeight: 600 }}>
          <span>Nivel Pot: <b>{pct.toFixed(1)} %</b></span>
          <span>Vel: <b>{live.vel.toFixed(1)} env/min</b></span>
          <span>Calidad: <b>{live.efi.toFixed(1)} %</b></span>
        </div>
      </div>

      {/* Sinóptico SVG animado idéntico al Hemi 1 */}
      <div style={{ flex: 1, background: '#ffffff', border: '1px solid #d5dbe1', borderRadius: '6px', margin: '6px 0', display: 'flex', alignItems: 'center', justifyContent: 'center', overflow: 'hidden' }}>
        <svg viewBox="0 0 1200 380" preserveAspectRatio="xMidYMid meet" style={{ width: '100%', height: '100%' }}>
          <defs>
            <clipPath id="a07-bclip"><path d={BOTTLE_D} /></clipPath>
            <pattern id="a07-beltpat" width="30" height="16" patternUnits="userSpaceOnUse" patternTransform={`translate(${frame.beltX.toFixed(1)}, 0)`}>
              <rect width="30" height="16" fill="#6f7a85" />
              <rect width="4" height="16" fill="#59636d" />
            </pattern>
          </defs>

          {/* Mesa de alimentación */}
          <rect x="18" y="222" width="140" height="78" rx="4" fill="#cfd4d9" stroke="#8b96a1" />
          {Array.from({ length: 30 }).map((_, idx) => (
            <circle key={idx} cx={30 + (idx % 10) * 13} cy={240 + Math.floor(idx / 10) * 18} r="5.5" fill="#f6f8f9" stroke="#5f6b77" />
          ))}
          <text x="88" y="205" textAnchor="middle" fill="#334155" fontSize="12" fontWeight="700">Mesa de alimentación</text>
          <text x="88" y="335" textAnchor="middle" fill="#4a5560" fontSize="11">30 envases</text>
          {renderChip(88, 352, 'OK')}

          {/* Banda transportadora */}
          <rect x="160" y={BELT_Y} width="930" height="16" fill="url(#a07-beltpat)" stroke="#4a555f" />
          <circle cx="160" cy={BELT_Y + 8} r="9" fill="#4a555f" />
          <circle cx="1090" cy={BELT_Y + 8} r="9" fill="#4a555f" />
          <circle cx="1090" cy={BELT_Y + 8} r="5" fill={running ? '#2e7d4f' : '#8b96a1'} />

          {/* Estación 1: Tanque pulmón + Llenadora */}
          <rect x={F - 55} y="26" width="110" height="62" rx="6" fill="#f6f8f9" stroke="#5f6b77" strokeWidth="1.5" />
          <rect x={F - 53} y="48" width="106" height="38" fill="#c9772b" opacity="0.85" />
          <text x={F} y="20" textAnchor="middle" fill="#334155" fontSize="12" fontWeight="600">Tanque pulmón</text>
          <rect x={F - 4} y="88" width="8" height="30" fill="#8b96a1" />
          <path d={`M${F - 12} 118 L${F + 12} 132 L${F + 12} 118 L${F - 12} 132 Z`} fill={fillingNow ? '#2f6fb3' : '#8b96a1'} stroke="#4a555f" />
          <g transform={`translate(0, ${fillingNow ? 26 : 0})`}>
            <rect x={F - 5} y="132" width="10" height="40" fill="#5f6b77" />
            <rect x={F - 14} y="132" width="28" height="10" fill="#4a555f" />
          </g>
          {fillingNow && <rect x={F - 2} y="198" width="4" height="42" fill="#c9772b" />}
          <text x={F + 20} y="150" fill="#4a5560" fontSize="11">Q {flowRate} mL/s</text>

          {/* Estación 2: Tapadora + Tolva de tapas */}
          <rect x={C - 46} y="60" width="8" height="238" fill="#9aa4ae" />
          <rect x={C - 46} y="60" width="100" height="10" fill="#9aa4ae" />
          <g transform={`translate(0, ${cappingNow ? 18 : 0})`}>
            <rect x={C - 22} y="110" width="44" height="50" rx="3" fill="#5f6b77" />
            <rect x={C - 12} y="160" width="24" height="22" fill="#4a555f" />
            <rect x={C - 8} y="162" width="3" height="18" fill="#aab4be" />
            <rect x={C} y="162" width="3" height="18" fill="#aab4be" />
            <rect x={C + 8} y="162" width="3" height="18" fill="#aab4be" />
          </g>
          <path d={`M${C + 60} 70 L${C + 130} 70 L${C + 112} 128 L${C + 78} 128 Z`} fill="#f6f8f9" stroke="#5f6b77" strokeWidth="1.5" />
          {!isNoCap && <path d={`M${C + 65} 82 L${C + 125} 82 L${C + 112} 128 L${C + 78} 128 Z`} fill="#4a555f" opacity="0.8" />}
          <path d={`M${C + 95} 128 L${C + 95} 150 L${C + 20} 150`} fill="none" stroke="#8b96a1" strokeWidth="4" />
          <text x={C + 95} y="62" textAnchor="middle" fill={isNoCap ? '#c62f2a' : '#4a5560'} fontSize="11" fontWeight="700">
            {isNoCap ? 'Tapas 0/20' : 'Tapas 19/20'}
          </text>

          {/* Estación 3: Etiquetadora */}
          <g transform={`translate(${L + 70}, 170) rotate(${frame.rollDeg.toFixed(1)})`}>
            <circle r="32" fill="#f6f8f9" stroke="#5f6b77" strokeWidth="1.5" />
            <circle r="10" fill="#5f6b77" />
            <line x1="-30" y1="0" x2="30" y2="0" stroke="#8b96a1" strokeWidth="2" />
            <line x1="0" y1="-30" x2="0" y2="30" stroke="#8b96a1" strokeWidth="2" />
          </g>
          <path d={`M${L + 70} 202 L${L + 30} 266 L${L + 17} 266`} fill="none" stroke="#e9d27a" strokeWidth="4" />
          <rect x={L + 24} y="250" width="10" height="34" fill="#5f6b77" />
          {isBlocked && <text x={L + 70} y="122" textAnchor="middle" fill="#c62f2a" fontSize="13" fontWeight="800">ATASCO</text>}

          {/* Estación 4: Inspección + Rechazos */}
          <rect x={I - 38} y="170" width="8" height="130" fill="#5f6b77" />
          <rect x={I + 30} y="170" width="8" height="130" fill="#5f6b77" />
          {[190, 215, 240, 265, 290].map((y) => (
            <line key={y} x1={I - 30} y1={y} x2={I + 30} y2={y} stroke={(fillReject || isNoCap) ? '#c62f2a' : '#2f6fb3'} strokeWidth="1.3" strokeDasharray="3 3" opacity="0.8" />
          ))}
          <path d={`M${I + 20} 316 L${I + 75} 334 L${I + 75} 340`} fill="none" stroke="#8b96a1" strokeWidth="3" />
          <rect x={I + 60} y="336" width="84" height="40" rx="3" fill="#f0d8d6" stroke="#c62f2a" />
          <text x={I + 102} y="352" textAnchor="middle" fill="#7f1d1d" fontSize="11">Rechazos</text>
          <text x={I + 102} y="369" textAnchor="middle" fill="#991b1b" fontSize="13" fontWeight="800">{live.rej}</text>

          {/* Producto OK */}
          <rect x="1110" y="236" width="82" height="64" rx="4" fill="#d9e7dd" stroke="#2e7d4f" />
          <text x="1151" y="228" textAnchor="middle" fill="#1e293b" fontSize="12" fontWeight="700">Producto OK</text>
          <text x="1151" y="276" textAnchor="middle" fill="#14532d" fontSize="20" fontWeight="800">{live.ok}</text>
          <text x="1151" y="336" textAnchor="middle" fill="#334155" fontSize="12" fontWeight="700">Motor banda</text>
          <text x="1151" y="354" textAnchor="middle" fill="#4a5560" fontSize="11">{live.vel.toFixed(1)} env/min</text>

          {/* Etiquetas de estaciones */}
          <text x={F} y="336" textAnchor="middle" fill="#1e293b" fontSize="12" fontWeight="700">Llenado</text>
          {renderChip(F, 352, stFiller)}
          <text x={C} y="336" textAnchor="middle" fill="#1e293b" fontSize="12" fontWeight="700">Tapado</text>
          {renderChip(C, 352, stCapper)}
          <text x={L} y="336" textAnchor="middle" fill="#1e293b" fontSize="12" fontWeight="700">Etiquetado</text>
          {renderChip(L, 352, stLabel)}
          <text x={I} y="336" textAnchor="middle" fill="#1e293b" fontSize="12" fontWeight="700">Inspección</text>
          {renderChip(I, 352, stInsp)}

          {/* Botellas en movimiento */}
          {bottles.map((b) => {
            const x = SLOT[b.slot] - PITCH * (1 - moveFrac);
            return renderBottle(b, x, 0, 1, 'slot-' + b.slot);
          })}
          {frame.exiting.map((e) => {
            const k = e.t;
            const x = e.reject ? SLOT[4] + 100 * k : SLOT[4] + (EXIT_X - SLOT[4] + 35) * k;
            const y = e.reject ? 62 * k * k : 0;
            return renderBottle({ fill: e.fill, capped: true, labeled: true, reject: e.reject, cause: e.cause }, x, y, 1 - k * 0.65, 'exit-' + e.id);
          })}
        </svg>
      </div>
    </div>
  );
}
