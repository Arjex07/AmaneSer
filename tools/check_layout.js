#!/usr/bin/env node
/*
 * Detecta traslapes de texto en el simulador, midiendo dónde acaba realmente
 * cada glifo en vez de estimarlo sobre una captura.
 *
 * Ejecuta el JS del simulador contra un lienzo instrumentado que implementa la
 * pila de transformaciones, registra la caja de cada glifo y de cada forma, y
 * cruza unas con otras. Como el simulador comparte sistema de diseño con el
 * firmware (ver tools/check_parity.py), lo que aquí no se solapa tampoco se
 * solapa en el reloj.
 *
 *   node tools/check_layout.js
 */
'use strict';
const fs = require('fs');
const path = require('path');

const SIM = path.join(__dirname, '..', 'amaneser_simulator.html');

// --- lienzo instrumentado -------------------------------------------------
const M = {
  id: () => ({ a: 1, b: 0, c: 0, d: 1, e: 0, f: 0 }),
  mul: (m, n) => ({
    a: m.a * n.a + m.c * n.b, b: m.b * n.a + m.d * n.b,
    c: m.a * n.c + m.c * n.d, d: m.b * n.c + m.d * n.d,
    e: m.a * n.e + m.c * n.f + m.e,
    f: m.b * n.e + m.d * n.f + m.f
  }),
  apply: (m, x, y) => ({ x: m.a * x + m.c * y + m.e, y: m.b * x + m.d * y + m.f })
};

const texts = [];
const shapes = [];
let recording = false;
// Avance medio de Jost* respecto al tamaño, medido con freetype sobre
// mayúsculas, cifras y puntuación. Estaba en 0.52 (Rajdhani) y con la fuente
// nueva las medidas se habrían quedado cortas.
// Avances reales por glifo, leidos de las mismas cabeceras que compila el
// firmware. Antes esto era un unico promedio (0.569 del tamano) y sobreestimaba
// los anchos hasta un 50 %: "07:30" salia 59.7 px cuando mide 39. Con un ancho
// inflado el verificador inventaba traslapes y, peor, denunciaba reescalados de
// texto que en el reloj no ocurren. Un verificador que estima no sirve para
// juzgar nitidez.
const ADV = (() => {
  const dir = path.join(__dirname, '..', 'include', 'fonts');
  const byHeight = new Map();
  for (const f of fs.readdirSync(dir).filter(n => /^Jost_.*\.h$/.test(n))) {
    const src = fs.readFileSync(path.join(dir, f), 'utf8');
    const table = /Glyphs\[\][^=]*=\s*\{([\s\S]*?)\};/.exec(src);
    const yAdv = /,\s*0x20,\s*0x7E,\s*(\d+)\s*\}/.exec(src);
    if (!table || !yAdv) continue;
    const adv = new Map();
    let i = 0;
    for (const row of table[1].matchAll(/\{([^}]*)\}/g)) {
      const cols = row[1].split(',').map(s => s.trim());
      adv.set(String.fromCharCode(0x20 + i), Number(cols[3]));
      i++;
    }
    byHeight.set(Number(yAdv[1]), adv);
  }
  return byHeight;
})();

// Ancho de un texto al tamano dado. Si el tamano no coincide con ningun rol
// nativo (porque fitToChord escalo), se toma el rol mas cercano y se prorratea.
function advanceWidth(text, size) {
  let best = null, bestDiff = Infinity;
  for (const h of ADV.keys()) {
    const d = Math.abs(h - size);
    if (d < bestDiff) { bestDiff = d; best = h; }
  }
  if (best === null) return text.length * size * 0.569;
  const adv = ADV.get(best);
  let w = 0;
  for (const ch of text) w += adv.get(ch) ?? adv.get('0') ?? 0;
  return w * (size / best);
}

function makeCtx() {
  let m = M.id();
  const stack = [];
  const st = {
    font: '600 21px Rajdhani', fillStyle: '#fff', strokeStyle: '#fff',
    lineWidth: 1, globalAlpha: 1, textAlign: 'center', textBaseline: 'middle',
    filter: 'none', lineCap: 'butt', lineJoin: 'miter', shadowColor: '',
    shadowBlur: 0
  };
  let pathPts = [];
  // El centro de un sector solo forma parte del contorno cuando se rellena. En
  // un arco trazado no existe, y añadirlo dibujaba un radio fantasma que
  // cruzaba media pantalla.
  let pathCentre = [];
  // Un círculo relleno no ocupa las esquinas de su caja envolvente. Si el
  // trazado es un solo arco completo se guarda como círculo y la comprobación
  // usa la distancia al centro, no el rectángulo.
  let pathCircle = null;
  let pathPrimitives = 0;
  const fontPx = () => {
    const mm = /(\d+(?:\.\d+)?)px/.exec(st.font);
    return mm ? +mm[1] : 16;
  };
  const bbox = (pts = pathPts) => {
    if (!pts.length) return null;
    const xs = pts.map(p => p.x), ys = pts.map(p => p.y);
    return {
      x0: Math.min(...xs), y0: Math.min(...ys),
      x1: Math.max(...xs), y1: Math.max(...ys)
    };
  };

  const api = {
    save() { stack.push({ m, st: { ...st } }); },
    restore() { const s = stack.pop(); if (s) { m = s.m; Object.assign(st, s.st); } },
    translate(x, y) { m = M.mul(m, { a: 1, b: 0, c: 0, d: 1, e: x, f: y }); },
    rotate(r) { const c = Math.cos(r), s = Math.sin(r); m = M.mul(m, { a: c, b: s, c: -s, d: c, e: 0, f: 0 }); },
    scale(x, y) { m = M.mul(m, { a: x, b: 0, c: 0, d: y, e: 0, f: 0 }); },
    beginPath() { pathPts = []; pathCentre = []; pathCircle = null; pathPrimitives = 0; },
    closePath() {},
    moveTo(x, y) { pathPrimitives++; pathCircle = null; pathPts.push(M.apply(m, x, y)); },
    lineTo(x, y) { pathPrimitives++; pathCircle = null; pathPts.push(M.apply(m, x, y)); },
    bezierCurveTo(a, b, c, d, x, y) { pathPts.push(M.apply(m, x, y)); },
    arc(x, y, r, a0 = 0, a1 = Math.PI * 2) {
      pathPrimitives++;
      const full = Math.abs(a1 - a0) >= Math.PI * 2 - 1e-6;
      if (full && pathPrimitives === 1) {
        const c = M.apply(m, x, y);
        const e = M.apply(m, x + r, y);
        pathCircle = { cx: c.x, cy: c.y, r: Math.hypot(e.x - c.x, e.y - c.y) };
      } else {
        pathCircle = null;
      }
      // Respetar el rango angular: un semicírculo no ocupa la caja del círculo
      // entero, y tratarlo como tal produce traslapes que no existen.
      let sweep = a1 - a0;
      if (!isFinite(sweep) || Math.abs(sweep) >= Math.PI * 2) { a0 = 0; sweep = Math.PI * 2; }
      const steps = 16;
      for (let i = 0; i <= steps; i++) {
        const a = a0 + (sweep * i) / steps;
        pathPts.push(M.apply(m, x + Math.cos(a) * r, y + Math.sin(a) * r));
      }
      if (Math.abs(sweep) < Math.PI * 2) pathCentre.push(M.apply(m, x, y));
    },
    roundRect(x, y, w, h) {
      pathPrimitives++; pathCircle = null;
      // En orden de perímetro y cerrando el contorno: con el orden diagonal
      // anterior, interpolar entre esquinas dibujaba líneas fantasma cruzando
      // el interior del rectángulo.
      for (const [dx, dy] of [[0, 0], [w, 0], [w, h], [0, h], [0, 0]]) {
        pathPts.push(M.apply(m, x + dx, y + dy));
      }
    },
    rect(x, y, w, h) { api.roundRect(x, y, w, h); },
    fillRect(x, y, w, h) { api.beginPath(); api.roundRect(x, y, w, h); api.fill(); },
    fill() {
      const b = bbox(pathPts.concat(pathCentre));
      if (b && recording) shapes.push({ ...b, filled: true, alpha: st.globalAlpha,
                                        color: String(st.fillStyle), w: 0,
                                        circle: pathCircle });
    },
    stroke() {
      // Un trazo no cubre su caja envolvente: solo la línea. Se guardan los
      // puntos ya transformados y la comprobación se hace contra ellos.
      const b = bbox();
      if (b && recording) shapes.push({ ...b, filled: false, alpha: st.globalAlpha,
                                        color: String(st.strokeStyle),
                                        w: st.lineWidth, pts: pathPts.slice() });
    },
    measureText(t) { return { width: advanceWidth(t, fontPx()) }; },
    fillText(t, x, y) {
      if (!recording) return;
      const size = fontPx();
      const w = advanceWidth(t, size);
      const ox = st.textAlign === 'left' ? w / 2 : 0;
      const pts = [[-w / 2, -size * 0.36], [w / 2, -size * 0.36],
                   [-w / 2, size * 0.36], [w / 2, size * 0.36]]
        .map(([dx, dy]) => M.apply(m, x + ox + dx, y + dy));
      texts.push({
        text: t, size,
        x0: Math.min(...pts.map(p => p.x)), y0: Math.min(...pts.map(p => p.y)),
        x1: Math.max(...pts.map(p => p.x)), y1: Math.max(...pts.map(p => p.y))
      });
    },
    strokeText() {}, clip() {}, drawImage() {},
    createLinearGradient() { return { addColorStop() {} }; },
    createRadialGradient() { return { addColorStop() {} }; },
    setTransform() { m = M.id(); }, resetTransform() { m = M.id(); },
    get canvas() { return { width: 466, height: 466 }; }
  };
  return new Proxy(api, {
    get(t, k) { if (k in t) return t[k]; if (k in st) return st[k]; return () => {}; },
    set(t, k, v) { st[k] = v; return true; }
  });
}

// --- DOM mínimo -----------------------------------------------------------
const probeCtx = makeCtx();
const el = new Proxy({ style: {}, classList: { add() {}, remove() {}, toggle() {} }, children: [] }, {
  get(t, k) {
    if (k in t) return t[k];
    if (k === 'getContext') return () => probeCtx;
    if (k === 'getBoundingClientRect') return () => ({ left: 0, top: 0, width: 466, height: 466 });
    if (typeof k === 'symbol') return undefined;
    if (['addEventListener', 'appendChild', 'focus', 'remove'].includes(k)) return () => {};
    if (['querySelector', 'querySelectorAll'].includes(k)) return () => null;
    return '';
  },
  set(t, k, v) { t[k] = v; return true; }
});
global.document = {
  getElementById: () => el, querySelector: () => el, querySelectorAll: () => [],
  createElement: () => el, addEventListener: () => {}, body: el
};
global.window = { AudioContext: function () { return {}; }, addEventListener: () => {}, __checkLayoutMode: true };
global.requestAnimationFrame = () => {};
global.QRCode = function () {}; global.QRCode.CorrectLevel = { M: 0 };
// navigator ya existe en Node moderno y es de solo lectura.

// --- cargar el simulador en este ámbito -----------------------------------
const html = fs.readFileSync(SIM, 'utf8');
const js = [...html.matchAll(/<script>([\s\S]*?)<\/script>/g)].pop()[1];
const scene = new Function(`${js}\n; return { ${[
  'commitApp', 'drawNexo', 'drawAlba', 'drawOrbita', 'drawNadir', 'drawEstela',
  'drawRuleta', 'drawAire', 'drawFlujo', 'drawSistema',
  'drawTimeEditor',
  'get albaMode(){return albaMode}', 'set albaMode(v){albaMode=v}',
  'get pomodoroState(){return pomodoroState}', 'set pomodoroState(v){pomodoroState=v}',
  'get systemView(){return systemView}', 'set systemView(v){systemView=v}',
  'get dateTimePage(){return dateTimePage}', 'set dateTimePage(v){dateTimePage=v}',
  'get settingSelectedIndex(){return settingSelectedIndex}', 'set settingSelectedIndex(v){settingSelectedIndex=v}',
  'get estelaConnected(){return estelaConnected}', 'set estelaConnected(v){estelaConnected=v}',
  'set estelaShowHelp(v){estelaShowHelp=v}',
  'set estelaRemaining(v){estelaRemaining=v}',
  'set estelaTimerRunning(v){estelaTimerRunning=v}',
  'set flujoMode(v){flujoMode=v}',
  'set ruletaDivisions(v){ruletaDivisions=v}',
  'set ruletaSpinning(v){ruletaSpinning=v}',
  'set ruletaHasResult(v){ruletaHasResult=v}',
  'set aireSource(v){aireSource=v}',
  'set aireDetailView(v){aireDetailView=v}',
  'get nexoSelected(){return nexoSelected}', 'set nexoSelected(v){nexoSelected=v}',
  'drawRespirar', 'drawMeditar',
  'set breathing(v){breathing=v}',
  'set breathPhaseIdx(v){breathPhaseIdx=v}',
  'set breathPhaseStart(v){breathPhaseStart=v}',
  'set breathPreset(v){breathPreset=v}',
  'set breathEnteredAt(v){breathEnteredAt=v}',
  'set breathCycles(v){breathCycles=v}',
  'set breathLevelUntil(v){breathLevelUntil=v}',
  'set meditate(v){meditate=v}',
  'set meditateAnchor(v){meditateAnchor=v}',
  'set meditateStart(v){meditateStart=v}',
  'set meditateSelectorAt(v){meditateSelectorAt=v}',
  'sysSettings', 'imu', 'NEXO_APPS', 'SHRUNK'
].join(', ')} };`)();

// --- escenas --------------------------------------------------------------
const S = scene;
const scenes = [
  ['Nexo', () => { S.commitApp(0); S.drawNexo(); }],
  ['Alba digital', () => { S.commitApp(1); S.albaMode = 'DIGITAL'; S.drawAlba(); }],
  ['Alba reloj de sol', () => { S.commitApp(1); S.albaMode = 'SUNDIAL'; S.drawAlba(); S.albaMode = 'DIGITAL'; }],
  ['Orbita trabajo', () => { S.commitApp(2); S.pomodoroState = 'WORK'; S.drawOrbita(); }],
  ['Orbita descanso', () => { S.commitApp(2); S.pomodoroState = 'LONG_BREAK'; S.drawOrbita(); S.pomodoroState = 'WORK'; }],
  ['Meditar selector', () => { S.commitApp(3); S.meditate = 'SELECTOR'; S.meditateSelectorAt = Date.now() - 2000; S.drawMeditar(); }],
  ['Meditar tarjeta', () => { S.commitApp(3); S.meditate = 'SESSION'; S.meditateAnchor = 2; S.meditateStart = Date.now() - 800; S.drawMeditar(); }],
  ['Meditar cuenta atras', () => { S.commitApp(3); S.meditate = 'SESSION'; S.meditateAnchor = 2; S.meditateStart = Date.now() - 2600; S.drawMeditar(); }],
  ['Meditar sesion', () => { S.commitApp(3); S.meditate = 'SESSION'; S.meditateAnchor = 1; S.meditateStart = Date.now() - 300000; S.drawMeditar(); }],
  ['Respirar inhalar', () => { S.commitApp(4); S.breathPreset = 0; S.breathPhaseIdx = 0; S.breathEnteredAt = 0; S.breathPhaseStart = Date.now() - 500; S.drawRespirar(); }],
  ['Respirar retener', () => { S.commitApp(4); S.breathPreset = 0; S.breathPhaseIdx = 1; S.breathEnteredAt = 0; S.breathPhaseStart = Date.now() - 2000; S.drawRespirar(); }],
  ['Respirar tarjeta', () => { S.commitApp(4); S.breathEnteredAt = Date.now(); S.breathPhaseIdx = 0; S.breathPhaseStart = Date.now() - 400; S.drawRespirar(); S.breathEnteredAt = 0; }],
  ['Respirar ultimo ciclo', () => { S.commitApp(4); S.breathEnteredAt = 0; S.breathCycles = 7; S.breathPreset = 7; S.breathPhaseIdx = 2; S.breathPhaseStart = Date.now() - 2000; S.drawRespirar(); S.breathCycles = 0; S.breathPreset = 0; }],
  ['Respirar lleno', () => { S.commitApp(4); S.breathEnteredAt = 0; S.breathPreset = 7; S.breathLevelUntil = Date.now() + 1000; S.breathPhaseIdx = 1; S.breathPhaseStart = Date.now() - 500; S.drawRespirar(); S.breathLevelUntil = 0; S.breathPreset = 0; }],
  ['Respirar nivel', () => { S.commitApp(4); S.breathEnteredAt = 0; S.breathPreset = 7; S.breathLevelUntil = Date.now() + 1000; S.breathPhaseIdx = 1; S.breathPhaseStart = Date.now() - 1000; S.drawRespirar(); S.breathLevelUntil = 0; S.breathPreset = 0; }],
  ['Estela BLE listo', () => { S.commitApp(5); S.estelaConnected = true; S.estelaTimerRunning = false; S.estelaRemaining = 1200; S.drawEstela(); }],
  ['Estela overtime', () => { S.commitApp(5); S.estelaConnected = true; S.estelaTimerRunning = true; S.estelaRemaining = -95; S.drawEstela(); S.estelaTimerRunning = false; S.estelaRemaining = 1200; }],
  ['Estela sin BLE', () => { S.commitApp(5); S.estelaConnected = false; S.drawEstela(); S.estelaConnected = true; }],
  ['Estela ayuda BLE', () => { S.commitApp(5); S.estelaShowHelp = true; S.drawEstela(); S.estelaShowHelp = false; }],
  ['Flujo FluidBox', () => { S.commitApp(6); S.flujoMode = 'FLUIDBOX'; S.drawFlujo(); }],
  ['Flujo Acuarela', () => { S.commitApp(6); S.flujoMode = 'WATERCOLOR'; S.drawFlujo(); S.flujoMode = 'FLUIDBOX'; }],
  ['Ruleta SI/NO', () => { S.commitApp(7); S.ruletaDivisions = 2; S.ruletaSpinning = false; S.ruletaHasResult = true; S.drawRuleta(); }],
  ['Ruleta 6 opciones', () => { S.commitApp(7); S.ruletaDivisions = 6; S.ruletaSpinning = false; S.ruletaHasResult = false; S.drawRuleta(); }],
  ['Ruleta 12 opciones', () => { S.commitApp(7); S.ruletaDivisions = 12; S.ruletaSpinning = false; S.ruletaHasResult = true; S.drawRuleta(); }],
  ['Ruleta girando', () => { S.commitApp(7); S.ruletaDivisions = 8; S.ruletaSpinning = true; S.drawRuleta(); S.ruletaSpinning = false; }],
  ['Nadir', () => { S.commitApp(8); S.imu.accelX = 0.25; S.imu.accelY = -0.15; S.drawNadir(); }],
  ['Aire SENSOR', () => { S.commitApp(9); S.aireSource = 'SENSOR'; S.aireDetailView = false; S.drawAire(); }],
  ['Aire SENSOR detalle', () => { S.commitApp(9); S.aireSource = 'SENSOR'; S.aireDetailView = true; S.drawAire(); S.aireDetailView = false; }],
  ['Aire WEB', () => { S.commitApp(9); S.aireSource = 'WEB'; S.aireDetailView = false; S.drawAire(); }],
  ['Aire WEB detalle', () => { S.commitApp(9); S.aireSource = 'WEB'; S.aireDetailView = true; S.drawAire(); S.aireDetailView = false; }],
  ['Aire DEMO', () => { S.commitApp(9); S.aireSource = 'DEMO'; S.aireDetailView = false; S.drawAire(); S.aireSource = 'SENSOR'; }],
  ['Sistema Wi-Fi', () => { S.commitApp(10); S.systemView = 'OVERVIEW'; S.settingSelectedIndex = 0; S.drawSistema(); }],
  ['Sistema brillo', () => { S.commitApp(10); S.settingSelectedIndex = 2; S.drawSistema(); }],
  ['Sistema reposo', () => { S.commitApp(10); S.settingSelectedIndex = 3; S.drawSistema(); }],
  ['Sistema idioma', () => { S.commitApp(10); S.settingSelectedIndex = 4; S.drawSistema(); S.settingSelectedIndex = 0; }],
  ['Editor hora', () => { S.commitApp(10); S.systemView = 'TIME_EDITOR'; S.dateTimePage = 'TIME'; S.drawTimeEditor(); }],
  ['Editor fecha', () => { S.commitApp(10); S.dateTimePage = 'DATE'; S.drawTimeEditor(); S.dateTimePage = 'TIME'; S.systemView = 'OVERVIEW'; }],
];

// Validar TODAS las pantallas en ambos idiomas (ES y EN)
const allScenes = [];
for (const lang of ['ES', 'EN']) {
  for (const [name, fn] of scenes) {
    allScenes.push([`[${lang}] ${name}`, () => { S.sysSettings.english = (lang === 'EN'); fn(); }]);
  }
}

// --- análisis -------------------------------------------------------------
const inside = (x, y) => Math.hypot(x - 233, y - 233) <= 233;
const overlap = (a, b) => {
  const ox = Math.min(a.x1, b.x1) - Math.max(a.x0, b.x0);
  const oy = Math.min(a.y1, b.y1) - Math.max(a.y0, b.y0);
  if (!(ox > 0 && oy > 0)) return null;
  // Para un círculo, la caja envolvente miente en las esquinas: se mide la
  // distancia del punto de la caja más cercano al centro.
  if (b.circle) {
    const nx = Math.max(a.x0, Math.min(b.circle.cx, a.x1));
    const ny = Math.max(a.y0, Math.min(b.circle.cy, a.y1));
    if (Math.hypot(nx - b.circle.cx, ny - b.circle.cy) > b.circle.r) return null;
  }
  return { ox, oy, area: ox * oy };
};
const label = g => (g.text.length > 24 ? g.text.slice(0, 24) + '…' : g.text);

let problems = 0;
for (const [name, fn] of allScenes) {
  texts.length = 0; shapes.length = 0; recording = true;
  try {
    fn();
  } catch (e) {
    // Una pantalla que ni siquiera se dibuja no puede darse por buena: este
    // contador daba OK mientras 11 escenas reventaban.
    console.log(`\n  ${name}:\n    - NO SE DIBUJA: ${e.message}`);
    problems++;
    recording = false;
    continue;
  }
  recording = false;

  // Un rótulo curvo abarca un rectángulo enorme aunque sus glifos sigan un
  // arco fino: se comprueba glifo a glifo y solo se agrupa para informar.
  const groups = [];
  const groupOf = new Map();
  for (const g of texts) {
    const last = groups[groups.length - 1];
    const near = last && last.glyphs.some(o =>
      Math.hypot((o.x0 + o.x1) / 2 - (g.x0 + g.x1) / 2,
                 (o.y0 + o.y1) / 2 - (g.y0 + g.y1) / 2) < g.size * 1.4);
    if (near) { last.glyphs.push(g); last.text += g.text; groupOf.set(g, last); }
    else { const gr = { glyphs: [g], text: g.text }; groups.push(gr); groupOf.set(g, gr); }
  }

  const found = new Set();
  for (let i = 0; i < texts.length; i++) {
    for (let j = i + 1; j < texts.length; j++) {
      if (groupOf.get(texts[i]) === groupOf.get(texts[j])) continue;
      const o = overlap(texts[i], texts[j]);
      if (o && o.area > texts[i].size * 2) {
        found.add(`"${label(groupOf.get(texts[i]))}" x "${label(groupOf.get(texts[j]))}"`);
      }
    }
  }
  // Un relleno del color de fondo es una máscara o un borrado, no contenido.
  // El umbral de opacidad es bajo a propósito: una forma al 35 % ya es bastante
  // sólida como para que un texto encima se lea mal.
  const opaque = s => s.alpha >= 0.25 && !/^#0{6}$/i.test(s.color || '') &&
    (s.x1 - s.x0) >= 30 && (s.y1 - s.y0) >= 30 && (s.x1 - s.x0) <= 440;
  const solids = shapes.filter(s => s.filled && opaque(s));

  // Los trazos también tapan texto —anillos, arcos, las firmas gráficas— y
  // quedaban fuera de la comprobación. Pero un trazo no cubre su caja
  // envolvente: la de un anillo es un cuadrado enorme y casi todo su interior
  // está vacío. Se comprueba contra los puntos reales de la línea.
  // Un trazo oscuro no interrumpe la lectura: Structure es precisamente el rol
  // "forma, nunca texto" porque es oscuro, y el blanco sobre él da 13:1. Solo
  // cuentan los trazos con luminancia suficiente para tapar de verdad.
  const luminance = css => {
    const s2 = (css || '').trim();
    const ch = v => { v /= 255; return v <= 0.03928 ? v / 12.92 : ((v + 0.055) / 1.055) ** 2.4; };
    let r, g, b;
    const hex = /^#?([0-9a-f]{6})$/i.exec(s2);
    if (hex) {
      const n = parseInt(hex[1], 16);
      [r, g, b] = [(n >> 16) & 255, (n >> 8) & 255, n & 255];
    } else {
      // dim() del simulador devuelve rgb(r,g,b): sin esto el filtro no se
      // aplicaba y las firmas gráficas se contaban como si taparan texto.
      const rgb = /^rgba?\(\s*([\d.]+)\s*,\s*([\d.]+)\s*,\s*([\d.]+)/i.exec(s2);
      if (!rgb) return 1;
      [r, g, b] = [+rgb[1], +rgb[2], +rgb[3]];
    }
    return 0.2126 * ch(r) + 0.7152 * ch(g) + 0.0722 * ch(b);
  };
  const strokes = shapes.filter(s => !s.filled && s.alpha >= 0.25 &&
    s.pts && s.pts.length && luminance(s.color) * s.alpha > 0.04);
  const onStroke = (g, s) => {
    const w = Math.max(s.w || 1, 2) / 2 + 1;
    const x0 = g.x0 - w, x1 = g.x1 + w, y0 = g.y0 - w, y1 = g.y1 + w;
    if (x1 < s.x0 - w || x0 > s.x1 + w || y1 < s.y0 - w || y0 > s.y1 + w) return false;
    // Interpolar entre puntos consecutivos: un segmento largo puede cruzar la
    // caja sin que ninguno de sus extremos caiga dentro.
    for (let i = 0; i < s.pts.length; i++) {
      const a = s.pts[i], b = s.pts[i + 1] || a;
      const steps = Math.min(24, Math.max(1, Math.ceil(Math.hypot(b.x - a.x, b.y - a.y) / 4)));
      for (let k = 0; k <= steps; k++) {
        const px = a.x + (b.x - a.x) * (k / steps);
        const py = a.y + (b.y - a.y) * (k / steps);
        if (px >= x0 && px <= x1 && py >= y0 && py <= y1) return true;
      }
    }
    return false;
  };
  for (const g of texts) {
    for (const s of solids) {
      if (g.x0 >= s.x0 - 2 && g.x1 <= s.x1 + 2 && g.y0 >= s.y0 - 2 && g.y1 <= s.y1 + 2) continue;
      const o = overlap(g, s);
      if (o && o.area > (g.x1 - g.x0) * (g.y1 - g.y0) * 0.20) {
        found.add(`"${label(groupOf.get(g))}" corta forma ${(s.x1 - s.x0) | 0}x${(s.y1 - s.y0) | 0} en (${s.x0 | 0},${s.y0 | 0})`);
      }
    }
    for (const s of strokes) {
      if (onStroke(g, s)) {
        found.add(`"${label(groupOf.get(g))}" cruza trazo ${(s.x1 - s.x0) | 0}x${(s.y1 - s.y0) | 0} en (${s.x0 | 0},${s.y0 | 0})`);
      }
    }
    const corners = [[g.x0, g.y0], [g.x1, g.y0], [g.x0, g.y1], [g.x1, g.y1]];
    if (!corners.every(([x, y]) => inside(x, y))) {
      found.add(`"${label(groupOf.get(g))}" se sale del círculo visible`);
    }
  }

  if (found.size) {
    problems += found.size;
    console.log(`\n  ${name}:`);
    for (const f of found) console.log(`    - ${f}`);
  }
}

// --- nitidez: textos que se escalan por un factor fraccionario ------------
if (S.SHRUNK.length) {
  const seen = new Map();
  for (const s of S.SHRUNK) {
    const k = `${s.text}@${s.y | 0}`;
    if (!seen.has(k)) seen.set(k, s);
  }
  console.log(`\n  Nitidez: ${seen.size} texto(s) reescalados por factor fraccionario`);
  for (const s of [...seen.values()].sort((a, b) => a.shrink - b.shrink)) {
    console.log(`    - "${s.text}" x${s.shrink.toFixed(3)} en y=${s.y | 0}`);
  }
}

console.log(problems
  ? `\nFALLO: ${problems} traslape(s) en ${allScenes.length} pantallas (ES+EN).`
  : `\nOK: ${allScenes.length} pantallas sin traslapes de texto (ES+EN).`);
process.exit(problems ? 1 : 0);
