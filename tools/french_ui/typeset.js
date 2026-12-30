const fs = require("fs");
module.exports = function typeset(root) {
  const blocks = {},
    packs = {};
  for (let name of ["firstboot", "gsui", "svui", "optscreen"]) {
    const d = (packs[name] = fs.readFileSync(root + name + ".pak"));
    for (let i = 16; i < 16 + d[8] * 32; i += 32) {
      const n = d.toString("ascii", i, d.indexOf(0, i)),
        w = d.readUInt16LE(i + 16),
        h = d.readUInt16LE(i + 18),
        o = d.readUInt32LE(i + 24);
      blocks[n] = { w, h, b: d.subarray(o, o + d.readUInt32LE(i + 28)) };
    }
  }
  function runs({ w, h, b }, slant = 0, min = 0) {
    let arr = [],
      prev = false;
    for (let x = min; x < w; x++) {
      let ok = false;
      for (let y = 0; y < h; y++) {
        let p = (y * w + x + Math.round((h / 2 - y) * slant)) * 4;
        if (b[p] > 175 && b[p + 1] > 175 && b[p + 3] > 150) {
          ok = true;
          break;
        }
      }
      if (ok && !prev) arr.push([x, x]);
      if (ok) arr.at(-1)[1] = x;
      prev = ok;
    }
    return arr;
  }
  const glyphs = { plate: {}, title: {}, button: {} },
    changed = {};
  function register(kind, n, text, min = 0) {
    let sl = kind === "plate" ? 0.225 : 0,
      src = blocks[n],
      r = runs(src, sl, min);
    if (r.length !== text.length) throw Error(n + " " + r.length + " " + text);
    for (let i = 0; i < text.length; i++) {
      let [a, b] = r[i],
        w = b - a + 1,
        h = src.h;
      let data = Buffer.alloc(w * h);
      for (let y = 0; y < h; y++)
        for (let x = 0; x < w; x++) {
          let p = (y * src.w + x + a + Math.round((h / 2 - y) * sl)) * 4;
          data[y * w + x] =
            (Math.max(0, Math.min(255, (Math.min(...src.b.subarray(p, p + 3)) - 55) * 1.275)) *
              src.b[p + 3]) /
            255;
        }
      glyphs[kind][text[i]] ??= { w, h, data };
    }
  }
  let labels = [
    "GRAPHICS",
    "GAMEPLAY",
    "INTERFACE",
    "ENHANCEMENTS",
    "AUDIO",
    "CHAOWORLD",
    "EASYCODES",
    "CHAOEXTRAS",
    "HOMINGRETICLE",
    "SOMERSAULTCOLOUR",
    "TESTCHEATS",
    "CREDITS",
    "ANCIENTLIGHTCOLOUR",
  ];
  const plate = (i) => "plate_" + String(i + 1).padStart(2, "0");
  labels.forEach((l, i) => register("plate", plate(i), l));
  register("plate", "plate_version", "GAMEVERSION");
  register("plate", "plate_restore", "RESTOREDEFAULTS");
  register("title", "selver", "SELECTVERSION");
  register("title", "gstitle", "GAMESETTINGS");
  for (let [n, t] of Object.entries({
    back: "Back",
    change: "Change",
    defaults: "Defaults",
    exit: "SaveandExit",
    select: "Select",
    start: "StartGame",
  }))
    register("button", "pr_" + n, t, n === "start" ? 60 : 30);
  function render(n, kind, text, x, y, w, h, bg = "clear", ink = [255, 255, 255], border = 2) {
    const dst = blocks[n],
      g = glyphs[kind],
      sl = kind === "plate" ? 0.225 : 0;
    if (x < 0 || y < 0 || x + w > dst.w || y + h > dst.h) throw Error(n);
    let seq = [],
      len = 0,
      space = kind === "button" ? 6 : 12;
    for (let ch of text) {
      if (ch === " ") {
        len += space;
        continue;
      }
      let gl = g[ch];
      if (!gl) throw Error(ch + " in " + text);
      seq.push([len, gl]);
      len += gl.w + (kind === "button" ? 2 : 4);
    }
    len -= kind === "button" ? 2 : 4;
    let pad = border + 1,
      margin = Math.ceil((h * sl) / 2) + pad,
      scale = (w - 2 * margin) / len;
    if (kind === "plate") scale = Math.min(scale, 1.16);
    const buf = Buffer.alloc(w * h);
    for (let j = 0; j < h; j++)
      for (let i = 0; i < w; i++) {
        let xx = (i - (w - len * scale) / 2 - Math.round((h / 2 - j) * sl)) / scale;
        for (let [a, gl] of seq) {
          let u = Math.floor(xx - a),
            v = Math.floor((j * gl.h) / h);
          if (u >= 0 && u < gl.w) {
            buf[j * w + i] = gl.data[v * gl.w + u];
            break;
          }
        }
      }
    for (let j = 0; j < h; j++)
      for (let i = 0; i < w; i++) {
        let p = ((j + y) * dst.w + x + i) * 4;
        if (bg === "clear") dst.b.fill(0, p, p + 4);
        else if (n === "confirm") {
          let q = ((j + y) * dst.w + x + w) * 4,
            r = ((j + y) * dst.w + x - 1) * 4;
          for (let k = 0; k < 4; k++)
            dst.b[p + k] = Math.round(dst.b[r + k] * (1 - i / w) + (dst.b[q + k] * i) / w);
        } else if (bg === "row")
          dst.b.copy(dst.b, p, ((y + j) * dst.w + x - 1) * 4, ((y + j) * dst.w + x - 1) * 4 + 4);
        else if (bg === "plate") dst.b.copy(dst.b, p, j * dst.w * 4, j * dst.w * 4 + 4);
        let a = buf[j * w + i] / 255,
          outline = 0;
        for (let v = -border; v <= border; v++)
          for (let u = -border; u <= border; u++)
            if (i + u >= 0 && i + u < w && j + v >= 0 && j + v < h)
              outline = Math.max(outline, buf[(j + v) * w + i + u] / 255);
        let col = kind === "plate" ? [20, 36, 98] : [5, 6, 14];
        if (outline > 0) {
          for (let k = 0; k < 3; k++)
            dst.b[p + k] = Math.round(ink[k] * a + col[k] * (outline - a) + dst.b[p + k] * (1 - outline));
          dst.b[p + 3] = Math.max(dst.b[p + 3], Math.round(outline * 255));
        }
      }
    changed[n] = changed[n] ? changed[n] + " / " + text : text;
  }
  for (let c of "UDFH") {
    const src = glyphs.plate[c] || glyphs.plate["I"];
    let w = 27,
      h = 38,
      data = Buffer.alloc(w * h);
    for (let y = 4; y < 34; y++)
      for (let x = 0; x < w; x++) {
        let j = Math.floor(((y - 4) * 26) / 30) + 11,
          i = Math.floor((x * src.w) / w);
        data[y * w + x] = src.data[j * src.w + i];
      }
    glyphs.title[c] = { w, h, data };
  }
  let { w: ow, h: oh, data: od } = glyphs.button.c;
  glyphs.button.o = {
    w: ow,
    h: oh,
    data: Buffer.from(od.map((p, i) => Math.max(p, od[i + ow - 1 - 2 * (i % ow)]))),
  };
  for (let [i, t] of [
    "IMAGE",
    "ACTIONS",
    "",
    "EXTRAS",
    "",
    "MONDE CHAO",
    "AIDES",
    "PLUS CHAO",
    "VISEUR",
    "FEU DE ROULADE",
    "TESTS",
    "",
    "LUMIERE ANCIENNE",
    "VERSION",
    "REINITIALISER",
  ].entries()) {
    if (!t) continue;
    let n = i === 13 ? "plate_version" : i === 14 ? "plate_restore" : plate(i);
    let d = blocks[n];
    render(n, "plate", t, 0, 0, d.w, d.h, "plate");
  }
  for (let [n, t] of Object.entries({
    selver: "VERSION",
    gsbig: "REGLAGES",
    gstitle: "REGLAGES",
    pr_back: "Sortie",
    pr_exit: "Sauver et sortir",
    pr_select: "Choix",
    pr_start: "En avant",
    pr_change: "Changer",
    pr_defaults: "Base",
    w_no: "NON",
    w_yes: "OUI",
  })) {
    let d = blocks[n],
      button = n.startsWith("pr_"),
      off = button ? (n === "pr_start" ? 60 : 30) : 0;
    render(n, button ? "button" : "title", t, off, 0, d.w - off, d.h, "clear", undefined, button ? 1 : 2);
  }

  render("sv_base", "title", "VERSION", 28, 12, 337, 37, "row");
  render("gs_base", "title", "REGLAGES", 28, 16, 328, 38, "row");
  render("gs_base", "title", "VERSION", 722, 19, 91, 13, "row", [86, 221, 255], 1);
  render("card_settings", "title", "REGLAGES", 75, 190, 302, 33, "row");
  render("small_settings", "title", "REGLAGES", 45, 113, 180, 21, "row", [150, 150, 160], 1);
  render("confirm", "plate", "REINITIALISER", 14, 10, 385, 40, "row");
  render("sv_recommend", "title", "CONSEILLE", 7, 4, 124, 16, "row", undefined, 1);
  render("kick_version", "title", "VERSION", 22, 0, 135, 16, "clear", [83, 222, 255], 1);
  render("kick_inmenu", "title", "CE MENU", 22, 0, 95, 16, "clear", [83, 222, 255], 1);
  render("tag_changed", "title", "MODIFIE", 4, 1, 66, 15, "row", undefined, 1);
  render("tag_inuse", "title", "EN COURS", 7, 2, 70, 14, "row", undefined, 1);
  render("pill_on", "title", "OUI", 10, 3, 32, 16, "row", undefined, 1);
  render("pill_off", "title", "NON", 8, 3, 36, 16, "row", [195, 205, 221], 1);
  return packs;
};
