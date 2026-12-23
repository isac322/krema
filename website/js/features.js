/* Mechanics: "Settings you can grab".
 * One stage, one dock, eight pages. target() turns the settings into the place
 * and size of everything on the stage; the frame loop eases the drawn values
 * towards it and writes transforms and opacities only. Pages differ in camera
 * (scale, tilt) and in the handles they offer. The loop stops once everything
 * has arrived, off screen, in a hidden tab and under reduced motion. */
(() => {
  const root = document.querySelector('[data-sm]');
  if (!root) return;

  const $ = (s, el = root) => el.querySelector(s);
  const $$ = (s, el = root) => Array.from(el.querySelectorAll(s));
  const make = (cls, parent, tag = 'div') => {
    const el = document.createElement(tag);
    el.className = cls;
    if (parent) parent.append(el);
    return el;
  };
  const clamp = (v, lo, hi) => Math.max(lo, Math.min(hi, v));
  const snapTo = (v, step) => Number((Math.round(v / step) * step).toFixed(3));
  const pct = (v) => `${Math.round(v * 100)}%`;

  const stage = $('[data-stage]');
  const live = $('[data-live]');
  const fields = $('[data-fields]');
  const undoBtn = $('[data-undo]');
  const redoBtn = $('[data-redo]');
  const exactBtn = $('[data-exact]');
  const tabs = $$('[role="tab"]');
  const articles = $$('.sm-page');

  /* ---------- settings ---------- */

  // Krema's defaults (src/config/krema.kcfg), except the light: it is off in a
  // fresh install and on here.
  const S = {
    size: 48, gap: 4, zoom: 1.6, zstyle: 'aside',
    edge: 'bottom', floating: true, margin: 8,
    style: 'plasma', opacity: 0.6, radius: 12,
    lx: -170, ly: -150, lz: 320, lr: 5, elev: 22, strength: 0.42, tone: 'morning',
    att: 'wiggle', dur: 5, badge: 'number', corner: 0,
    vis: 'always', showDelay: 200, hideDelay: 400,
    mon: 'primary', outs: [true, false, false], vd: 'dim', other: 0.4,
    thumb: 200, hover: 500,
  };

  // The app's own light moods (ShadowPage.qml). `tone` only colours the room.
  const MOODS = {
    noon: { lx: 0, ly: -200, lz: 500, lr: 1.5, elev: 20, strength: 0.45 },
    morning: { lx: -300, ly: -120, lz: 220, lr: 4, elev: 22, strength: 0.35 },
    evening: { lx: 300, ly: -150, lz: 200, lr: 9, elev: 28, strength: 0.4 },
    studio: { lx: 0, ly: -150, lz: 600, lr: 18, elev: 30, strength: 0.5 },
    night: { lx: -200, ly: -200, lz: 500, lr: 12, elev: 35, strength: 0.28 },
  };
  // Neutral, warm and cool light in the room.
  const TONES = {
    noon: [1, 0, 0], morning: [0.6, 0.45, 0], evening: [0.15, 0.95, 0], studio: [0.85, 0, 0.12], night: [0.1, 0, 0.8],
  };

  const word = (v, steps, last) => (steps.find(([max]) => v <= max) || [0, last])[1];
  const WORDS = {
    size: (v) => word(v, [[35, 'Small'], [55, 'Medium'], [75, 'Large']], 'Very large'),
    gap: (v) => word(v, [[0, 'Touching'], [6, 'Close together'], [20, 'Airy']], 'Far apart'),
    zoom: (v) => word(v, [[1, 'No zoom'], [1.29, 'Subtle'], [1.69, 'Clear'], [1.99, 'Strong']], 'Double size'),
    margin: (v) => (S.floating ? word(v, [[4, 'Barely lifted'], [12, 'Close'], [32, 'Airy'], [72, 'High']], 'Far away') : 'Attached'),
    radius: (v) => word(v, [[1, 'Square'], [8, 'Slightly rounded'], [16, 'Rounded']], 'Very round'),
    lz: (v) => word(v, [[249, 'Low light'], [699, 'Medium height'], [1399, 'High light']], 'Very high light'),
    lr: (v) => word(v, [[3, 'Sharp shadow'], [8, 'Soft shadow'], [14, 'Very soft shadow']], 'Diffuse shadow'),
    elev: (v) => word(v, [[7, 'Close to the desktop'], [24, 'Floating']], 'High above the desktop'),
    thumb: (v) => word(v, [[159, 'Small'], [239, 'Medium'], [299, 'Large']], 'Extra large'),
    hover: (v) => word(v, [[0, 'Immediately'], [250, 'Quick'], [800, 'Relaxed']], 'Slow'),
  };

  // Exact Values: [setting, label, min, max, step, unit, shown = stored * scale].
  const EXACT = {
    size: [['size', 'Icon size', 24, 96, 1, 'px'], ['gap', 'Icon spacing', 0, 64, 1, 'px'], ['zoom', 'Zoom factor', 1, 2, 0.05, '×']],
    position: [['margin', 'Floating margin', 1, 128, 1, 'px']],
    look: [['radius', 'Corner radius', 0, 24, 1, 'px'], ['opacity', 'Opacity', 0, 100, 1, '%', 100]],
    light: [['lx', 'Light X', -300, 300, 1, 'px'], ['ly', 'Light Y', -300, 300, 1, 'px'], ['lz', 'Light height', 100, 2000, 10, 'px'],
      ['lr', 'Light radius', 0.5, 20, 0.5, 'px'], ['elev', 'Panel elevation', 1, 50, 1, 'px'], ['strength', 'Shadow intensity', 0, 100, 1, '%', 100]],
    attention: [['dur', 'Attention duration', 0, 60, 1, 's']],
    behavior: [['showDelay', 'Show delay', 0, 2000, 50, 'ms'], ['hideDelay', 'Hide delay', 0, 2000, 50, 'ms']],
    displays: [['other', 'Other desktop opacity', 10, 90, 1, '%', 100]],
    previews: [['thumb', 'Thumbnail width', 120, 320, 20, 'px'], ['hover', 'Hover delay', 0, 2000, 50, 'ms']],
  };
  const FIELD = {};
  Object.values(EXACT).flat().forEach((f) => { FIELD[f[0]] = f; });
  const exactText = (key) => {
    const [, , , , , unit, scale = 1] = FIELD[key];
    const n = Number((S[key] * scale).toFixed(2));
    return unit === '×' || unit === '%' ? `${n}${unit}` : `${n} ${unit}`;
  };

  const HINTS = {
    size: 'Drag the corner, the gap or the top of the big icon',
    position: 'Carry the dock to another edge, or lift it off the edge',
    look: 'Pull the corner to round it',
    light: 'Drag the lamp',
    attention: 'Drag the badge to a corner, or to Auto',
    behavior: 'Drag the window over the dock',
    displays: 'Click a display to show or hide the dock there',
    previews: 'Drag the preview’s corner to resize it',
  };

  let page = 'light';
  let exact = false;

  /* ---------- the stage ---------- */

  const APPS = [
    ['dolphin', 'Dolphin', 'org.kde.dolphin.svg'], ['konsole', 'Konsole', 'utilities-terminal-48.svg'], ['kate', 'Kate', 'kate.svg'],
    ['settings', 'System Settings', 'preferences-system-48.svg'], ['firefox', 'Firefox', 'firefox-128.webp'],
  ];
  const icon = (i) => `<img src="media/breeze/${APPS[i][2]}" alt="" width="48" height="48" draggable="false">`;
  const CALLER = 2; // Kate asks for attention and is the magnified icon.
  const N = APPS.length;
  const PAD = 8; // panel padding around the icons
  const ICON_BOX = 160; // icons are laid out this large and scaled down, so they stay sharp

  stage.innerHTML = `
    <div class="st-view" aria-hidden="true">
      <div class="st-world">
        <div class="st-floor"></div>
        <div class="st-pool"><i></i><i></i><i></i></div>
        ${'<div class="st-shadow"></div>'.repeat(5)}
        <div class="st-win"><div class="win-bar"><b><span class="off-look">Konsole</span><span class="on-look">Kate</span></b><i></i><i></i><i></i></div><div class="win-art art-konsole">${'<i></i>'.repeat(9)}</div><div class="win-art art-kate">${'<i></i>'.repeat(9)}</div></div>
        <div class="st-dock">
          ${'<div class="st-slab"></div>'.repeat(4)}
          <div class="st-panel"><i class="pn-fill"></i><i class="pn-grain"></i><i class="pn-sheen"></i></div>
          ${APPS.map((a, i) => `<div class="st-icon"><i class="st-glow"></i>${icon(i)}</div>`).join('')}
          ${'<div class="st-dot"><i></i></div>'.repeat(N)}
          <div class="st-badge"><b>8</b></div>
        </div>
      </div>
      <div class="st-shade"><i></i><i></i></div>
      <div class="st-edges"><i data-edge="top"></i><i data-edge="bottom"></i><i data-edge="left"></i><i data-edge="right"></i></div>
      <div class="st-gapline"></div>
      <div class="st-spots"><i><b></b></i><i><b></b></i><i><b>Auto</b></i></div>
      <div class="st-lamp"><i class="lamp-foot"></i><i class="lamp-stem"></i><i class="lamp-glow"></i><i class="lamp-halo"></i></div>
      <div class="st-pop"><p class="pop-head"></p><div class="pop-row"></div></div>
    </div>
    <div class="st-mons"></div>
    <button type="button" class="st-reveal" aria-label="Touch the screen edge to reveal the dock"></button>
    <button type="button" class="st-play"></button>
    <p class="st-hint" aria-hidden="true"></p>
    <span class="st-bubble" aria-hidden="true"></span>`;

  const world = $('.st-world');
  const floor = $('.st-floor');
  const pool = $('.st-pool');
  const poolLights = $$('.st-pool i');
  const shadows = $$('.st-shadow');
  const win = $('.st-win');
  const dock = $('.st-dock');
  const panel = $('.st-panel');
  const slabs = $$('.st-slab');
  const sheen = $('.pn-sheen');
  const icons = $$('.st-icon');
  const callerGlow = $('.st-glow', icons[CALLER]);
  const callerImg = $('img', icons[CALLER]);
  const dots = $$('.st-dot');
  const callerDot = $('i', dots[CALLER]);
  const badge = $('.st-badge');
  const dusk = $$('.st-shade i');
  const edges = $$('.st-edges i');
  const gapline = $('.st-gapline');
  const spots = $$('.st-spots i');
  const lampFoot = $('.lamp-foot');
  const lampStem = $('.lamp-stem');
  const lampGlow = $('.lamp-glow');
  const lampHalo = $('.lamp-halo');
  const pop = $('.st-pop');
  const popHead = $('.pop-head');
  const popRow = $('.pop-row');
  const monsEl = $('.st-mons');
  const reveal = $('.st-reveal');
  const playBtn = $('.st-play');
  const hint = $('.st-hint');
  const bubble = $('.st-bubble');

  // Gaussian blur of each shadow layer; neighbours are cross-faded to reach
  // any softness between them without repainting a filter.
  const SIGMAS = [1.5, 5, 13, 28, 56];
  shadows.forEach((el, i) => { el.style.filter = `blur(${SIGMAS[i]}px)`; });

  let W = 880, H = 420, k = 1;
  let py = 294; // the ground under the lit dock: the world's origin, from the stage's top
  let persp = 1100;
  const TILT = 52 * Math.PI / 180;

  /* ---------- layout ---------- */

  const mqReduce = window.matchMedia('(prefers-reduced-motion: reduce)');
  let reduced = mqReduce.matches;

  // Same curve as Krema (src/utils/zoomcalculator.h): a Gaussian of 1.2 icons.
  const row = (at) => {
    const pitch = S.size + S.gap;
    const sigma = S.size * 1.2;
    const f = [], x = [];
    let len = N * S.size + (N - 1) * S.gap;
    for (let i = 0; i < N; i++) {
      const d = (i - at) * pitch;
      f.push(at < 0 ? 1 : 1 + (S.zoom - 1) * Math.exp(-(d * d) / (sigma * sigma)));
      x.push((i - (N - 1) / 2) * pitch);
    }
    if (at >= 0 && S.zstyle === 'aside') {
      len = f.reduce((sum, v) => sum + v * S.size, (N - 1) * S.gap);
      let left = -len / 2;
      f.forEach((v, i) => { x[i] = left + v * S.size / 2; left += v * S.size + S.gap; });
    }
    return { f, x, len };
  };

  let holdCam = 0; // the camera stays put during a drag and steps back afterwards
  let slip = null; // { x, y }: how far the dock gives way so its corner stays in the visitor's hand
  let carry = null; // { x, y, edge } while the dock is in the visitor's hand
  let hot = CALLER; // app under the pointer on Window Previews
  let popApp = CALLER; // app whose windows the popup shows
  const desk = { x: 0.5, y: 0.42, hidden: false }; // sample window (fractions of the stage) and dock state
  let badgeDrag = null;
  let demo = null; // light values of the self-running demo

  const WIN_W = 380, WIN_H = 236;
  const WINDOWS = [1, 2, 1, 1, 1];

  const isSide = (e) => e === 'left' || e === 'right';
  const windowCount = () => (W < 560 ? 1 : WINDOWS[popApp]);

  // Size & Zoom: a bigger dock is always drawn bigger, yet never outgrows the
  // stage, so the camera needs no step back after a drag.
  const sizeCam = (units) => {
    const room = W - 72;
    const x = units * Math.min(1.8, room / 400);
    return x * room / Math.cbrt(room ** 3 + x ** 3) / units;
  };

  // Leaves room for the lamp where perspective enlarges it most.
  const lampReach = () => Math.min(W * 0.4, (W / 2 - 34) / 1.28);
  const lampAt = (lx, ly, lz) => [
    lx / 300 * lampReach(),
    ly / 300 * H * (ly < 0 ? 0.55 : 0.34),
    H * (0.2 + 0.26 * Math.log(lz / 100) / Math.log(20)),
  ];

  const target = () => {
    const P = page;
    const light = demo || S;
    const edge = P === 'position' ? (carry ? carry.edge : S.edge) : 'bottom';
    const side = isSide(edge);
    const zoomed = P === 'size' ? CALLER : P === 'previews' ? hot : -1;
    const r = row(zoomed);
    const units = r.len + 2 * PAD;
    const fit = (max, room) => Math.min(max, room / units);
    const cam = holdCam || {
      size: sizeCam(units),
      position: fit(1, Math.min(W, H) - 64),
      look: Math.min(fit(2.5, W - 64), H * 0.62 / (S.size + 2 * PAD)),
      light: fit(2.1, W * 0.62),
      attention: Math.min(fit(2.5, W - 64), H * 0.5 / (S.size + 2 * PAD)),
      behavior: fit(1.15, W - 40),
      displays: fit(0.7, W * 0.3),
      previews: fit(1.1, W - 32),
    }[P];

    const thick = (S.size + 2 * PAD) * cam;
    const len = units * cam;
    const T = { cam, tilt: P === 'light' ? TILT : 0, lift: P === 'light' ? light.elev * 1.5 * k : 0 };
    T.pw = side ? thick : len;
    T.ph = side ? len : thick;

    // Panel centre, from the stage's top left.
    const margin = S.floating ? S.margin : 0;
    let x = W / 2, y = H / 2;
    if (carry) ({ x, y } = carry);
    else if (P === 'position') {
      if (edge === 'top') y = margin * cam + thick / 2;
      if (edge === 'bottom') y = H - margin * cam - thick / 2;
      if (edge === 'left') x = margin * cam + thick / 2;
      if (edge === 'right') x = W - margin * cam - thick / 2;
    } else if (P === 'light') y = py;
    else if (P === 'size') y = H * 0.8 - thick / 2;
    else if (P === 'attention') y = H * 0.55;
    else if (P !== 'look') y = H - Math.min(margin, 24) * cam - thick / 2;
    T.dx = x - W / 2 + (slip ? slip.x : 0);
    T.dy = y - py + (slip ? slip.y : 0);
    T.hide = P === 'behavior' && desk.hidden ? H - y + thick / 2 + 6 : 0;
    T.dockO = P === 'displays' ? 0 : 1;

    // Icons stand on the panel's screen-edge side and grow away from it.
    const out = edge === 'bottom' || edge === 'right' ? 1 : -1;
    for (let i = 0; i < N; i++) {
      const s = S.size * r.f[i] * cam;
      const along = r.x[i] * cam;
      const cross = out * (thick / 2 - PAD * cam - s / 2);
      const dot = out * (thick / 2 - PAD * cam * 0.45);
      T[`i${i}x`] = side ? cross : along;
      T[`i${i}y`] = side ? along : cross;
      T[`i${i}s`] = s;
      T[`d${i}x`] = side ? dot : along;
      T[`d${i}y`] = side ? along : dot;
    }

    T.on = P === 'light' ? 1 : 0;
    T.lx = light.lx; T.ly = light.ly; T.lz = light.lz; T.lr = light.lr; T.elev = light.elev;
    T.strO = S.strength;
    [T.neutralO, T.warmO, T.coolO] = TONES[S.tone];

    const spot = badgeDrag || badgeSpot(S.corner, T);
    T.bx = spot.x; T.by = spot.y;
    T.badgeO = P === 'attention' && S.badge !== 'off' ? 1 : 0;
    T.badgeS = S.size * cam * (S.badge === 'dot' ? 0.2 : 0.4);

    // Sample window: scenery behind the glass on Look, an actor on Behavior.
    const ws = Math.min(1.05, W * 0.62 / WIN_W, H * 0.56 / WIN_H);
    T.winO = P === 'behavior' || P === 'look' ? 1 : P === 'position' ? 0.75 : 0;
    T.winS = P === 'look' ? Math.max(W * 0.58 / WIN_W, 0.9) : P === 'position' ? ws * 0.8 : ws;
    T.winX = P === 'behavior' ? (desk.x - 0.5) * W : P === 'look' ? -W * 0.12 : 0;
    T.winY = (P === 'behavior' ? desk.y * H : P === 'look' ? H * 0.52 : H * 0.48) - py;

    // Preview popup above the hovered icon.
    const n = windowCount();
    const crown = S.size * (S.zoom - 1) * cam;
    T.popY = y - thick / 2 - Math.max(0, crown - PAD * cam) - 14;
    T.popS = Math.min(1, (W - 80) / 330, (T.popY - 70) / 199);
    const tw = S.thumb * T.popS;
    T.popW = n * tw + (n - 1) * 8 + 20;
    T.popH = tw * 0.62 + 44;
    T.popX = clamp(W / 2 + row(popApp).x[popApp] * cam, T.popW / 2 + 10, Math.max(W / 2, W - T.popW / 2 - 26));
    T.popO = P === 'previews' ? 1 : 0;
    return T;
  };

  // Badge corner on the calling icon, relative to the panel centre. Auto uses
  // the top right for a dock at the bottom.
  const badgeSpot = (corner, T) => {
    const s = T[`i${CALLER}s`];
    return { x: T[`i${CALLER}x`] + (corner === 1 ? -1 : 1) * s * 0.38, y: T[`i${CALLER}y`] - s * 0.36 };
  };

  /* ---------- drawing ---------- */

  let T = {};
  let C = {};
  let raf = 0, last = 0, onScreen = false;
  let direct = null; // drawn values that follow the pointer without easing: Set, 'all' or null
  let attStart = -1;
  let demoTime = 0, stageHover = false, demoLeft = true;

  // World point (x right, y towards the viewer, z up) to stage pixels.
  const project = (x, y, z) => {
    const c = Math.cos(C.tilt), s = Math.sin(C.tilt);
    const f = persp / (persp - (y * s + z * c));
    return [W / 2 + x * f, py + (y * c - z * s) * f];
  };
  const at = (x, y, s) => `translate(${x.toFixed(2)}px,${y.toFixed(2)}px)${s === undefined ? '' : ` scale(${s.toFixed(4)})`}`;

  const seq = (t, frames) => {
    for (let i = 1; i < frames.length; i++) {
      if (t < frames[i][0]) {
        const [t0, a] = frames[i - 1], [t1, b] = frames[i];
        return a + (b - a) * (0.5 - Math.cos(Math.PI * (t - t0) / (t1 - t0)) / 2);
      }
    }
    return frames[frames.length - 1][1];
  };
  // The six attention animations with the timing of DockItem.qml.
  const ATT = {
    bounce: (t) => ({ up: t < 300 ? 1 - (1 - t / 300) ** 2 : t < 600 ? Math.abs(Math.cos((t - 300) / 300 * Math.PI * 1.5)) * (1 - (t - 300) / 300) : 0 }),
    wiggle: (t) => ({ rot: seq(t, [[0, 0], [80, 5], [240, -5], [360, 3], [480, -3], [580, 1], [680, -1], [760, 0]]) }),
    pulse: (t) => ({ grow: seq(t, [[0, 0], [600, 0.15], [1200, 0]]) }),
    glow: (t) => ({ glow: seq(t, [[0, 0.15], [800, 1], [1600, 0.15]]) }),
    dot: (t) => ({ dot: seq(t, [[0, 1], [400, 0.2], [800, 1]]) }),
    blink: (t) => ({ fade: seq(t, [[0, 1], [500, 0.3], [1000, 1]]) }),
  };
  const ATT_LOOP = { bounce: 1400, wiggle: 1760, pulse: 1600, glow: 1600, dot: 800, blink: 1000 };

  const drawAttention = (now) => {
    const t = now - attStart;
    // Undo can bring back None while an animation plays.
    if (attStart >= 0 && (S.att === 'none' || (S.dur > 0 && t > S.dur * 1000))) { attStart = -1; syncPlay(); }
    const a = attStart >= 0 && page === 'attention' ? ATT[S.att](t % ATT_LOOP[S.att]) : {};
    callerImg.style.transform = `translateY(${(-(a.up || 0) * 30).toFixed(2)}px) rotate(${((a.rot || 0) * 1.6).toFixed(2)}deg) scale(${(1 + (a.grow || 0)).toFixed(3)})`;
    callerImg.style.opacity = a.fade === undefined ? 1 : a.fade.toFixed(3);
    callerGlow.style.opacity = (a.glow || 0).toFixed(3);
    callerDot.style.opacity = (a.dot || 0).toFixed(3);
  };

  const draw = () => {
    const lit = C.on;
    world.style.transform = `translate(${W / 2}px,${py}px) rotateX(${(C.tilt * 180 / Math.PI).toFixed(3)}deg)`;
    stage.classList.toggle('is-3d', C.tilt > 0.06);

    dock.style.transform = `translate3d(${C.dx.toFixed(2)}px,${(C.dy + C.hide).toFixed(2)}px,${C.lift.toFixed(2)}px)`;
    dock.style.opacity = C.dockO.toFixed(3);
    const px = C.pw / T.pw, pyS = C.ph / T.ph;
    panel.style.transform = `scale(${px.toFixed(4)},${pyS.toFixed(4)})`;
    slabs.forEach((el, i) => { el.style.transform = `translateZ(${-(i + 1) * 3.2 * k}px) scale(${px.toFixed(4)},${pyS.toFixed(4)})`; });
    sheen.style.transform = `translateX(${(C.lx / 300 * 42).toFixed(2)}%)`;
    for (let i = 0; i < N; i++) {
      icons[i].style.transform = at(C[`i${i}x`], C[`i${i}y`], C[`i${i}s`] / ICON_BOX);
      dots[i].style.transform = at(C[`d${i}x`], C[`d${i}y`], C.cam * 0.5);
    }
    badge.style.transform = at(C.bx, C.by, C.badgeS / 64);
    badge.style.opacity = C.badgeO.toFixed(3);

    // Shadow: the dock projected from the lamp onto the ground, as in
    // outer_shadow.frag. At rest behind the flat pages it stays faint.
    const den = Math.max(1, C.lz - C.elev);
    const spread = C.lz / den;
    const sx = C.dx - C.lx * C.elev / den * C.cam;
    const sy = C.dy + C.hide - C.ly * C.elev / den * C.cam;
    const sigma = clamp(C.lr * spread * C.cam, SIGMAS[0], SIGMAS[4]);
    let hi = SIGMAS.findIndex((v) => v >= sigma);
    hi = Math.max(1, hi);
    const mix = Math.log(sigma / SIGMAS[hi - 1]) / Math.log(SIGMAS[hi] / SIGMAS[hi - 1]);
    const dark = (1 - (1 - C.strO) ** 2.1) * C.dockO * (S.style === 'transparent' ? lit : 0.5 + lit / 2);
    shadows.forEach((el, i) => {
      const w = i === hi ? mix : i === hi - 1 ? 1 - mix : 0;
      el.style.opacity = (w * dark).toFixed(3);
      if (w) el.style.transform = `${at(sx, sy)} scale(${(px * spread).toFixed(4)},${(pyS * spread).toFixed(4)})`;
    });

    win.style.transform = at(C.winX, C.winY, C.winS);
    win.style.opacity = C.winO.toFixed(3);

    const [wx, wy, wz] = lampAt(C.lx, C.ly, C.lz);
    pool.style.transform = at(wx * 0.75, wy * 0.6);
    pool.style.opacity = lit.toFixed(3);
    poolLights[0].style.opacity = C.neutralO.toFixed(3);
    poolLights[1].style.opacity = C.warmO.toFixed(3);
    poolLights[2].style.opacity = C.coolO.toFixed(3);
    dusk[0].style.opacity = C.warmO.toFixed(3);
    dusk[1].style.opacity = C.coolO.toFixed(3);

    const foot = project(wx, wy, 0);
    const bulb = project(wx, wy, wz);
    const stem = Math.hypot(foot[0] - bulb[0], foot[1] - bulb[1]);
    const lean = Math.atan2(foot[0] - bulb[0], foot[1] - bulb[1]);
    lampFoot.style.transform = at(foot[0], foot[1]);
    lampStem.style.transform = `${at(bulb[0], bulb[1])} rotate(${(-lean).toFixed(4)}rad) scaleY(${(stem / 100).toFixed(4)})`;
    lampGlow.style.transform = at(bulb[0], bulb[1], k);
    lampHalo.style.transform = at(bulb[0], bulb[1], haloRadius() / 100);

    pop.style.transform = `${at(C.popX - T.popW / 2, C.popY - T.popH)} scale(${(C.popW / T.popW).toFixed(4)},${(C.popH / T.popH).toFixed(4)})`;
    pop.style.opacity = C.popO.toFixed(3);

    drawGap();
    drawHandles();
  };

  const haloRadius = () => (24 + 34 * (C.lr - 0.5) / 19.5) * Math.max(0.8, k);

  // The measured gap between the lifted dock and its edge.
  const drawGap = () => {
    if (page !== 'position') return;
    const side = isSide(S.edge);
    const cx = W / 2 + C.dx, cy = py + C.dy;
    const gap = { top: cy - C.ph / 2, bottom: H - cy - C.ph / 2, left: cx - C.pw / 2, right: W - cx - C.pw / 2 }[S.edge];
    const [x, y] = { top: [cx, 0], bottom: [cx, H - gap], left: [0, cy], right: [W - gap, cy] }[S.edge];
    gapline.style.transform = `${at(x, y)} ${side ? 'rotate(-90deg)' : ''} scaleY(${Math.max(0, gap / 100).toFixed(4)})`;
  };

  const frame = (now) => {
    raf = 0;
    const dt = last ? Math.min(64, now - last) : 16;
    last = now;

    const drifting = demoLeft && !stageHover && page === 'light' && !reduced;
    if (drifting) {
      demoTime += dt;
      const t = demoTime / 1000;
      const ease = Math.min(1, t / 2.5); // leaves the resting place gently
      const s = Math.sin(t * 0.55 * ease);
      demo = {
        lx: Math.round(-170 + 200 * (1 - Math.cos(t * 0.5)) * ease * 0.98), ly: -150 + 50 * s, lz: 320 - 50 * s,
        lr: 5 + 2.5 * (1 - Math.cos(t * 0.5)) / 2, elev: S.elev,
      };
      T = target();
    }

    const slow = 1 - Math.exp(-dt / 150), quick = 1 - Math.exp(-dt / 95);
    let moving = false;
    for (const key in T) {
      const d = T[key] - C[key];
      if (!d) continue;
      const small = /O$|^cam$|^tilt$|^on$|^winS$/.test(key) ? 0.002 : 0.05;
      if (reduced || direct === 'all' || (direct && direct.has(key)) || Math.abs(d) < small) C[key] = T[key];
      else {
        C[key] += d * (/^(tilt|cam|on|lift)$/.test(key) ? slow : quick);
        moving = true;
      }
    }
    draw();
    drawAttention(now);
    const acting = drifting || (!reduced && attStart >= 0 && page === 'attention');
    if ((moving || acting) && onScreen && !document.hidden) raf = requestAnimationFrame(frame);
    else last = 0;
  };
  const request = () => { if (!raf) raf = requestAnimationFrame(frame); };
  // The lamp holds still under a pointer that comes to take it.
  stage.addEventListener('pointerenter', () => { stageHover = true; });
  stage.addEventListener('pointerleave', () => { stageHover = false; request(); });

  // Sizes and colours are written when a setting changes, never per frame.
  let laidOut = '';
  const retarget = () => {
    T = target();
    if (C.cam === undefined) C = { ...T };
    const r = Math.min(S.radius * T.cam, T.pw / 2, T.ph / 2);
    const key = [T.pw, T.ph, r, T.popW, T.popH].map((v) => v.toFixed(1)).join();
    if (key !== laidOut) {
      laidOut = key;
      [panel, ...slabs, ...shadows].forEach((el) => {
        el.style.width = `${T.pw}px`;
        el.style.height = `${T.ph}px`;
        el.style.margin = `${-T.ph / 2}px 0 0 ${-T.pw / 2}px`;
        el.style.borderRadius = `${r}px`;
      });
      pop.style.width = `${T.popW}px`;
      pop.style.height = `${T.popH}px`;
      pop.style.setProperty('--th', (S.thumb * T.popS / 320).toFixed(4));
    }
    request();
  };

  /* ---------- history ---------- */

  const clone = () => JSON.parse(JSON.stringify(S));
  const past = [], future = [];
  let lastKey = '', lastTime = 0;

  const record = (before, name, key = '') => {
    if (JSON.stringify(before) === JSON.stringify(S)) return;
    const now = performance.now();
    // Repeated arrow keys on one handle are one step.
    if (!key || key !== lastKey || now - lastTime > 900) past.push({ state: before, page, name });
    lastKey = key; lastTime = now;
    if (past.length > 100) past.shift();
    future.length = 0;
    syncHistory();
  };
  const change = (name, fn, key) => {
    bubble.classList.remove('is-on');
    settleDemo();
    const before = clone();
    fn();
    record(before, name, key);
    sync();
  };
  const travel = (from, to, verb) => {
    const step = from.pop();
    if (!step) return;
    settleDemo();
    to.push({ state: clone(), page: step.page, name: step.name });
    Object.assign(S, step.state);
    lastKey = '';
    if (step.page !== page) go(step.page);
    if (step.page === 'behavior') judgeDock();
    sync();
    syncHistory();
    live.textContent = `${verb} ${step.name}`;
  };
  const undo = () => travel(past, future, 'Undid:');
  const redo = () => travel(future, past, 'Redid:');
  const syncHistory = () => {
    // A disabled button would drop keyboard focus.
    if (!past.length && document.activeElement === undoBtn && future.length) { redoBtn.disabled = false; redoBtn.focus(); }
    if (!future.length && document.activeElement === redoBtn && past.length) { undoBtn.disabled = false; undoBtn.focus(); }
    undoBtn.disabled = !past.length;
    redoBtn.disabled = !future.length;
  };

  // The demo ends for good at the first touch; the light stays where it was.
  const settleDemo = () => {
    if (!demoLeft) return;
    demoLeft = false;
    if (demo) {
      Object.assign(S, { lx: Math.round(demo.lx), ly: Math.round(demo.ly), lz: snapTo(demo.lz, 10), lr: snapTo(demo.lr, 0.5) });
      demo = null;
      retarget();
    }
  };

  /* ---------- handles ---------- */

  // Finds the value whose drawn place (growing with the value) meets `goal`.
  const solve = (key, lo, hi, place, goal) => {
    const keep = S[key];
    for (let i = 0; i < 14; i++) {
      const mid = (lo + hi) / 2;
      S[key] = mid;
      if (place(target()) < goal) lo = mid; else hi = mid;
    }
    S[key] = keep;
    return (lo + hi) / 2;
  };
  // A corner pulled sideways follows sideways, pulled up it follows upwards;
  // in between it takes the mean by direction.
  const pull = (d, byX, byY) => {
    const w = d.dx * d.dx / (d.dx * d.dx + d.dy * d.dy || 1);
    return byX * w + byY * (1 - w);
  };
  const set = (key, v) => {
    const [, , lo, hi, step, , scale = 1] = FIELD[key];
    S[key] = clamp(snapTo(v, step / scale), lo / scale, hi / scale);
  };
  const right = (t) => t.dx + t.pw / 2;
  const top = (t) => -(t.dy - t.ph / 2);

  const slider = (key, name, kind, pageId, place, drag, extra = {}) => ({
    key, name, kind, page: pageId, place, drag,
    range: () => { const [, , lo, hi, , , scale = 1] = FIELD[key]; return [lo / scale, hi / scale, S[key]]; },
    text: () => (exact ? exactText(key) : WORDS[key](S[key])),
    keys: (dx, dy, big) => { const [, , , , step, , scale = 1] = FIELD[key]; set(key, S[key] + (dx || dy) * (big ? 10 : 1) * step / scale); },
    end: (toMax) => { const [, , lo, hi, , , scale = 1] = FIELD[key]; S[key] = (toMax ? hi : lo) / scale; },
    ...extra,
  });

  const EDGES = ['top', 'bottom', 'left', 'right'];
  const EDGE_NAMES = { top: 'Top', bottom: 'Bottom', left: 'Left', right: 'Right' };
  const CORNERS = ['Top-Right', 'Top-Left', 'Auto (edge-aware)'];
  const inward = () => ({ top: [0, 1], bottom: [0, -1], left: [1, 0], right: [-1, 0] })[S.edge];

  const liftTo = (v) => {
    S.floating = v >= 0.5;
    if (S.floating) set('margin', v);
  };
  const lampText = () => (exact ? `X ${S.lx}, Y ${S.ly}`
    : `${S.lx < -60 ? 'Left' : S.lx > 60 ? 'Right' : 'Centre'}, ${S.ly < -30 ? 'behind the dock' : S.ly > 30 ? 'in front of the dock' : 'above the dock'}`);

  const dockBox = () => {
    if (C.tilt < 0.01) return { x: W / 2 + C.dx, y: py + C.dy, w: C.pw, h: C.ph };
    const [ax, ay] = project(-C.pw / 2, -C.ph / 2, C.lift);
    const [bx, by] = project(C.pw / 2, C.ph / 2, C.lift);
    return { x: W / 2, y: (ay + by) / 2, w: Math.min(bx - W / 2, W / 2 - ax) * 2, h: by - ay };
  };

  const HANDLES = [
    slider('size', 'Icon size', 'corner', 'size', () => [W / 2 + C.dx + C.pw / 2, py + C.dy - C.ph / 2], (d) => {
      // Outwards and upwards both enlarge. The corner's own path rarely matches
      // the pull, so the dock slips by the difference and the grip stays in hand.
      slip = null;
      const UP = 0.6;
      const x0 = W / 2 + right(d.t), y0 = py - top(d.t);
      let dx = clamp(x0 + d.dx, 24, W - 24) - x0, dy = clamp(y0 + d.dy, 24, H - 24) - y0;
      const reach = (v) => { S.size = v; return right(target()); };
      const lo = reach(24) - right(d.t), hi = reach(96) - right(d.t);
      const want = dx - UP * dy;
      const over = want - clamp(want, lo, hi);
      if (over) {
        // Past the range the grip stops: take back what each direction added.
        const sign = Math.sign(over);
        const byX = Math.max(0, sign * dx), byY = Math.max(0, -sign * UP * dy);
        dx -= over * byX / (byX + byY);
        dy += over * byY / (byX + byY) / UP;
      }
      set('size', solve('size', 24, 96, right, right(d.t) + dx - UP * dy));
      const t = target();
      slip = { x: right(d.t) + dx - right(t), y: top(t) - top(d.t) + dy };
    }, { drop: () => { slip = null; } }),
    slider('gap', 'Icon spacing', 'gap', 'size', () => {
      const x = (C.i3x + C.i3s / 2 + C.i4x - C.i4s / 2) / 2;
      return [W / 2 + C.dx + x, py + C.dy - C.ph / 2 - 20];
    }, (d) => {
      const place = (t) => t.i3x + t.i3s / 2 + t.i4x - t.i4s / 2;
      set('gap', solve('gap', 0, 64, place, place(d.t) + 2 * d.dx));
    }),
    slider('zoom', 'Zoom factor', 'dot', 'size', () => [W / 2 + C.dx + C.i2x, py + C.dy + C.i2y - C.i2s / 2 - 16], (d) => {
      const place = (t) => -(t.dy + t.i2y - t.i2s / 2);
      set('zoom', solve('zoom', 1, 2, place, place(d.t) - d.dy));
    }),

    {
      name: 'Screen edge', kind: 'area', page: 'position', key: 'edge',
      place: () => [W / 2 + C.dx, py + C.dy], box: dockBox,
      range: () => [0, 3, EDGES.indexOf(S.edge)],
      text: () => EDGE_NAMES[carry ? carry.edge : S.edge],
      direct: new Set(['dx', 'dy']),
      drag: (d) => {
        if (!carry) {
          if (Math.hypot(d.dx, d.dy) < 5) return;
          carry = { x: 0, y: 0, edge: S.edge };
          stage.classList.add('is-carrying');
        }
        const t = target();
        // Keep the grabbed spot inside the dock when it turns.
        const ox = clamp(W / 2 + d.t.dx - d.x0, -t.pw / 2 + 12, t.pw / 2 - 12);
        const oy = clamp(py + d.t.dy - d.y0, -t.ph / 2 + 12, t.ph / 2 - 12);
        carry.x = clamp(d.x + ox, 0, W); carry.y = clamp(d.y + oy, 0, H);
        const far = { top: d.y / H, bottom: 1 - d.y / H, left: d.x / W, right: 1 - d.x / W };
        const near = EDGES.reduce((a, b) => (far[b] < far[a] ? b : a));
        if (far[near] < far[carry.edge] - 0.04) carry.edge = near;
        edges.forEach((el) => el.classList.toggle('is-near', el.dataset.edge === carry.edge));
      },
      drop: () => {
        if (carry) S.edge = carry.edge;
        carry = null;
        stage.classList.remove('is-carrying');
      },
      keys: (dx, dy) => { S.edge = dx ? (dx > 0 ? 'right' : 'left') : dy > 0 ? 'top' : 'bottom'; },
      end: (toMax) => { S.edge = toMax ? 'bottom' : 'top'; },
    },
    slider('margin', 'Floating margin', 'lift', 'position', () => {
      const [ix, iy] = inward();
      return [W / 2 + C.dx + ix * (C.pw / 2 + 20), py + C.dy + iy * (C.ph / 2 + 20)];
    }, (d) => {
      const [ix, iy] = inward();
      liftTo((d.from.floating ? d.from.margin : 0) + (d.dx * ix + d.dy * iy) / T.cam);
    }, {
      range: () => [0, 128, S.floating ? S.margin : 0],
      text: () => (S.floating && exact ? exactText('margin') : WORDS.margin(S.margin)),
      keys: (dx, dy, big) => liftTo((S.floating ? S.margin : 0) + (dx || dy) * (big ? 10 : 1)),
      end: (toMax) => liftTo(toMax ? 128 : 0),
    }),

    slider('radius', 'Corner radius', 'dot', 'look', () => {
      const r = C.cam * S.radius * 0.8 + 4;
      return [W / 2 + C.dx + C.pw / 2 - r, py + C.dy - C.ph / 2 + r];
    }, (d) => set('radius', d.from.radius + (d.dy - d.dx) / 2 / (T.cam * 0.8))),

    {
      name: 'Panel elevation', kind: 'area', page: 'light', key: 'elev',
      place: () => { const b = dockBox(); return [b.x, b.y]; }, box: dockBox,
      range: () => [1, 50, S.elev],
      text: () => (exact ? exactText('elev') : WORDS.elev(S.elev)),
      drag: (d) => set('elev', d.from.elev - d.dy / (1.5 * k * Math.sin(TILT))),
      keys: (dx, dy, big) => set('elev', S.elev + (dx || dy) * (big ? 10 : 1)),
      end: (toMax) => set('elev', toMax ? 50 : 1),
    },
    slider('lz', 'Light height', 'lift', 'light', () => {
      const [x, y, z] = lampAt(C.lx, C.ly, C.lz);
      return project(x, y, z * 0.45);
    }, (d) => {
      const span = 0.26 * H * 0.45 * Math.sin(TILT);
      const f = clamp(Math.log(d.from.lz / 100) / Math.log(20) - d.dy / span, 0, 1);
      set('lz', 100 * 20 ** f);
    }, { keys: (dx, dy, big) => set('lz', S.lz + (dx || dy) * (big ? 200 : 20)) }),
    slider('lr', 'Light radius', 'ring', 'light', () => {
      const [bx, by] = project(...lampAt(C.lx, C.ly, C.lz));
      const flip = bx > W - 90 ? -1 : 1;
      return [bx + flip * haloRadius() * 0.82, by + haloRadius() * 0.57];
    }, (d) => {
      const [bx, by] = project(...lampAt(C.lx, C.ly, C.lz));
      const grown = Math.hypot(d.x - bx, d.y - by) - Math.hypot(d.x0 - bx, d.y0 - by);
      set('lr', d.from.lr + grown * 19.5 / (34 * Math.max(0.8, k)));
    }),
    {
      name: 'Light position', kind: 'bulb', page: 'light', key: 'lamp', roledescription: '2D slider',
      place: () => project(...lampAt(C.lx, C.ly, C.lz)),
      range: () => [-300, 300, S.lx],
      text: lampText,
      drag: (d) => {
        const sx = d.x - d.x0 + d.at[0] - W / 2, sy = d.y - d.y0 + d.at[1] - py;
        const h = lampAt(0, 0, S.lz)[2];
        const c = Math.cos(TILT), s = Math.sin(TILT);
        const wy = (sy * (persp - h * c) + persp * h * s) / (persp * c + sy * s);
        const wx = sx * (persp - (wy * s + h * c)) / persp;
        set('lx', wx / lampReach() * 300);
        set('ly', wy / (H * (wy < 0 ? 0.55 : 0.34)) * 300);
      },
      keys: (dx, dy, big) => { set('lx', S.lx + dx * (big ? 50 : 10)); set('ly', S.ly - dy * (big ? 50 : 10)); },
      end: (toMax) => set('lx', toMax ? 300 : -300),
    },

    {
      name: 'Badge position', kind: 'badge', below: () => C.i2s + 16, page: 'attention', key: 'corner', off: () => S.badge === 'off',
      place: () => [W / 2 + C.dx + C.bx, py + C.dy + C.by],
      range: () => [0, 2, S.corner],
      text: () => CORNERS[badgeDrag ? badgeDrag.spot : S.corner],
      direct: new Set(['bx', 'by']),
      begin: () => stage.classList.add('is-badging'),
      drag: (d) => {
        const x = clamp(d.t.bx + d.dx, -W / 2 - d.t.dx + 28, W / 2 - d.t.dx - 28);
        const y = clamp(d.t.by + d.dy, -py - d.t.dy + 28, H - py - d.t.dy - 28);
        const all = spotPlaces();
        const gone = all.map(([sx, sy]) => Math.hypot(W / 2 + d.t.dx + x - sx, py + d.t.dy + y - sy));
        badgeDrag = { x, y, spot: gone.indexOf(Math.min(...gone)) };
        spots.forEach((el, i) => el.classList.toggle('is-near', i === badgeDrag.spot));
      },
      drop: () => {
        if (badgeDrag) S.corner = badgeDrag.spot;
        badgeDrag = null;
        stage.classList.remove('is-badging');
      },
      keys: (dx, dy) => { S.corner = (S.corner + (dx || dy) + 3) % 3; },
      end: (toMax) => { S.corner = toMax ? 2 : 0; },
    },

    {
      name: 'Sample window', kind: 'area', page: 'behavior', key: '', roledescription: '2D slider', sample: true,
      place: () => [W / 2 + C.winX, py + C.winY],
      box: () => ({ x: W / 2 + C.winX, y: py + C.winY, w: WIN_W * C.winS, h: WIN_H * C.winS }),
      range: () => [0, 100, Math.round(desk.y * 100)],
      text: () => (covering() ? 'Over the dock' : 'Clear of the dock'),
      direct: new Set(['winX', 'winY']),
      begin: () => { desk.fx = desk.x; desk.fy = desk.y; },
      drag: (d) => { moveWindow(desk.fx + d.dx / W, desk.fy + d.dy / H); },
      keys: (dx, dy, big) => moveWindow(desk.x + dx * (big ? 0.2 : 0.05), desk.y - dy * (big ? 0.2 : 0.05)),
      end: (toMax) => moveWindow(desk.x, toMax ? 0.8 : 0.3),
    },

    slider('thumb', 'Thumbnail width', 'corner', 'previews', () => [C.popX + C.popW / 2, C.popY - C.popH], (d) => {
      const v = pull(d, solve('thumb', 120, 320, (t) => t.popX + t.popW / 2, d.t.popX + d.t.popW / 2 + d.dx),
        solve('thumb', 120, 320, (t) => t.popH, d.t.popH - d.dy));
      S.thumb = clamp(Math.round(v), 120, 320);
    }),
  ];

  const spotPlaces = () => {
    const s = C[`i${CALLER}s`], x = W / 2 + C.dx + C[`i${CALLER}x`], y = py + C.dy + C[`i${CALLER}y`];
    return [[x + s * 0.38, y - s * 0.36], [x - s * 0.38, y - s * 0.36], [x, y - s * 0.5 - 44]];
  };

  const GLYPHS = {
    corner: '<svg viewBox="0 0 20 20"><path d="M6 4.500h7a2.5 2.5 0 0 1 2.5 2.500v7"/></svg>',
    gap: '<svg viewBox="0 0 20 20"><path d="M10 3v14M6 7 3 10l3 3M14 7l3 3-3 3"/></svg>',
    lift: '<svg viewBox="0 0 20 20"><path d="M10 3.500v13M7 6.500l3-3 3 3M7 13.500l3 3 3-3"/></svg>',
  };

  let held = null; // the handle being dragged, with its starting point

  HANDLES.forEach((h) => {
    const el = make(`st-handle st-handle--${h.kind}`);
    h.el = el;
    el.innerHTML = `<span class="hd">${GLYPHS[h.kind] || ''}</span>`;
    el.setAttribute('role', 'slider');
    el.setAttribute('aria-label', h.name);
    if (h.roledescription) el.setAttribute('aria-roledescription', h.roledescription);
    stage.insertBefore(el, bubble);

    el.addEventListener('pointerdown', (e) => {
      if (e.button || held) return;
      try { el.setPointerCapture(e.pointerId); } catch { /* the pointer is already gone */ }
      settleDemo();
      C = { ...C, ...pick(T, h.page) };
      const r = stage.getBoundingClientRect();
      if (h.page !== 'size') holdCam = T.cam;
      held = { h, id: e.pointerId, rx: r.left, ry: r.top, x0: e.clientX - r.left, y0: e.clientY - r.top, from: clone(), t: { ...T }, at: h.place() };
      direct = h.direct || 'all';
      if (h.begin) h.begin();
      el.classList.add('is-held');
      stage.classList.add('is-dragging');
      showBubble(h);
    });
    el.addEventListener('pointermove', (e) => {
      if (!held || held.h !== h || e.pointerId !== held.id) return;
      const x = e.clientX - held.rx, y = e.clientY - held.ry;
      h.drag({ ...held, x, y, dx: x - held.x0, dy: y - held.y0 });
      if (Math.hypot(x - held.x0, y - held.y0) > 3) learned();
      sync();
      showBubble(h);
    });
    const release = (e) => {
      if (!held || held.h !== h || e.pointerId !== held.id) return;
      const before = held.from;
      held = null; direct = null; holdCam = 0;
      if (h.drop) h.drop();
      if (!h.sample) record(before, h.name);
      el.classList.remove('is-held');
      stage.classList.remove('is-dragging');
      bubble.classList.remove('is-on');
      sync();
    };
    el.addEventListener('pointerup', release);
    el.addEventListener('pointercancel', release);

    el.addEventListener('keydown', (e) => {
      if (e.ctrlKey || e.metaKey || e.altKey) return;
      const dir = { ArrowRight: [1, 0], ArrowLeft: [-1, 0], ArrowUp: [0, 1], ArrowDown: [0, -1], PageUp: [0, 1], PageDown: [0, -1] }[e.key];
      const end = e.key === 'Home' || e.key === 'End';
      if (!dir && !end) return;
      e.preventDefault();
      const act = () => (end ? h.end(e.key === 'End') : h.keys(dir[0], dir[1], e.shiftKey || e.key.startsWith('Page')));
      learned();
      if (h.sample) { act(); sync(); } else change(h.name, act, h.key);
      showBubble(h);
    });
    el.addEventListener('blur', () => bubble.classList.remove('is-on'));
  });

  // A grabbed scene stops easing: what the handle drives is where it should be.
  function pick(t, pageId) {
    return pageId === 'behavior' ? { winX: t.winX, winY: t.winY } : t;
  }

  const drawHandles = () => {
    for (const h of HANDLES) {
      if (h.page !== page) continue;
      const [x, y] = h.place();
      h.el.style.transform = at(x, y);
      if (h.box) {
        // Hit areas are resized only when the thing they cover was.
        const b = h.box();
        const size = `${Math.round(b.w)},${Math.round(b.h)}`;
        if (size !== h.size) {
          h.size = size;
          h.el.style.width = `${b.w}px`; h.el.style.height = `${b.h}px`;
          h.el.style.margin = `${-b.h / 2}px 0 0 ${-b.w / 2}px`;
        }
      }
      if (h.bubbled) {
        // Above the handle (and the lamp's halo), or beside it where the stage ends.
        const lamp = h.key === 'lamp' || h.key === 'lr' ? project(...lampAt(C.lx, C.ly, C.lz)) : null;
        const bx = lamp ? lamp[0] : x, by = lamp ? lamp[1] : y;
        const up = lamp ? haloRadius() : h.box ? h.box().h / 2 : 18;
        if (h.below) bubble.style.transform = `${at(bx, by + h.below())} translate(-50%,0)`;
        else if (by - up - 44 > 0) bubble.style.transform = `${at(clamp(bx, 90, W - 90), by - up - 10)} translate(-50%,-100%)`;
        else bubble.style.transform = `${at(bx + (bx > W - 190 ? -1 : 1) * ((h.box ? h.box().w / 2 : up) + 12), Math.max(20, by))} translate(${bx > W - 190 ? '-100%' : 0},-50%)`;
      }
    }
    if (page === 'attention') spotPlaces().forEach(([x, y], i) => { spots[i].style.transform = at(x, y); });
    if (page === 'previews') appButtons.forEach((el, i) => { el.style.transform = at(W / 2 + C.dx + C[`i${i}x`], py + C.dy); });
  };

  const showBubble = (h) => {
    HANDLES.forEach((other) => { other.bubbled = other === h; });
    bubble.textContent = h.text();
    bubble.classList.add('is-on');
    request();
  };

  // One hint per page, gone after the first drag there.
  const taught = new Set();
  const learned = () => {
    if (taught.has(page)) return;
    taught.add(page);
    hint.classList.remove('is-on');
  };

  /* ---------- Behavior: a dock that really hides ---------- */

  let edgeTouched = false;
  let hideTimer = 0;
  const covering = () => {
    const ws = T.winS || 1;
    const x = (desk.x - 0.5) * W, y = desk.y * H;
    const dockTop = py + T.dy - T.ph / 2;
    return y + WIN_H * ws / 2 > dockTop && Math.abs(x) < WIN_W * ws / 2 + T.pw / 2;
  };
  const judgeDock = (now) => {
    const wants = S.vis !== 'always' && !edgeTouched && (S.vis === 'autohide' || covering());
    clearTimeout(hideTimer);
    if (wants === desk.hidden) return;
    const flip = () => { desk.hidden = wants; stage.classList.toggle('is-away', wants); retarget(); };
    if (now) flip();
    else hideTimer = setTimeout(flip, wants ? S.hideDelay : S.showDelay);
  };
  const moveWindow = (x, y) => {
    desk.x = clamp(x, 0.12, 0.88);
    desk.y = clamp(y, 0.22, 0.86);
    judgeDock();
  };
  const touchEdge = (on) => {
    if (edgeTouched === on) return;
    edgeTouched = on;
    judgeDock();
  };
  stage.addEventListener('pointermove', (e) => {
    if (page !== 'behavior' || S.vis === 'always' || held || e.pointerType === 'touch') return;
    const y = e.clientY - stage.getBoundingClientRect().top;
    touchEdge(y > (desk.hidden ? H - 22 : py + T.dy - T.ph / 2));
  });
  stage.addEventListener('pointerleave', (e) => {
    if (page === 'behavior' && e.pointerType !== 'touch') touchEdge(document.activeElement === reveal);
  });
  let revealTimer = 0;
  reveal.addEventListener('click', () => {
    clearTimeout(revealTimer);
    touchEdge(true);
    learned();
    revealTimer = setTimeout(() => touchEdge(false), 2600);
  });
  reveal.addEventListener('blur', () => { clearTimeout(revealTimer); touchEdge(false); });

  /* ---------- Displays & Desktops ---------- */

  const OUTPUTS = ['DP-1', 'HDMI-A-1', 'eDP-1'];
  let active = 0;
  const shownOn = () => ({
    primary: [true, false, false], all: [true, true, true], follow: OUTPUTS.map((_, i) => i === active), selected: S.outs,
  })[S.mon];
  const monitors = OUTPUTS.map((name, i) => {
    const el = make('mon', monsEl, 'button');
    el.type = 'button';
    el.innerHTML = `<span class="mon-screen"><span class="mon-dock">${APPS.map((a, n) => `<span${n === 1 || n === 3 ? ' class="is-other"' : ''}>${icon(n)}</span>`).join('')}</span></span><span class="mon-name">${name}${i ? '' : ' · Primary'}</span>`;
    el.addEventListener('click', () => {
      learned();
      if (S.mon === 'follow') { active = i; sync(); return; }
      const next = shownOn().slice();
      next[i] = !next[i];
      if (!next.includes(true)) {
        live.textContent = 'The dock needs at least one display';
        say(el, 'The dock needs at least one display');
        return;
      }
      change('Displays', () => { S.mon = 'selected'; S.outs = next; });
    });
    el.addEventListener('pointerenter', (e) => {
      if (S.mon === 'follow' && e.pointerType !== 'touch' && active !== i) { active = i; sync(); }
    });
    return el;
  });
  let sayTimer = 0;
  const say = (el, text) => {
    HANDLES.forEach((h) => { h.bubbled = false; });
    bubble.textContent = text;
    bubble.style.transform = `${at(clamp(el.offsetLeft + el.offsetWidth / 2, 150, W - 150), el.offsetTop + 8)} translate(-50%,-100%)`;
    bubble.classList.add('is-on');
    clearTimeout(sayTimer);
    sayTimer = setTimeout(() => bubble.classList.remove('is-on'), 2200);
  };

  /* ---------- Window Previews ---------- */

  const ART = { dolphin: 11, konsole: 9, kate: 8, settings: 7, firefox: 6 };
  const TITLES = [['Home'], ['~ : bash', 'krema : just'], ['notes.md'], ['Colors'], ['KDE Community']];
  const fillPop = () => {
    const [id, name] = APPS[popApp];
    popHead.innerHTML = `${icon(popApp)}<b>${name}</b><span>${TITLES[popApp].slice(0, windowCount()).join(' · ')}</span>`;
    popRow.innerHTML = `<div class="pop-thumb"><div class="win-art art-${id}">${'<i></i>'.repeat(ART[id])}</div></div>`.repeat(windowCount());
  };
  let hoverTimer = 0;
  const openPreview = (i, wait) => {
    clearTimeout(hoverTimer);
    if (hot !== i) { hot = i; retarget(); }
    if (popApp === i) return;
    const open = () => { popApp = i; fillPop(); sync(); };
    if (wait && S.hover) hoverTimer = setTimeout(open, S.hover);
    else open();
  };
  const appButtons = APPS.map(([, name], i) => {
    const el = make('st-app', null, 'button');
    el.type = 'button';
    el.setAttribute('aria-label', `Preview ${name}`);
    stage.insertBefore(el, HANDLES[0].el);
    el.addEventListener('pointerenter', (e) => { if (!held && e.pointerType !== 'touch') openPreview(i, true); });
    el.addEventListener('focus', () => openPreview(i, false));
    el.addEventListener('click', () => openPreview(i, false));
    return el;
  });
  stage.addEventListener('pointerleave', () => {
    if (hot !== popApp) { clearTimeout(hoverTimer); hot = popApp; retarget(); }
  });

  /* ---------- Attention ---------- */

  const call = () => { attStart = S.att === 'none' || reduced ? -1 : performance.now(); syncPlay(); request(); };
  const syncPlay = () => {
    const on = attStart >= 0;
    playBtn.textContent = on ? 'Stop' : 'Play';
    playBtn.setAttribute('aria-label', on ? 'Stop the attention animation' : 'Play the attention animation');
    playBtn.classList.toggle('is-playing', on);
    playBtn.hidden = page !== 'attention' || S.att === 'none' || reduced;
  };
  playBtn.addEventListener('click', () => { if (attStart >= 0) { attStart = -1; syncPlay(); request(); } else call(); });

  /* ---------- choices below the stage ---------- */

  const tile = (n) => '<i></i>'.repeat(n);
  const bar = `<span class="p-bar">${tile(3)}</span>`;
  const PICS = {
    zstyle: () => `<span class="p-bar p-zoom">${tile(5)}</span>`,
    edge: () => '<span class="p-screen"><span class="p-line"></span></span>',
    floating: () => `<span class="p-ground"></span>${bar}`,
    style: () => `<span class="p-lines">${tile(5)}</span>${bar}`,
    mood: () => bar,
    att: () => icon(CALLER),
    badge: () => `${icon(CALLER)}<b></b>`,
    vis: () => `<span class="p-win"></span>${bar}`,
    mon: () => '<span class="p-screen"><span class="p-line"></span></span><span class="p-screen"><span class="p-line"></span></span>',
    vd: () => `<span class="p-bar">${tile(4)}</span>`,
  };
  const mood = () => Object.keys(MOODS).find((m) => Object.keys(MOODS[m]).every((key) => Math.abs(MOODS[m][key] - (demo || S)[key] || 0) < 0.001));
  const chosen = (name) => (name === 'mood' ? !demoLeft && mood() : name === 'floating' ? (S.floating ? 'yes' : 'no') : S[name]);

  $$('.sm-set input[type="radio"]').forEach((input) => {
    const name = input.closest('[data-set]').dataset.set;
    const pic = make(`pic pic-${name} pic-${input.value}`);
    pic.setAttribute('aria-hidden', 'true');
    pic.innerHTML = PICS[name]();
    input.after(pic);
    const group = input.closest('fieldset').querySelector('legend').textContent;
    const pickIt = () => {
      if (name === 'att') attStart = -1;
      change(group, () => {
        if (name === 'mood') Object.assign(S, MOODS[input.value], { tone: input.value });
        else if (name === 'floating') S.floating = input.value === 'yes';
        else S[name] = input.value;
        if (name === 'mon' && S.mon === 'selected' && !S.outs.includes(true)) S.outs[0] = true;
      });
      if (name === 'att') call();
      if (name === 'vis') {
        // Act the choice out: a window comes over the dock, or makes room.
        edgeTouched = false;
        desk.x = 0.5;
        desk.y = S.vis === 'autohide' ? 0.42 : 0.66;
        judgeDock(S.vis !== 'dodge');
        sync();
      }
    };
    input.addEventListener('change', pickIt);
    // Picking the current animation again replays it.
    if (name === 'att') input.addEventListener('click', () => { if (attStart < 0 && S.att === input.value) call(); });
  });

  const ranges = $$('[data-range]');
  ranges.forEach((el) => {
    const key = el.dataset.range;
    let before = null;
    el.addEventListener('input', () => {
      settleDemo();
      before = before || clone();
      S[key] = Number(el.value);
      sync();
    });
    el.addEventListener('change', () => {
      if (before) record(before, FIELD[key][1], el.id);
      before = null;
    });
  });

  const inputs = {};
  Object.entries(EXACT).forEach(([id, list]) => list.forEach(([key, name, lo, hi, step, unit, scale = 1]) => {
    const label = make('sm-field', fields, 'label');
    label.dataset.for = id;
    label.innerHTML = `<span>${name}</span><input type="number" min="${lo}" max="${hi}" step="${step}" inputmode="decimal"><span>${unit}</span>`;
    const input = inputs[key] = label.querySelector('input');
    input.addEventListener('change', () => {
      const v = input.valueAsNumber;
      if (Number.isFinite(v)) change(name, () => set(key, v / scale), `field-${key}`);
      input.value = Number((S[key] * scale).toFixed(2));
    });
  }));

  /* ---------- everything the settings show up in ---------- */

  const sync = () => {
    retarget();
    $$('.sm-set input[type="radio"]').forEach((el) => { el.checked = chosen(el.closest('[data-set]').dataset.set) === el.value; });
    ranges.forEach((el) => {
      const key = el.dataset.range;
      if (Number(el.value) !== S[key]) el.value = S[key];
      el.setAttribute('aria-valuetext', key === 'hover' && !exact ? WORDS.hover(S.hover) : exactText(key));
      el.disabled = key === 'opacity' && S.style === 'transparent';
    });
    for (const key in inputs) {
      const v = String(Number((S[key] * (FIELD[key][6] || 1)).toFixed(2)));
      if (inputs[key] !== document.activeElement || held) inputs[key].value = v;
      inputs[key].disabled = (key === 'margin' && !S.floating) || (key === 'opacity' && S.style === 'transparent') || (key === 'other' && S.vd !== 'dim');
    }
    HANDLES.forEach((h) => {
      const [lo, hi, now] = h.range();
      h.el.setAttribute('aria-valuemin', lo);
      h.el.setAttribute('aria-valuemax', hi);
      h.el.setAttribute('aria-valuenow', now);
      h.el.setAttribute('aria-valuetext', h.text());
      const on = h.page === page && !(h.off && h.off());
      h.el.classList.toggle('is-on', on);
      h.el.tabIndex = on ? 0 : -1;
    });
    stage.dataset.style = S.style;
    stage.dataset.badge = S.badge;
    stage.dataset.vis = S.vis;
    stage.dataset.edge = S.edge;
    stage.style.setProperty('--glass', S.style === 'transparent' ? 0 : S.opacity);
    icons[CALLER].style.zIndex = S.zstyle === 'overlap' ? 1 : '';
    reveal.hidden = page !== 'behavior' || S.vis === 'always';
    const on = shownOn();
    monitors.forEach((el, i) => {
      el.setAttribute('aria-pressed', String(on[i]));
      el.classList.toggle('is-on', on[i]);
    });
    monsEl.dataset.vd = S.vd;
    monsEl.style.setProperty('--other', S.other);
    if (page !== 'attention') attStart = -1;
    syncPlay();
    request();
  };

  /* ---------- pages ---------- */

  const go = (id) => {
    page = id;
    const tab = tabs.find((t) => t.dataset.to === id);
    tabs.forEach((t) => {
      t.setAttribute('aria-selected', String(t === tab));
      t.tabIndex = t === tab ? 0 : -1;
    });
    const list = tab.parentElement;
    list.scrollTo({ left: tab.offsetLeft - (list.clientWidth - tab.offsetWidth) / 2, behavior: reduced ? 'auto' : 'smooth' });
    $('[data-main]').setAttribute('aria-labelledby', tab.id);
    articles.forEach((el) => {
      el.hidden = el.dataset.page !== id;
      if (el.hidden) return;
      $('[data-title]').textContent = $('h3', el).textContent;
      $('[data-sub]').textContent = $('p', el).textContent;
    });
    fields.querySelectorAll('.sm-field').forEach((el) => { el.hidden = el.dataset.for !== id; });
    stage.dataset.page = id;
    stage.setAttribute('aria-label', `${$('[data-title]').textContent} stage`);
    bubble.classList.remove('is-on');
    hint.textContent = HINTS[id];
    hint.classList.toggle('is-on', !taught.has(id));
    monsEl.inert = id !== 'displays';
    appButtons.forEach((el) => { el.hidden = id !== 'previews'; });
    edgeTouched = false;
    if (id === 'behavior') judgeDock(true);
    if (id === 'attention') call();
  };
  const open = (id) => { settleDemo(); go(id); sync(); };
  tabs.forEach((tab, i) => {
    tab.addEventListener('click', () => { if (tab.dataset.to !== page) open(tab.dataset.to); });
    tab.addEventListener('keydown', (e) => {
      const n = { ArrowDown: i + 1, ArrowRight: i + 1, ArrowUp: i - 1, ArrowLeft: i - 1, Home: 0, End: tabs.length - 1 }[e.key];
      if (n === undefined) return;
      e.preventDefault();
      const next = tabs[(n + tabs.length) % tabs.length];
      open(next.dataset.to);
      next.focus({ preventScroll: true });
    });
  });

  undoBtn.addEventListener('click', undo);
  redoBtn.addEventListener('click', redo);
  exactBtn.addEventListener('click', () => {
    exact = !exact;
    exactBtn.setAttribute('aria-pressed', String(exact));
    fields.hidden = !exact;
    sync();
  });
  root.addEventListener('keydown', (e) => {
    if (!(e.ctrlKey || e.metaKey) || e.altKey || e.key.toLowerCase() !== 'z' || e.target.type === 'number') return;
    e.preventDefault();
    if (e.shiftKey) redo(); else undo();
  });

  /* ---------- lifecycle ---------- */

  const measure = () => {
    const w = stage.clientWidth, h = stage.clientHeight;
    if (!w || (w === W && h === H && laidOut)) return;
    W = w; H = h;
    k = H / 420;
    py = Math.round(H * 0.7);
    persp = 1100 * k;
    stage.style.setProperty('--persp', `${persp}px`);
    stage.style.setProperty('--py', `${py}px`);
    floor.style.width = `${Math.max(W, H) * 2}px`;
    fillPop();
    retarget();
    C = { ...T };
  };

  root.classList.add('is-live');
  ['[data-side]', '[data-head]', '[data-stage]'].forEach((s) => { $(s).hidden = false; });
  stage.setAttribute('role', 'group');
  go(page);
  measure();
  sync();
  syncHistory();

  new ResizeObserver(measure).observe(stage);
  new IntersectionObserver((entries) => {
    onScreen = entries[entries.length - 1].isIntersecting;
    if (onScreen) request();
  }).observe(stage);
  document.addEventListener('visibilitychange', () => { if (!document.hidden) request(); });
  mqReduce.addEventListener('change', () => { reduced = mqReduce.matches; if (reduced) { settleDemo(); attStart = -1; } sync(); });
})();
