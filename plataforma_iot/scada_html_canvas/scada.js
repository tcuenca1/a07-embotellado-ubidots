const DEVICE_LABEL = 'a07-embotellado';
const ubidots = new Ubidots();
let authToken = null;
let beltOffset = 0;
let state = {
  nivel: 0, vel: 0, ok: 0, rej: 0, est: 0, ack: 0, falla: 0, efi: 100
};

function renderScada() {
  const badge = document.getElementById('scada-badge');
  const labels = {
    0: state.ack ? ['OPERACIÓN NORMAL', 'badge-run'] : ['LÍNEA EN PARO', 'badge-stop'],
    1: ['FALLA: SUBLLENADO (<85%)', 'badge-warn'],
    2: ['FALLA: SOBRELLENADO (>98%)', 'badge-err'],
    3: ['FALLA: FALTA DE TAPAS', 'badge-warn'],
    4: ['ATASCO — PARO DE SEGURIDAD', 'badge-err']
  };
  const [txt, cls] = labels[state.falla] || labels[0];
  badge.textContent = txt;
  badge.className = 'badge ' + cls;

  // Resaltar estación activa
  for (let i = 1; i <= 3; i++) {
    const box = document.getElementById('st-box-' + i);
    box.classList.remove('active', 'error');
    if (state.falla === 4) box.classList.add('error');
    else if (state.ack && state.est === i) box.classList.add('active');
  }

  // Nivel de líquido visual en botellas (altura max 52px, base y=72)
  const pct = Math.max(0, Math.min(100, state.nivel));
  const h = Math.round((pct / 100) * 52);
  const y = 72 - h;
  const liqColor = (pct < 85) ? '#f59e0b' : (pct > 98 ? '#ef4444' : '#38bdf8');
  ['b1-liquid', 'b2-liquid', 'b3-liquid'].forEach(id => {
    const el = document.getElementById(id);
    el.setAttribute('y', y);
    el.setAttribute('height', h);
    el.setAttribute('fill', liqColor);
  });
  document.getElementById('b1-text').textContent = Math.round(pct) + '%';

  // Chorro de llenado en estación 1
  document.getElementById('liquid-stream').setAttribute('opacity', (state.ack && state.est === 1) ? '0.9' : '0');

  // Tapa en estación 2 (roja/oculta si falta de tapas)
  const cap2 = document.getElementById('b2-cap');
  if (state.falla === 3) {
    cap2.setAttribute('opacity', '0.1');
    document.getElementById('capper-head').setAttribute('fill', '#ef4444');
  } else {
    cap2.setAttribute('opacity', (state.ack && state.est >= 2) ? '1' : '0.35');
    document.getElementById('capper-head').setAttribute('fill', '#f59e0b');
  }

  // Etiqueta verde OK o roja RECHAZO en estación 3
  const okFill = (pct >= 85 && pct <= 98 && state.falla !== 3);
  document.getElementById('b3-label').setAttribute('fill', okFill ? '#22c55e' : '#ef4444');
  document.getElementById('b3-tag').textContent = okFill ? 'OK' : 'REJ';
  document.getElementById('label-lamp').setAttribute('fill', state.ack ? (okFill ? '#22c55e' : '#ef4444') : '#64748b');

  // KPIs inferiores
  document.getElementById('k-nivel').textContent = pct.toFixed(1) + ' %';
  document.getElementById('k-vel').textContent   = state.vel.toFixed(0) + ' env/min';
  document.getElementById('k-prod').textContent  = state.ok + ' / ' + state.rej;
  document.getElementById('k-efi').textContent   = state.efi.toFixed(1) + ' %';
}

function animateBelt() {
  if (state.ack && state.vel > 0 && state.falla !== 4) {
    beltOffset = (beltOffset - Math.max(0.8, state.vel * 0.14)) % 32;
    const line = document.getElementById('belt-line');
    line.setAttribute('stroke-dashoffset', beltOffset.toFixed(1));
    line.setAttribute('stroke', (state.falla === 1 || state.falla === 2 || state.falla === 3) ? '#f59e0b' : '#38bdf8');
  } else if (state.falla === 4) {
    document.getElementById('belt-line').setAttribute('stroke', '#ef4444');
  } else {
    document.getElementById('belt-line').setAttribute('stroke', '#475569');
  }
  requestAnimationFrame(animateBelt);
}

async function pollUbidots() {
  if (!authToken) return;
  try {
    const res = await fetch(`https://industrial.api.ubidots.com/api/v2.0/devices/~${DEVICE_LABEL}/variables/?page_size=20`, {
      headers: { 'X-Auth-Token': authToken }
    });
    if (!res.ok) throw new Error('HTTP ' + res.status);
    const data = await res.json();
    const map = {};
    (data.results || []).forEach(v => {
      if (v.lastValue && v.lastValue.value !== undefined) map[v.label] = Number(v.lastValue.value);
    });
    state.nivel = map.nivel_llenado ?? state.nivel;
    state.vel   = map.velocidad_linea ?? state.vel;
    state.ok    = Math.round(map.envases_contados ?? state.ok);
    state.rej   = Math.round(map.envases_rechazados ?? state.rej);
    state.est   = Math.round(map.estado_estaciones ?? state.est);
    state.ack   = Math.round(map.estado_linea_ack ?? state.ack);
    state.falla = Math.round(map.codigo_falla ?? state.falla);
    state.efi   = map.eficiencia_pct ?? state.efi;
    document.getElementById('scada-sync').textContent = 'En vivo · ' + new Date().toLocaleTimeString();
    renderScada();
  } catch (err) {
    document.getElementById('scada-sync').textContent = 'Esperando telemetría (' + err.message + ')';
  }
}

ubidots.on('receivedToken', function(token) {
  authToken = token;
  pollUbidots();
  setInterval(pollUbidots, 2500);
});

renderScada();
requestAnimationFrame(animateBelt);
