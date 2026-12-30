const fs = require("fs"),
  path = require("path"),
  dxt = require("dxt-js"),
  sharp = require("sharp");
if (process.argv.length !== 5)
  throw Error("Usage: node graphics.js stock_sa2v stock_settings.png new_output");
const root = path.resolve(process.argv[2]) + path.sep,
  output = path.resolve(process.argv[4]) + path.sep;
const expected = require("./checksums.json");
for (const [name, digest] of Object.entries(expected)) {
  const input = name === "settings.png" ? process.argv[3] : root + name;
  if (require("crypto").createHash("sha256").update(fs.readFileSync(input)).digest("hex") !== digest)
    throw Error("Unsupported file " + name);
}
fs.mkdirSync(output);
const ui = require("./typeset")(root + "mods/ui/");
function asset(f) {
  const name = /^mods\/ui\/([a-z]+)\.pak$/.exec(f);
  return name && ui[name[1]] ? Buffer.from(ui[name[1]]) : fs.readFileSync(root + f);
}
const pages = require("./pages.json");
function decode(p, d = fs.readFileSync(root + p.f)) {
  let { w, h, fmt, off, l, mask } = p,
    b = d.subarray(off, off + l);
  if (fmt) return Buffer.from(dxt.decompress(Uint8Array.from(b), w, h, dxt.flags[fmt]));
  b = Buffer.from(b);
  if (mask === 16711680)
    for (let i = 0; i < b.length; i += 4) {
      let x = b[i];
      b[i] = b[i + 2];
      b[i + 2] = x;
    }
  return b;
}
function read(p, b = decode(p)) {
  return sharp(b, { raw: { width: p.w, height: p.h, channels: 4 } });
}
const reg = {};
for (let n of ["shop", "bosssel", "prize", "cselui", "charpop", "extralevels", "music"]) {
  let b = fs.readFileSync(root + "mods/ui/" + n + "/sa2v_" + n + ".reg"),
    a = 12 + 4 * b[8],
    s = (b.length - a) / b.readUInt32LE(4);
  reg[n] = Array.from({ length: b.readUInt32LE(4) }, (_, i) =>
    Array.from({ length: s / 2 }, (_, k) => b.readUInt16LE(a + i * s + 2 * k)),
  );
}
const cache = {},
  dest = {},
  log = [],
  stash = output + "audit/",
  miss = new Set();
const src = (k) => (cache[k] ??= decode(pages[k], asset(pages[k].f)));
const at = (k, x, y) => 4 * (x + y * pages[k].w);
function mask(k, x, y, w, h, how = "white") {
  const d = src(k),
    a = Buffer.alloc(w * h);
  for (let j = 0; j < h; j++)
    for (let i = 0; i < w; i++) {
      let p = at(k, x + i, y + j),
        r = d[p],
        g = d[p + 1],
        b = d[p + 2],
        v = d[p + 3];
      a[j * w + i] = Math.round(
        v *
          (how === "alpha"
            ? 1
            : how === "black"
              ? 1 - Math.max(r, g, b) / 255
              : Math.min(1, Math.max(0, (Math.min(r, g, b) - 50) / 191))),
      );
    }
  return { w, h, a };
}
function trim({ w, h, a }, vert = true) {
  let x = w,
    y = h,
    u = -1,
    v = -1;
  for (let i = 0; i < w * h; i++)
    if (a[i] > 80) {
      x = Math.min(x, i % w);
      u = Math.max(u, i % w);
      y = Math.min(y, Math.floor(i / w));
      v = Math.max(v, Math.floor(i / w));
    }
  if (u < 0) throw Error("empty " + w + " " + h);
  if (!vert) {
    y = 0;
    v = h - 1;
  }
  let W = u - x + 1,
    H = v - y + 1,
    b = Buffer.alloc(W * H);
  for (let j = 0; j < H; j++) a.copy(b, j * W, (y + j) * w + x, (y + j) * w + x + W);
  return { w: W, h: H, a: b, x, y };
}
let fonts = { reg: {}, head: {}, btn: {}, bold: {} },
  words = {};
function split(k, x, y, w, h, text, font = "btn") {
  const m = mask(k, x, y, w, h);
  let s = Array.from(
    { length: w },
    (_, i) => +Array.from({ length: h }, (_, j) => m.a[j * w + i]).some((v) => v > 150),
  ).join("");
  let runs = [...s.matchAll(/1+/g)];
  if (runs.length !== text.length) {
    console.log(
      "split",
      k,
      text,
      runs.length,
      runs.map((t) => t.index + x),
    );
    return;
  }
  runs.forEach((t, i) => (fonts[font][text[i]] ??= mask(k, x + t.index, y, t[0].length, h)));
}
for (let [idx, c] of [...Array(94)].map((_, i) => [i + 353, String.fromCharCode(i + 33)])) {
  let [p, x, y, w, h] = reg.prize[idx];
  fonts.reg[c] = trim(mask("prize_" + p, x, y, w, h), false);
}
const french = "xbla_menu_2_0";
for (let [y, t] of [
  [11, "1JOUEUR"],
  [71, "HISTOIRE"],
  [151, "BOSS"],
  [211, "MODEVS"],
  [251, "BONUS"],
  [371, "AIDEETOPTIONS"],
  [771, "COURSE"],
])
  split(french, 0, y, 500, 25, t, "head");
for (let [x, y, w, t] of [
  [120, 291, 23, "C"],
  [144, 291, 18, "L"],
  [217, 691, 25, "O"],
  [253, 691, 23, "X"],
  [104, 651, 28, "Q"],
  [236, 811, 24, "K"],
])
  fonts.head[t] = mask(french, x, y, w, 25);
for (let [i, t] of [
  [2, "HELP&OPTIONS"],
  [4, "CONTROLS"],
  [5, "SETTINGS"],
  [6, "CREDITS"],
  [7, "EXITGAME"],
  [8, "UNLOCKFULLGAME"],
])
  split("newMenu_1", 0, i * 40 + 5, 510, 29, t, "bold");
for (let [t, y] of Object.entries({
  "1 JOUEUR": 11,
  HISTOIRE: 71,
  "MODE VS": 211,
  BONUS: 251,
  "AIDE ET OPTIONS": 371,
  "COMMENT JOUER": 411,
  COMMANDES: 451,
  PARAMÈTRES: 491,
  CRÉDITS: 531,
  "QUITTER LE JEU": 651,
  "CHOIX DU": 691,
  NIVEAU: 731,
  COURSE: 771,
  "DE KART": 811,
  RÉSULTATS: 851,
  EMBLÈME: 891,
  TEST: 931,
  AUDIO: 971,
}))
  words[t] = trim(mask(french, 0, y - 7, 500, 33));
split("music_3", 0, 0, 256, 20, "AllShuffleUseSongs");
split("music_3", 0, 20, 256, 18, "EditmixGames");
split("music_3", 0, 40, 82, 20, "Choose");
split("skinmenu_23", 0, 425, 356, 18, "AllCostumesCancelColourClose");
split("skinmenu_23", 419, 443, 58, 18, "Back");
split("charpop_2", 28, 85, 85, 20, "Confirm");
split("charpop_2", 402, 29, 67, 22, "Select");
split("skinmenu_23", 184, 400, 159, 21, "BuynowEquip");
function resize({ a, w, h }, W, H) {
  let b = Buffer.alloc(W * H);
  for (let j = 0; j < H; j++)
    for (let i = 0; i < W; i++) {
      let t = 0,
        N = 4;
      for (let u = 0; u < N; u++)
        for (let v = 0; v < N; v++)
          t += a[Math.floor(((j + (u + 0.5) / N) * h) / H) * w + Math.floor(((i + (v + 0.5) / N) * w) / W)];
      b[j * W + i] = Math.round(t / N / N);
    }
  return { w: W, h: H, a: b };
}
function shape(t, style) {
  if (style === "btn") return prompt(t);
  if (style === "head" && words[t]) return words[t];
  let H = style === "reg" ? 28 : style === "btn" ? 20 : 25,
    L = 0,
    seq = [];
  for (let ch of t) {
    if (ch === " ") {
      L += Math.round(H * 0.4);
      continue;
    }
    let base = ch.normalize("NFD")[0];
    let g = fonts[style][base] || (style === "head" ? fonts.bold[base] : null);
    if (!g) {
      miss.add(style + " " + ch);
      g = fonts.reg[base];
    }
    if (!g) throw Error(ch);
    let w = Math.max(2, Math.round((g.w * H) / g.h));
    if (style === "btn" && g.h === 28) w = Math.round(w * 1.4);
    seq.push([L, resize(g, w, H), ch]);
    L += w + (style === "reg" ? 2 : style === "head" ? 3 : 2);
  }
  let a = Buffer.alloc(L * (H + 6));
  for (let [x, g, c] of seq) {
    for (let j = 0; j < H; j++) g.a.copy(a, (j + 6) * L + x, j * g.w, (j + 1) * g.w);
    if ("ëË".includes(c)) {
      let { y } = trim(g),
        mid = x + Math.floor(g.w / 2);
      for (let dy = 0; dy < 3; dy++)
        for (let dx of [-5, -4, -3, 2, 3, 4]) a[(y + dy + 1) * L + mid + dx] = 255;
    }
    if ("éèêÉÈÊÀàçùîôâÉ".includes(c)) {
      let { y, h } = trim(g),
        mid = x + Math.floor(g.w / 2);
      for (let i = 0; i < 4; i++)
        for (let j = 0; j < 3; j++) {
          let X = mid + ("èàùÈÀ".includes(c) ? i - 2 : 2 - i) + j - 1,
            Y = y + i;
          if (c === "ç") Y = y + h + 6 + i;
          if ("êÊîâô".includes(c)) {
            X = mid - 3 + i + j;
            Y = y + 3 - i;
            a[Y * L + mid + 3 - i - j] = 255;
          }
          a[Y * L + X] = 255;
        }
    }
  }
  return trim({ a, w: L, h: H + 6 });
}
const colors = {
  white: "ffffff",
  dark: "101832",
  gold: "ffdc24",
  ice: "bcdfff",
  cyan: "4de1ff",
  gray: "adbdd5",
  red: "ff7166",
  blue: "3166ff",
  orange: "ffa500",
};
function rgb(c) {
  return Buffer.from(colors[c] || c, "hex");
}
function put(
  k,
  x,
  y,
  w,
  h,
  t,
  style = "reg",
  color = "white",
  bg = "clear",
  border = 1,
  stroke = "070b1e",
) {
  let p = pages[k],
    d = (dest[k] ??= Buffer.from(src(k))),
    b = src(k),
    ink = rgb(color),
    edge = rgb(stroke);
  if (x < 0 || y < 0 || x + w > p.w || y + h > p.h || w <= 2 * border || h <= 2 * border)
    throw Error([k, x, y, w, h]);
  let raw = shape(t, style),
    ratio = ((w - 2 * border) * raw.h) / (h - 2 * border) / raw.w;
  const W = w - 2 * border,
    H = h - 2 * border;
  const maxScale = style === "btn" ? 1.03 : style === "reg" ? 1.14 : 1.18;
  const minScale = style === "btn" ? 0.71 : 0.72;
  let mw = Math.min(W, Math.round((W * maxScale) / ratio)),
    mh = Math.min(H, Math.max(Math.round(0.88 * H), Math.round((H * ratio) / minScale)));
  if (k === "live" || k.startsWith("ui_") || style === "board" || (style === "btn" && ratio < 1)) {
    mw = W;
    mh = H;
  }
  if (
    (k.startsWith("shop_") &&
      style === "reg" &&
      ["RÉTRO", "NOËL", "PILOTE", "COMBAT", "BASKETS RÉTRO"].includes(t)) ||
    t.endsWith(" DE NOËL")
  ) {
    const source = Buffer.from(raw.a);
    for (let j = 0; j < raw.h; j++)
      for (let i = 1; i < raw.w; i++) {
        let q = j * raw.w + i;
        raw.a[q] = Math.max(source[q], source[q - 1], h <= 16 && j ? source[q - raw.w] : 0);
      }
  }
  const small = resize(raw, mw, mh),
    m = { a: Buffer.alloc(W * H), w: W, h: H };
  let pad = Math.floor((W - mw) / 2);
  if (style === "btn" || k === "music_3") pad = 0;
  for (let line = 0; line < mh; line++)
    small.a.copy(m.a, (line + Math.floor((H - mh) / 2)) * W + pad, line * mw, (line + 1) * mw);
  for (let j = 0; j < h; j++)
    for (let i = 0; i < w; i++) {
      let q = at(k, x + i, y + j);
      if (bg === "clear") d.fill(0, q, q + 4);
      else {
        let l = at(k, x - 1, y + j),
          r = at(k, x + w, y + j),
          a = bg === "left" ? 0 : bg === "right" ? 1 : i / w;
        for (let c = 0; c < 4; c++) d[q + c] = Math.round(b[l + c] * (1 - a) + b[r + c] * a);
      }
      if (k === "shop_1" && t === "BLOQUÉ") d.set([57, 62, 84, 255], q);
      if (k === "shop_1" && t === "ACQUIS") d.set([22, 122, 53, 255], q);
      let val = 0,
        o = 0;
      for (let v = Math.max(0, j - 2 * border); v <= Math.min(m.h - 1, j); v++)
        for (let u = Math.max(0, i - 2 * border); u <= Math.min(m.w - 1, i); u++) {
          let amt = m.a[v * m.w + u] / 255;
          o = Math.max(amt, o);
          if (u === i - border && v === j - border) val = amt;
        }
      let alpha = o + ((1 - o) * d[q + 3]) / 255;
      if (alpha > 0)
        for (let c = 0; c < 3; c++)
          d[q + c] = Math.round((ink[c] * val + edge[c] * (o - val) + d[q + c] * (alpha - o)) / alpha);
      d[q + 3] = Math.round(alpha * 255);
    }
  log.push({ k, x, y, w, h, t, style, ratio, bg, border });
}
function badge(k, x, y, w, h, t) {
  const d = (dest[k] ??= Buffer.from(src(k)));
  let slope = 0.135;
  if (x === 18) {
    x = 20;
    y = 206;
    w = 36;
    h = 12;
  } else if (x === 415) {
    y = 132;
    h = 17;
  } else if (x === 964) {
    x = 970;
    y = 360;
    w = 37;
    h = 12;
  } else {
    y = 721;
    h = 30;
    slope = 0.13;
  }
  const r = w >= 80 ? 2 : 1,
    H = h,
    g = resize(shape(t, "head"), w - 2 * r, H - 2 * r);
  for (let i = 0; i < w; i++)
    for (let j = 0; j < h; j++) {
      let q = at(k, x + i, y + j + Math.round(i * slope)),
        v = j;
      if (v < 0 || v >= H) continue;
      let value = 0,
        stroke = 0;
      for (let b = Math.max(0, v - 2 * r); b <= Math.min(v, g.h - 1); b++)
        for (let c = Math.max(0, i - 2 * r); c <= Math.min(i, g.w - 1); c++) {
          let ink = g.a[b * g.w + c] / 255;
          stroke = Math.max(ink, stroke);
          if (b === v - r && c === i - r) value = ink;
        }
      for (let c = 0; c < 3; c++)
        d[q + c] = Math.round(
          255 * value + [20, 8, 13][c] * (stroke - value) + [201, 13, 21][c] * (1 - stroke),
        );
      d[q + 3] = 255;
    }
  log.push({ k, x, y, w, h, t, style: "badge" });
}
function group(k, style, rows) {
  for (let [x, y, w, h, t, c, b, e] of rows)
    if (t === "OFFERT") badge(k, x, y, w, h, t);
    else put(k, x, y, w, h, t, style, c, b, e);
}

const buttons = {};
function pick(k, y, chars, xs) {
  for (let [i, c] of [...chars].entries()) {
    let [x, w] = xs[i];
    buttons[c] = mask(k, x, y, w, 14);
  }
}
pick("music_3", 1, "AlShufeUs", [
  [1, 13],
  [15, 4],
  [32, 12],
  [46, 12],
  [59, 12],
  [72, 7],
  [93, 12],
  [113, 13],
  [127, 12],
]);
pick("music_3", 21, "EditmxGa", [
  [1, 12],
  [14, 12],
  [27, 3],
  [32, 6],
  [45, 17],
  [68, 13],
  [89, 12],
  [102, 12],
]);
pick("music_3", 41, "Co", [
  [1, 12],
  [28, 12],
]);
pick("cselui_20", 8, "M", [[100, 14]]);
pick("cselui_22", 8, "nr", [
  [158, 12],
  [184, 9],
]);
pick("cselui_22", 39, "Bck", [
  [32, 12],
  [58, 11],
  [70, 13],
]);
pick("skinmenu_23", 403, "q", [[298, 12]]);
function alter(c, s, w, fn) {
  let a = Buffer.alloc(w * 14),
    g = buttons[s];
  for (let y = 0; y < 14; y++)
    for (let x = 0; x < w; x++) a[y * w + x] = fn(x, y, (u = x, v = y) => g.a[v * g.w + u] || 0);
  buttons[c] = { a, w, h: 14 };
}
alter("V", "A", 13, (x, y, f) => (y < 6 ? f(x, 13 - Math.floor(y * 0.49)) : f(x, 13 - y)));
alter("R", "B", 12, (x, y, f) =>
  y < 9
    ? f()
    : x < 4
      ? f()
      : x >= 5 + Math.floor((y - 9) * 0.7) && x <= 9 + Math.floor((y - 9) * 0.7)
        ? 240
        : 0,
);
alter("P", "B", 12, (x, y, f) => (y < 9 || x < 4 ? f() : 0));
alter("F", "E", 12, (x, y, f) => (y < 10 || x < 4 ? f() : 0));
alter("T", "E", 12, (x, y, f) => (y < 3 ? 250 : x >= 4 && x < 8 ? 248 : 0));
alter("J", "U", 12, (x, y, f) => (x < 5 && y < 9 ? 0 : f(x + 1, y)));
alter("é", "e", 12, (x, y, f) => (y < 3 ? (x + y >= 6 && x + y <= 9 ? 245 : 0) : f()));
alter("É", "E", 12, (x, y, f) =>
  y < 2 ? (x + y >= 6 && x + y <= 9 ? 245 : 0) : f(x, Math.floor(((y - 2) * 14) / 12)),
);
alter("O", "C", 12, (x, y, f) => Math.max(f(), f(11 - x, y)));
alter("v", "V", 13, (x, y, f) => (y < 3 ? 0 : f(x, Math.floor(((y - 3) * 14) / 11))));
alter("p", "q", 12, (x, y, f) => f(11 - x, y));
function prompt(t) {
  let parts = [],
    w = 0;
  for (let c of t) {
    if (c === " ") {
      w += 5;
      continue;
    }
    let g = buttons[c];
    if (!g) throw Error("missing button " + c);
    parts.push([w, g]);
    w += g.w + 1;
  }
  w--;
  let a = Buffer.alloc(w * 14);
  for (let [x, g] of parts) for (let y = 0; y < 14; y++) g.a.copy(a, y * w + x, y * g.w, (y + 1) * g.w);
  return { a, w, h: 14 };
}
alter("g", "q", 12, (x, y, f) => (y >= 12 ? 240 : f()));
buttons.K = resize(fonts.head.K, 12, 14);
fonts.board = {};
for (let [y, h, chars, vals] of [
  [
    20,
    28,
    "SONICBARD",
    [
      [22, 24],
      [49, 28],
      [82, 26],
      [114, 8],
      [128, 26],
      [210, 25],
      [269, 29],
      [302, 26],
      [332, 25],
    ],
  ],
  [
    88,
    28,
    "HW",
    [
      [50, 26],
      [171, 38],
    ],
  ],
  [
    156,
    28,
    "MY",
    [
      [53, 30],
      [87, 28],
    ],
  ],
  [
    224,
    23,
    "ETL",
    [
      [51, 19],
      [72, 20],
      [119, 18],
    ],
  ],
  [
    287,
    28,
    "GU",
    [
      [22, 27],
      [55, 26],
    ],
  ],
]) {
  for (let [i, c] of [...chars].entries()) {
    let [x, w] = vals[i],
      g = mask("cselui_18", x, y, w, h);
    g.a = g.a.map((v) => Math.max(0, Math.min(255, 1.25 * (v - 45))));
    fonts.board[c] = g;
  }
}
fonts.board.P = {
  ...fonts.board.R,
  a: fonts.board.R.a.map((v, i) => (Math.floor(i / 26) > 15 && i % 26 > 8 ? 0 : v)),
};
fonts.head.W = mask("newMenu_1", 157, 125, 46, 29);
fonts.head.Y = mask("newMenu_1", 387, 125, 26, 29);
fonts.head["/"] = mask("newMenu_1", 245, 365, 18, 29);
alter("V", "A", 14, (x, y, f) =>
  Math.round(255 * Math.min(1, Math.max(0, 2.35 - Math.abs(Math.min(x, 13 - x) - (1.3 + y * 0.26))))),
);
buttons.g = resize(mask("music_3", 205, 1, 12, 18), 12, 14);

wipe("music_3", 0, 0, 256, 64);
for (let [name, lst] of Object.entries({
  cselui: [
    [105, 0],
    [107, 29],
    [108, 29],
    [109, 29],
    [181, 28],
    [182, 28],
    [183, 28],
  ],
  charpop: [
    [11, 29],
    [12, 28],
    [13, 28],
  ],
  music: [[3, 52]],
})) {
  for (let [id, off] of lst) {
    let [p, x, y, w, h] = reg[name][id];
    wipe(name + "_" + p, x + off, y, w - off, h);
  }
}

function menu(k, y, h, t, xa, xb, offset = 0, sh = false) {
  let g = trim(mask(k, xa, y, xb - xa, h, sh ? "alpha" : "white"));
  let x = xa + g.x + offset;
  wipe(k, xa, y, xb - xa, h);
  put(k, x, y + g.y, g.w, g.h, t, "head", sh ? "171922" : "white", "clear", 0);
}
for (let [n, t] of [
  [0, "1 JOUEUR"],
  [1, "MODE VS"],
  [2, "BONUS"],
]) {
  menu("newMenu_0", n * 84 + 12, 56, t, 0, 512);
  menu("newMenu_2", n * 84 + 12, 56, t, 0, 512, 0, true);
}
menu("newMenu_2", 350, 62, "JEU COMPLET", 0, 512, 0, true);
for (let [i, t] of [
  "BOUTIQUE",
  "MONDE CHAO",
  "AIDE ET OPTIONS",
  "COMMENT JOUER",
  "COMMANDES",
  "PARAMÈTRES",
  "CRÉDITS",
  "QUITTER LE JEU",
  "JEU COMPLET",
  "EMBLÈMES / SON",
].entries()) {
  for (let j of [0, 1]) {
    let x = j * 512;
    let g = trim(mask("newMenu_1", x, i * 40, 510, 40, j ? "alpha" : "white"));
    wipe("newMenu_1", x, i * 40, 510, 40);
    put(
      "newMenu_1",
      x + g.x - 2,
      i * 40 + g.y - 2,
      g.w + 4,
      g.h + 4,
      t,
      "head",
      j ? "171922" : "white",
      "clear",
      2,
    );
  }
}
for (let [y, t] of [
  [37, "HISTOIRE"],
  [111, "CHOIX DU"],
  [153, "NIVEAU"],
  [207, "COURSE"],
  [249, "DE KART"],
  [495, "COURSE"],
  [537, "CHAO"],
  [592, "CLASSEMENT"],
  [634, "MONDIAL"],
  [709, "DIDACTICIEL"],
  [785, "RÉSULTATS"],
  [827, "EMBLÈME"],
  [879, "TEST"],
  [921, "AUDIO"],
]) {
  for (let j of [0, 1]) menu("newMenu_10", y - 3, 36, t, j * 196, (j + 1) * 196, 0, !!j);
}
for (let [i, t] of [
  [16, "Reprendre"],
  [17, "Rejouer"],
  [19, "AIDE ET OPTIONS"],
  [20, "Quitter"],
]) {
  let k = "skinmenu_" + i,
    g = trim(mask(k, 0, 0, 256, 32, "alpha"));
  wipe(k, 0, 0, 256, 32);
  put(k, g.x, g.y, g.w, g.h, t, "reg", "white", "clear", 0);
}
group("skinmenu_23", "btn", [
  [184, 378, 140, 16, "Bonus inactifs"],
  [326, 378, 138, 16, "Bonus actifs"],
  [466, 378, 43, 16, "Achat"],
  [184, 402, 99, 16, "Acheter"],
  [284, 402, 59, 16, "Porter"],
  [2, 425, 138, 18, "Costumes"],
  [144, 425, 72, 18, "Annuler"],
  [220, 425, 74, 18, "Couleur"],
  [294, 425, 60, 18, "Fermer"],
  [394, 423, 84, 19, "Couleurs"],
  [419, 443, 54, 18, "Retour"],
]);
group("skinmenu_23", "head", [
  [26, 407, 114, 11, "CHOIX DU COSTUME", "cyan"],
  [394, 403, 66, 13, "ÉQUIPÉ", "80ffb2"],
  [15, 446, 58, 12, "ÉQUIPÉ", "white", "row"],
  [18, 209, 32, 13, "OFFERT", "white", "row"],
  [415, 134, 57, 19, "OFFERT", "white", "row"],
]);
group("charpop_2", "btn", [
  [403, 33, 65, 16, "Choix"],
  [29, 90, 84, 16, "Valider"],
  [144, 90, 53, 16, "Retour"],
]);
group("cselui_22", "btn", [
  [31, 9, 65, 16, "Choix"],
  [130, 7, 82, 16, "Valider"],
  [31, 38, 53, 16, "Retour"],
]);
group("cselui_20", "btn", [
  [99, 7, 59, 16, "Musique"],
  [32, 37, 75, 16, "Aléatoire"],
  [141, 37, 59, 16, "Fermer"],
]);
group("cselui_20", "head", [[2, 2, 40, 12, "MUSIQUE", "cyan"]]);
group("music_1", "btn", [[54, 10, 103, 26, "Musique"]]);
group("music_0", "reg", [[1, 3, 55, 18, "MUSIQUE"]]);
group("music_3", "btn", [
  [0, 0, 106, 16, "Tout mélanger"],
  [112, 0, 41, 16, "Jouer"],
  [164, 0, 67, 16, "Titres"],
  [0, 20, 82, 16, "Modifier"],
  [88, 20, 72, 16, "Jeux"],
  [0, 40, 80, 16, "Choisir"],
  [84, 40, 75, 16, "Aléatoire"],
]);
group("chaoext_0", "reg", [[2, 108, 75, 20, "Longévité"]]);
group("cselui_0", "head", [[289, 301, 200, 18, "CHOIX DU PERSONNAGE", "cyan"]]);

function wipe(k, x, y, w, h) {
  let b = (dest[k] ??= Buffer.from(src(k)));
  for (let j = y; j < y + h; j++) b.fill(0, at(k, x, j), at(k, x + w, j));
}
wipe("music_3", 164, 16, 67, 4);
wipe("skinmenu_23", 184, 394, 326, 5);
wipe("skinmenu_23", 184, 418, 158, 6);
wipe("skinmenu_23", 184, 424, 158, 1);
wipe("skinmenu_23", 394, 397, 73, 6);
wipe("skinmenu_23", 394, 416, 73, 7);
function items(name, dict, style = "reg", color = "white") {
  for (let [id, t] of Object.entries(dict)) {
    let [p, x, y, w, h] = reg[name][id],
      k = name + "_" + p,
      d = src(k);
    let a = Buffer.alloc(w * h);
    for (let j = 0; j < h; j++)
      for (let i = 0; i < w; i++) {
        let q = at(k, x + i, y + j);
        a[j * w + i] = Math.min(d[q + 3], Math.max(d[q], d[q + 1] * 0.71));
      }
    let g = trim({ a, w, h }),
      r = style === "head" ? 2 : 1;
    wipe(k, x, y, w, h);
    let W = Math.min(w, g.w + 2 * r),
      H = Math.min(h, g.h + 2 * r);
    let X = Math.max(0, Math.min(w - W, g.x - r)),
      Y = Math.max(0, Math.min(h - H, g.y - r));
    put(k, x + X, y + Y, W, H, t, style, color, "clear", r);
  }
}
// Preserve the paired small and large costume name slots.
for (let [id, name] of [
  [238, "SONIC"],
  [260, "SHADOW"],
  [276, "WALKER"],
  [288, "KNUCKLES"],
  [300, "WALKER"],
  [316, "ROUGE"],
]) {
  let [p, x, y, w, h] = reg.shop[id],
    k = "shop_" + p;
  wipe(k, x, y, w, 16);
  put(k, x + Math.floor((w - 39) / 2), y, 39, 15, "NOËL", "reg", "white", "clear", 1);
  items("shop", { [id + 1]: name + " DE NOËL" });
}
for (let [id, label] of [
  [218, "RÉTRO"],
  [234, "PILOTE"],
  [256, "PILOTE"],
  [284, "COMBAT"],
  [312, "COMBAT"],
]) {
  let [p, x, y, w, h] = reg.shop[id],
    k = "shop_" + p;
  wipe(k, x, y, w, h);
  put(k, x, y + 7, w, 16, label, "reg", "white", "clear", 1);
}
const conditions = [
  "Gagner le tournoi de karaté Chao expert",
  "Gagner une course Chao débutant",
  "Metal Harbor 3",
  "Gagner une course Joyau",
  "Gagner le tournoi de karaté Chao standard",
  "City Escape 3",
  "Green Forest 3",
  "Pyramid Cave 3",
  "Final Rush 3",
  "Vaincre tous les boss",
  "Final Chase 3",
  "Prison Lane 3",
  "Vaincre tous les boss Dark",
  "Condition inconnue",
  "Lost Colony 3",
  "Condition inconnue",
  "Condition inconnue",
  "Radical Highway 3",
  "Eternal Engine 4",
  "Wild Canyon 3",
  "Gagner la course de kart standard",
  "City Escape 2",
  "Green Forest 1",
  "Radical Highway 1",
  "White Jungle 1",
  "Prison Lane 2",
  "Mission Street 1",
  "Wild Canyon 2",
  "Pumpkin Hill 1",
  "Iron Gate 2",
  "Weapons Bed 1",
  "Dry Lagoon 2",
  "Security Hall 1",
  "Hidden Base 3",
  "Débloquer tous les costumes de Noël",
  "Vaincre tous les boss Hero",
  "Cannon's Core 5",
  "Sky Rail 5",
];
items(
  "shop",
  Object.fromEntries(conditions.map((s, i) => [440 + i, s.replace(/^(.+) ([1-5])$/, "$1 - Mission $2")])),
  "reg",
  "gold",
);
items("shop", { 7: "PERSONNAGES", 8: "NIVEAUX" }, "head");
items(
  "shop",
  {
    70: "Costume de Shadow",
    72: "Costume d'Eggman",
    73: "Costume de Knuckles",
    74: "Costume de Rouge",
    75: "Costume de Chaos",
    76: "Costume d'Amy",
    77: "Costume de Tikal",
    78: "Costume de Metal Sonic",
    80: "Niveau",
    69: "Costume de Sonic",
    71: "Costume de Tails",
    93: "Choisir un costume",
    97: "Un nouveau look pour chaque personnage via le menu Pause.",
    98: "Personnages en plus pour le choix du niveau.",
    99: "Nouveaux niveaux dans le menu Bonus.",
    103: "Rien pour le moment",
  },
  "reg",
  "ice",
);
items("shop", {
  95: "PERSONNAGES",
  96: "NIVEAUX",
  124: "Costumes de Sonic",
  125: "Costumes de Shadow",
  126: "Costumes de Tails",
  127: "Costumes d’Eggman".replace("’", "'"),
  128: "Costumes de Knuckles",
  129: "Costumes de Rouge",
  130: "nouvel objet",
  131: "nouvel objet",
  140: "Emblèmes ?",
  146: "EMBLÈMES INSUFFISANTS",
  147: "DÉJÀ ACHETÉ",
  148: "INDISPONIBLE",
  149: "ÉCHEC DE SAUVEGARDE",
  194: "PERSONNAGES",
  235: "PILOTE",
  257: "PILOTE",
  285: "COMBAT",
  313: "COMBAT",
  219: "BASKETS RÉTRO",
});
items(
  "shop",
  {
    101: "TOUS LES PERSONNAGES",
    102: "TOUS LES NIVEAUX",
    150: "ACHETÉ !",
    177: "FORME SUPER",
    189: "VOS COSTUMES",
    190: "VOS PERSONNAGES",
    191: "VOS NIVEAUX",
    196: "TERMINÉ !",
  },
  "reg",
  "gold",
);
items("shop", { 119: "INDISPONIBLE" }, "reg", "red");
group("shop_0", "head", [[164, 277, 288, 27, "FÉLICITATIONS", "white", "row", 2]]);
group("shop_0", "reg", [
  [78, 422, 458, 19, "Super Sonic et Super Shadow sont disponibles", "white", "row"],
  [163, 442, 296, 17, "pour les niveaux et les boss !", "white", "row"],
  [197, 467, 64, 18, "Appuie", "white", "row"],
  [308, 467, 101, 18, "pour continuer", "white", "row"],
  [137, 532, 234, 25, "Acheter cet article", "white", "row", 2],
]);
group("shop_0", "btn", [
  [59, 755, 66, 18, "Choix"],
  [219, 755, 54, 18, "Retour"],
  [376, 755, 101, 18, "Catégorie"],
]);
group("shop_1", "btn", [
  [723, 647, 83, 18, "Valider"],
  [882, 647, 75, 18, "Annuler"],
]);
group("shop_1", "reg", [
  [716, 498, 231, 17, "NOUVEAUTÉS EN BOUTIQUE", "white", "row"],
  [605, 915, 53, 13, "BLOQUÉ", "white", "row"],
  [673, 914, 53, 16, "ACQUIS", "white", "row"],
]);
group("shop_1", "head", [[604, 872, 288, 34, "BOUTIQUE"]]);
group("shop_2", "reg", [
  [891, 8, 104, 26, "ACQUIS", "white", "row"],
  [270, 613, 65, 33, "OUI", "white", "row", 2],
  [67, 642, 64, 28, "OUI", "gray", "row"],
  [478, 631, 50, 27, "NON", "gray", "row"],
  [706, 618, 50, 30, "NON", "white", "row", 2],
  [279, 745, 68, 23, "BOUGER"],
  [452, 999, 69, 19, "ACQUIS", "white", "row"],
]);
group("shop_2", "head", [
  [964, 361, 39, 12, "OFFERT", "white", "row", 1],
  [446, 727, 106, 30, "OFFERT", "white", "row", 2],
]);
group("shop_5", "reg", [
  [241, 66, 55, 18, "PLUS"],
  [306, 61, 42, 25, "pour"],
  [298, 201, 49, 20, "REQUIS", "red"],
  [90, 353, 74, 22, "NIVEAUX"],
  [90, 386, 68, 21, "ACQUIS", "ice"],
  [90, 418, 68, 21, "ACQUIS"],
  [164, 482, 54, 20, "PRIX", "ice"],
  [229, 482, 53, 20, "PLUS", "red"],
]);

items("shop", { 79: "Personnage" }, "reg", "ice");
group("bosssel_0", "head", [
  [92, 5, 296, 36, "CHOIX DU BOSS", "white", "row", 3],
  [905, 143, 86, 19, "SUPER OUI", "dark", "row", 0],
]);
group("bosssel_0", "reg", [
  [36, 66, 75, 22, "JOUER"],
  [187, 66, 63, 22, "RETOUR"],
  [346, 66, 77, 22, "HISTOIRE"],
  [498, 66, 65, 22, "MUSIQUE"],
  [846, 257, 91, 17, "SUPER NON", "white", "row"],
]);
group("bosssel_2", "btn", [
  [29, 13, 66, 17, "Choix"],
  [276, 13, 84, 17, "Valider"],
  [543, 13, 54, 17, "Retour"],
]);
group("bosssel_2", "reg", [
  [802, 9, 59, 22, "Histoire"],
  [912, 433, 98, 17, "RECORD", "ice"],
]);
group("bosssel_3", "reg", [
  [784, 127, 85, 19, "JOUER", "gold"],
  [934, 128, 66, 17, "CHANGER", "ice"],
  [886, 327, 108, 25, "BLOQUÉ", "gray"],
]);
group("bosssel_3", "head", [
  [301, 257, 61, 20, "FINALE", "ffe087", "row"],
  [555, 255, 83, 33, "FINALE", "white", "row", 2],
  [521, 315, 70, 24, "FINALE", "e0edff", "row"],
]);
group("extralevels_0", "head", [
  [92, 18, 332, 36, "NIVEAUX BONUS", "white", "row", 3],
  [128, 303, 333, 36, "NIVEAUX BONUS", "white", "row", 3],
]);
group("extralevels_0", "btn", [
  [29, 364, 66, 18, "Choix"],
  [179, 363, 84, 18, "Valider"],
  [349, 363, 54, 18, "Retour"],
]);
for (let y of [87, 131, 175, 219])
  group("extralevels_0", "reg", [
    [36, y, 84, 21, "CHOIX"],
    [197, y, 62, 21, "RETOUR"],
  ]);
for (let y of [87, 175]) group("extralevels_0", "reg", [[352, y, 238, 21, "CHANGER DE PERSONNAGE"]]);
group("extralevels_0", "reg", [
  [761, 28, 71, 17, "NIVEAUX", "ice", "row"],
  [664, 87, 65, 21, "MUSIQUE"],
  [336, 131, 65, 21, "MUSIQUE"],
  [36, 262, 43, 21, "OK"],
  [155, 262, 63, 21, "RETOUR"],
  [311, 262, 178, 21, "CHOIX PLANCHE"],
  [908, 79, 84, 19, "JOUER", "gold"],
  [975, 188, 40, 15, "RECORD", "ice"],
  [978, 213, 40, 11, "À VOUS", "dark", "row", 0],
  [448, 400, 84, 19, "JOUER", "gold"],
  [599, 400, 65, 17, "CHANGER", "ice"],
  [720, 400, 169, 18, "Type vitesse", "gray"],
  [915, 356, 99, 19, "RECORD", "ice"],
]);
items("extralevels", {
  34: "Aucun temps",
  53: "PLANCHE SONIC",
  54: "PLANCHE SHADOW",
  55: "PLANCHE AMY",
  56: "PLANCHE METAL SONIC",
  57: "PLANCHE GUN",
  89: "Son : planche Downtown Race",
  103: "Sonic the Hedgehog (1991) - Vitesse",
  107: "Sonic Adventure 2 (2001) - Course 2J",
  111: "Sonic Adventure 2 (2001) - Course 2J",
  9: "Prêt à jouer",
  22: "BIENTÔT DE NOUVEAUX NIVEAUX",
  90: "Son : métal sur le sol (planche du mode Histoire)",
  115: "City Escape à l'aube - par SkeeDeed",
  119: "Sky Rail au crépuscule - par SkeeDeed",
  123: "City Escape sous la neige - par Paintbrush",
  29: "En vente en boutique",
  87: "PLANCHE GUN",
});
items(
  "extralevels",
  {
    92: "Débloquez Sonic pour utiliser sa planche",
    93: "Jouer avec Shadow dans le mode Histoire",
    94: "Débloquez Amy pour utiliser sa planche",
    95: "Débloquez Metal Sonic pour utiliser sa planche",
  },
  "reg",
  "gold",
);
items("extralevels", { 83: "PLANCHE DE SONIC" }, "reg", "458dff");
items("extralevels", { 84: "PLANCHE DE SHADOW" }, "reg", "ff5454");
items("extralevels", { 85: "PLANCHE D'AMY", 73: "AMY" }, "reg", "ff7fbc");
items("extralevels", { 86: "PLANCHE DE METAL SONIC", 74: "METAL SONIC" }, "reg", "92afff");
items("extralevels", { 76: "BLOQUÉ" }, "reg", "gray");
items("extralevels", { 71: "SONIC" }, "reg", "429fff");
items("extralevels", { 72: "SHADOW" }, "reg", "red");
group("extralevels_1", "reg", [
  [496, 1, 288, 21, "Chaque personnage peut utiliser", "ice"],
  [496, 26, 326, 21, "toute planche. Choix mémorisé.", "ice"],
  [39, 270, 42, 14, "RANG", "gold", "row"],
  [157, 270, 73, 14, "RECORD", "gold", "row"],
  [40, 370, 75, 16, "JOUABLE", "cyan", "row"],
]);
group("extralevels_1", "head", [[509, 458, 320, 36, "CHOIX PLANCHE", "white", "row", 3]]);
group("extralevels_2", "reg", [[459, 106, 82, 23, "PLANCHE"]]);
group("extralevels_3", "reg", [[18, 153, 91, 22, "NIVEAUX", "ice", "row"]]);
group("cselui_18", "head", [
  [323, 271, 155, 19, "CHOIX PLANCHE", "cyan"],
  [392, 393, 45, 11, "PLANCHE", "cyan"],
  [274, 363, 40, 12, "À VOUS", "dark", "row", 0],
]);
group("cselui_18", "reg", [
  [5, 339, 226, 15, "PLANCHES POUR TOUS", "ice"],
  [27, 363, 231, 16, "= planche utilisée (choix mémorisé)", "gray"],
]);
group("cselui_18", "btn", [
  [388, 366, 64, 18, "Planche"],
  [41, 400, 38, 18, "OK", "white", "row"],
]);
for (let [i, n] of ["SONIC", "SHADOW", "AMY", "METAL SONIC", "GUN"].entries()) {
  let [p, x, y, w, h] = reg.cselui[85 + i],
    col = ["244ccd", "9a1b14", "cc2371", "b12c20", "616978"][i];
  wipe("cselui_18", x, y, w, h);
  put("cselui_18", x + 16, y + 13, w - 32, h - 26, "PLANCHE " + n, "board", "white", "clear", 4, col);
}

items("prize", {
  8: "Chaos Drive de nage",
  9: "Chaos Drive de vol",
  10: "Chaos Drive de course",
  11: "Chaos Drive de force",
  12: "Rings",
  17: "Total de Rings",
  160: "RÉCOMPENSE",
  161: "PRIX",
  162: "GAGNÉ !",
  255: "DÉBLOQUE",
  256: "Finir cette mission",
});
items("prize", { 13: "+100 Rings par manche gagnée" }, "reg", "gold");
items("prize", { 14: "Si votre Chao perd :" }, "reg", "ice");
items(
  "prize",
  {
    163: "COSTUME SPÉCIAL",
    164: "NOUVEAU PERSO",
    165: "NOUVEAU NIVEAU",
    166: "BOUTIQUE",
    244: "COSTUME STANDARD",
    475: "FINIR LA MISSION",
    476: "SI LE CHAO PERD",
    477: "TOTAL RINGS",
  },
  "head",
);
items("prize", { 474: "DÉBLOQUE" }, "head", "cyan");
items(
  "prize",
  { 460: "RÉCOMPENSE", 461: "RÉCOMPENSE", 462: "PRIX", 463: "GAGNÉ !", 464: "PRIX" },
  "reg",
  "fff2ad",
);
items("prize", { 179: "DÉBLOQUÉ PAR CETTE MISSION" }, "reg", "gold");
group("prize_0", "reg", [
  [20, 176, 70, 19, "PRIX", "orange", "row", 0],
  [299, 176, 71, 19, "PRIX", "blue", "row", 0],
  [354, 111, 122, 23, "GAGNÉ !", "orange", "row", 0],
  [15, 135, 122, 22, "GAGNÉ !", "blue", "row", 0],
]);
group("prize_2", "head", [
  [9, 264, 111, 12, "COSTUME SPÉCIAL", "white", "row"],
  [9, 292, 111, 12, "COSTUME SPÉCIAL", "white", "row"],
  [7, 320, 100, 13, "NOUVEAU PERSO", "white", "row"],
  [7, 404, 100, 13, "NOUVEAU PERSO", "white", "row"],
  [139, 292, 78, 13, "NIV. BONUS", "white", "row"],
  [142, 264, 78, 13, "NIV. BONUS", "white", "row"],
  [374, 3, 42, 14, "TITRE", "white", "row"],
  [370, 31, 43, 14, "TITRE", "white", "row"],
]);
group("prize_2", "reg", [
  [241, 217, 68, 22, "Musique", "gold"],
  [226, 259, 81, 20, "Titres"],
  [225, 287, 85, 22, "Thème"],
  [285, 341, 67, 21, "Titres"],
  [109, 432, 96, 22, "Thèmes"],
]);

for (let [i, text] of [
  [465, "DÉBLOQUE"],
  [466, "DÉBLOQUÉ"],
  [467, "BOUTIQUE"],
  [468, "BOUTIQUE"],
]) {
  let [p, x, y, w, h] = reg.prize[i];
  put("prize_2", x + 20, y, w - 22, h, text, "head", "cyan", "clear", 2);
}
group("music_2", "head", [
  [422, 439, 60, 15, "MON MIX", "white", "row", 2],
  [78, 474, 32, 14, "NON"],
  [18, 247, 32, 9, "NIVEAU", "gold", "row", 0],
  [13, 37, 18, 6, "NIVEAU", "gold", "row", 0],
  [11, 49, 23, 8, "MUSIQUE", "ice", "row", 0],
]);
function stamp(k, x, y, w, h, s, t) {
  const g = resize(shape(t, "head"), w, h),
    b = dest[k],
    d = src(k);
  for (let j = 0; j < h; j++)
    for (let i = 0; i < w; i++) {
      let q = at(k, x + i, y + j + Math.round(s * i)),
        v = g.a[j * w + i] / 255;
      for (let c = 0; c < 4; c++)
        b[q + c] = Math.round([255, 248, 245, 255][c] * (1 - v) + [247, 38, 51, 255][c] * v);
    }
  log.push({ k, x, y, w, h, t, style: "stamp" });
}
stamp("prize_2", 23, 80, 135, 25, 0.21, "RÉUSSI");

for (let [i, t] of [
  "PARTIE",
  "NOUVELLE PARTIE",
  "OK",
  "ANNULER",
  "EFFACER",
  "ATTENTION !",
  "LIMITE DU FICHIER",
  "ATTEINTE",
  "NIVEAU",
  "TEMPS",
].entries())
  if (t !== "ATTEINTE") words[t] = trim(mask("filesave_02_0", 0, 4 + 15 * i, 190, 10));
for (let [t, y] of [
  ["CLASSEMENTS", 291],
  ["SUCCÈS", 331],
  ["TÉLÉCHARGER LE CONTENU", 611],
])
  words[t] = trim(mask(french, 0, y - 7, 500, 33));
function copyText(k, from) {
  if (pages[k].w !== pages[from].w || pages[k].h !== pages[from].h) throw Error(k);
  dest[k] = Buffer.from(dest[from]);
  for (let row of log.filter((r) => r.k === from)) log.push({ ...row, k });
}
for (let j of [0, 2, 10]) copyText("altnewMenu_" + j, "newMenu_" + j);
for (let [i, t] of [
  "CLASSEMENTS",
  "SUCCÈS",
  "AIDE ET OPTIONS",
  "COMMENT JOUER",
  "COMMANDES",
  "PARAMÈTRES",
  "CRÉDITS",
  "QUITTER LE JEU",
  "JEU COMPLET",
  "TÉLÉCHARGER LE CONTENU",
].entries())
  for (let j of [0, 1]) menu("altnewMenu_1", i * 40, 40, t, j * 512, j * 512 + 510, 0, !!j);
for (let pre of ["altfileSelect", "altfileSelect_e", "gamefileSelect"]) {
  group(pre + "_6", "head", [
    [0, 39, 127, 12, "LIMITE DU FICHIER"],
    [0, 54, 64, 12, "ATTEINTE"],
  ]);
  group(pre + "_7", "head", [
    [0, 1, 65, 12, "ESPACE"],
    [69, 1, 43, 12, "PARTIE"],
    [33, 12, 79, 12, "ANNULER"],
    [0, 25, 93, 12, "NOUVELLE PARTIE"],
    [0, 37, 99, 12, "ESPACE INSUFFISANT"],
    [14, 49, 102, 12, "ATTENTION !"],
    [0, 61, 75, 12, "EFFACER"],
    [61, 74, 37, 12, "NIVEAU"],
    [61, 86, 37, 12, "TEMPS"],
  ]);
}
for (let k of ["altalphaTitle_e_0", "gamealphaTitle_0", "altpressstart_0"]) {
  const p = pages[k],
    q = pages.pressstartFIGS_1;
  let g = trim(mask("pressstartFIGS_1", 0, 0, q.w, q.h, "alpha")),
    old = trim(mask(k, 0, 0, p.w, p.h, "alpha"));
  let d = (dest[k] = Buffer.alloc(p.w * p.h * 4));
  for (let ch = 0; ch < 4; ch++) {
    let a = Buffer.alloc(g.w * g.h);
    for (let j = 0; j < g.h; j++)
      for (let i = 0; i < g.w; i++) a[j * g.w + i] = src(q.key)[at(q.key, g.x + i, g.y + j) + ch];
    let z = resize({ ...g, a }, old.w, old.h);
    for (let j = 0; j < old.h; j++)
      for (let i = 0; i < old.w; i++) d[at(k, old.x + i, old.y + j) + ch] = z.a[j * old.w + i];
  }
  log.push({ k, x: old.x, y: old.y, w: old.w, h: old.h, t: "Appuie sur START", style: "pressstartFIGS_1" });
}
for (let [id, t, c] of [
  [6, "EMBLÈMES", "gold"],
  [7, "RANG A", "ff78cb"],
  [8, "TITRES", "cyan"],
]) {
  let k = "altssbar_" + id,
    g = trim(mask(k, 0, 0, 64, 16, "alpha"));
  wipe(k, 0, 0, 64, 16);
  put(k, g.x, g.y, g.w, g.h, t, "head", c, "clear", 1);
}
put("altssbar_3", 5, 6, 22, 7, "RANG", "head", "dark", "row", 0);
wipe("altssbar_32", 0, 0, 256, 64);
group("altssbar_32", "head", [
  [63, 4, 130, 24, "TROUVE", "ff2528", "clear", 2],
  [10, 33, 236, 24, "L'ÉMERAUDE DU CHAOS", "ff2528", "clear", 2],
]);
group("altprize_0", "reg", [
  [1, 3, 295, 20, "+100 Rings par manche gagnée", "gold"],
  [309, 3, 175, 20, "Si votre Chao perd :", "ice"],
  [1, 34, 223, 25, "Chaos Drive de force"],
  [237, 34, 208, 25, "Chaos Drive de nage"],
  [1, 71, 193, 24, "Chaos Drive de course"],
  [205, 71, 182, 24, "Chaos Drive de vol"],
  [314, 106, 118, 26, "Total de Rings"],
  [15, 111, 122, 23, "GAGNÉ !", "orange", "row", 0],
  [170, 111, 122, 23, "GAGNÉ !", "blue", "row", 0],
  [331, 148, 72, 22, "PRIX", "orange", "row", 0],
  [19, 151, 72, 22, "PRIX", "blue", "row", 0],
]);

const zlib = require("zlib");
buttons.D = resize(fonts.head.D, 12, 14);
buttons.L = resize(fonts.head.L, 10, 14);
for (let name of ["firstboot", "gsui", "svui", "optscreen"]) {
  const f = "mods/ui/" + name + ".pak",
    d = asset(f);
  for (let j = 16; j < 16 + 32 * d[8]; j += 32) {
    let k = "ui_" + d.toString("ascii", j, d.indexOf(0, j)),
      w = d.readUInt16LE(j + 16),
      h = d.readUInt16LE(j + 18),
      l = d.readUInt32LE(j + 28);
    if (!w || l !== w * h * 4) continue;
    pages[k] = { key: k, f, w, h, l, off: d.readUInt32LE(j + 24), m: 1, mask: 255, fmt: "" };
  }
}
for (let [n, t] of Object.entries({
  back: "Retour",
  exit: "Sauver et sortir",
  start: "Démarrer",
  change: "Modifier",
  defaults: "Par défaut",
  select: "Choix",
})) {
  let k = "ui_pr_" + n,
    w = pages[k].w,
    x = n === "start" ? 60 : 30;
  wipe(k, x, 0, w - x, 34);
  put(k, x + 1, 9, w - x - 1, 16, t, "btn");
}
for (let [k, t] of [
  ["ui_gsbig", "PARAMÈTRES"],
  ["ui_gstitle", "PARAMÈTRES"],
  ["ui_selver", "VERSION DU JEU"],
]) {
  let { w, h } = pages[k];
  put(k, 0, 0, w, h, t, "head", "white", "clear", Math.floor(h / 10));
}
group("ui_gs_base", "head", [
  [27, 15, 330, 40, "PARAMÈTRES", "white", "row", 3],
  [721, 18, 95, 15, "VERSION DU JEU", "cyan", "row", 2],
]);
group("ui_card_settings", "head", [[74, 189, 304, 35, "PARAMÈTRES", "white", "row", 3]]);
group("ui_small_settings", "head", [[44, 112, 182, 23, "PARAMÈTRES", "939499", "row", 2]]);
group("ui_sv_base", "head", [[27, 11, 339, 39, "VERSION DU JEU", "white", "row", 3]]);
group("ui_sv_recommend", "head", [[6, 3, 126, 18, "RECOMMANDÉ", "white", "row", 2]]);
group("ui_kick_version", "head", [[22, 0, 135, 16, "CHOIX DE LA VERSION", "cyan"]]);
group("ui_kick_inmenu", "head", [[22, 0, 95, 16, "DANS CE MENU", "cyan"]]);
group("ui_tag_changed", "head", [[4, 1, 66, 15, "MODIFIÉ", "white", "row", 2]]);
const png = fs.readFileSync(process.argv[3]),
  raw = zlib.inflateSync(png.subarray(1089));
const pal = Array.from({ length: 256 }, (_, i) => [...png.subarray(41 + 3 * i, 44 + 3 * i), png[821 + i]]);
const live = (cache.live = Buffer.alloc(360 * 210 * 4));
for (let i = 0; i < 360 * 210; i++) live.set(pal[raw[i + 1 + Math.floor(i / 360)]], i * 4);
pages.live = { w: 360, h: 210 };
put("live", 40, 92, 280, 26, "PARAMÈTRES", "head", "white", "row", 2);
for (let j = 92; j < 118; j++)
  for (let x = 40; x < 320; x++) {
    let p = (j * 360 + x) * 4,
      min = 1e9;
    pal.forEach((v, i) => {
      let score = v.reduce((acc, c, k) => acc + (c - dest.live[p + k]) ** 2, 0);
      if (score < min) {
        min = score;
        raw[361 * j + 1 + x] = i;
      }
    });
  }
let cp = zlib.deflateSync(raw),
  out = Buffer.concat([png.subarray(0, 1089), cp, Buffer.alloc(4), png.subarray(-12)]);
out.writeUInt32BE(cp.length, 1081);
out.writeUInt32BE(zlib.crc32(out.subarray(1085, -16)), out.length - 16);
fs.writeFileSync(output + "live2.png", out);
delete dest.live;

const assert = require("assert"),
  crypto = require("crypto"),
  hash = (b) => crypto.createHash("sha256").update(b).digest("hex");
async function save() {
  fs.mkdirSync(stash, { recursive: true });
  const files = {},
    manifest = [];
  for (let [k, d] of Object.entries(dest)) {
    let p = pages[k],
      { w, h, off, fmt, m, f, mask } = p;
    const file = (files[f] ??= asset(f));
    let before = src(k),
      after = d,
      editCount = 0;
    for (let j = 0; j < Math.max(1, m); j++) {
      if (j) {
        let opts = { raw: { width: p.w, height: p.h, channels: 4 } };
        before = await sharp(src(k), opts).resize(w, h, { fit: "fill" }).raw().toBuffer();
        after = await sharp(d, opts).resize(w, h, { fit: "fill" }).raw().toBuffer();
      }
      let l = 0;
      if (!fmt) {
        let bits = Buffer.from(after);
        if (mask === 16711680)
          for (let i = 0; i < bits.length; i += 4) {
            let tmp = bits[i];
            bits[i] = bits[i + 2];
            bits[i + 2] = tmp;
          }
        bits.copy(file, off);
        l = bits.length;
      } else {
        assert(fmt === "DXT5");
        const chunks = [];
        for (let y = 0; y < h; y += 4)
          for (let x = 0; x < w; x += 4) {
            let changed = false;
            for (let iy = y; iy < Math.min(y + 4, h) && !changed; iy++)
              for (let ix = x; ix < Math.min(w, x + 4); ix++) {
                let q = (ix + iy * w) * 4;
                if (before.readUInt32LE(q) !== after.readUInt32LE(q)) {
                  changed = true;
                  break;
                }
              }
            if (changed) chunks.push([x, y, l]);
            l += 16;
          }
        if (chunks.length) {
          let block = Buffer.alloc(chunks.length * 64);
          for (let [i, [x, y]] of chunks.entries())
            for (let t = 0; t < 16; t++) {
              let u = Math.min(w - 1, x + (t % 4)),
                v = Math.min(h - 1, y + (t >> 2));
              block.writeUInt32LE(after.readUInt32LE((u + v * w) * 4), 64 * i + t * 4);
            }
          let packed = Buffer.from(
            dxt.compress(
              Uint8Array.from(block),
              4,
              4 * chunks.length,
              dxt.flags.DXT5 | dxt.flags.ColourClusterFit | dxt.flags.WeightColourByAlpha,
            ),
          );
          assert.equal(packed.length, chunks.length * 16);
          chunks.forEach(([x, y, l], i) => packed.copy(file, off + l, i * 16, i * 16 + 16));
          editCount += chunks.length;
        }
      }
      off += l;
      let next = file.indexOf("DDS ", p.off);
      assert(off <= (next < 0 ? file.length : next), k + " overflow " + off + " " + next);
      w = Math.max(1, w >> 1);
      h = Math.max(1, h >> 1);
    }
    let verify = decode(p, file);
    if (!fmt) assert(verify.equals(d));
    await read(p, verify)
      .png()
      .toFile(stash + k + ".png");
  }
  for (let [f, b] of Object.entries(files)) {
    let target = output + "refined/" + f;
    fs.mkdirSync(path.dirname(target), { recursive: true });
    let orig = asset(f);
    assert.equal(orig.length, b.length);
    const spans = Object.values(pages)
      .filter((p) => p.f === f && dest[p.key])
      .sort((a, b) => a.off - b.off);
    let pos = 0;
    for (let p of spans) {
      assert(orig.subarray(pos, p.off).equals(b.subarray(pos, p.off)));
      let w = p.w,
        h = p.h;
      pos = p.off;
      for (let j = 0; j < Math.max(1, p.m); j++) {
        pos += p.fmt ? Math.ceil(w / 4) * Math.ceil(h / 4) * 16 : w * h * 4;
        w = Math.max(1, w >> 1);
        h = Math.max(1, h >> 1);
      }
    }
    assert(orig.subarray(pos).equals(b.subarray(pos)));
    fs.writeFileSync(target, b);
    manifest.push({
      f,
      original: expected[f],
      translated: hash(b),
      size: b.length,
      pages: spans.map((p) => p.key),
    });
  }
  fs.writeFileSync(output + "review.json", JSON.stringify({ manifest, log }, null, 2));
  console.log(
    manifest.length,
    "packs,",
    Object.keys(dest).length,
    "pages,",
    log.length,
    "labels. Regular atlas fallback:",
    [...miss],
  );
}
save();
