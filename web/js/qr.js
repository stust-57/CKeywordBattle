/* 純 JavaScript ISO/IEC 18004 QR Code 編碼器（ECC-L, v1..v6）+ 加入連結解析 */
window.CKB = window.CKB || {};

CKB.QR = (function () {
  const VERSIONS = [
    { version: 1, size: 21, dataCW: 19, eccPerBlock: 7, blocks: 1, align: [] },
    { version: 2, size: 25, dataCW: 34, eccPerBlock: 10, blocks: 1, align: [6, 18] },
    { version: 3, size: 29, dataCW: 55, eccPerBlock: 15, blocks: 1, align: [6, 22] },
    { version: 4, size: 33, dataCW: 80, eccPerBlock: 20, blocks: 1, align: [6, 26] },
    { version: 5, size: 37, dataCW: 108, eccPerBlock: 26, blocks: 1, align: [6, 30] },
    { version: 6, size: 41, dataCW: 136, eccPerBlock: 18, blocks: 2, align: [6, 34] },
    { version: 7, size: 45, dataCW: 156, eccPerBlock: 20, blocks: 2, align: [6, 22, 38] },
    { version: 8, size: 49, dataCW: 194, eccPerBlock: 24, blocks: 2, align: [6, 24, 42] },
    { version: 9, size: 53, dataCW: 232, eccPerBlock: 30, blocks: 2, align: [6, 26, 46] }
  ];

  function gfMul(x, y) {
    let z = 0;
    for (let i = 7; i >= 0; i--) {
      z = ((z << 1) ^ ((z >> 7) * 0x11d)) & 0xff;
      z ^= ((y >> i) & 1) * x;
    }
    return z;
  }

  function rsGen(deg) {
    const out = new Uint8Array(deg);
    out[deg - 1] = 1;
    let root = 1;
    for (let i = 0; i < deg; i++) {
      for (let j = 0; j < deg; j++) {
        out[j] = gfMul(out[j], root);
        if (j + 1 < deg) out[j] ^= out[j + 1];
      }
      root = gfMul(root, 2);
    }
    return out;
  }

  function rsRem(data, gen) {
    const deg = gen.length;
    const out = new Uint8Array(deg);
    for (let i = 0; i < data.length; i++) {
      const f = data[i] ^ out[0];
      out.copyWithin(0, 1);
      out[deg - 1] = 0;
      for (let j = 0; j < deg; j++) out[j] ^= gfMul(gen[j], f);
    }
    return out;
  }

  function encode(text) {
    const bytes = new TextEncoder().encode(text || "");
    if (bytes.length === 0) return null;
    const vs = VERSIONS.find((v) => bytes.length + 2 <= v.dataCW);
    if (!vs) return null;

    const data = new Uint8Array(vs.dataCW);
    let bitLen = 0;
    const pushBits = (val, n) => {
      for (let i = n - 1; i >= 0; i--) {
        if ((val >> i) & 1) data[bitLen >> 3] |= 1 << (7 - (bitLen & 7));
        bitLen++;
      }
    };
    pushBits(0x4, 4);
    pushBits(bytes.length, 8);
    bytes.forEach((b) => pushBits(b, 8));
    pushBits(0, Math.min(4, vs.dataCW * 8 - bitLen));
    while (bitLen & 7) pushBits(0, 1);
    for (let pad = 0xec; bitLen < vs.dataCW * 8; pad = pad === 0xec ? 0x11 : 0xec)
      pushBits(pad, 8);

    const gen = rsGen(vs.eccPerBlock);
    const bLen = vs.dataCW / vs.blocks;
    const eccBlocks = [];
    for (let b = 0; b < vs.blocks; b++)
      eccBlocks.push(rsRem(data.subarray(b * bLen, (b + 1) * bLen), gen));

    const stream = [];
    for (let i = 0; i < bLen; i++)
      for (let b = 0; b < vs.blocks; b++) stream.push(data[b * bLen + i]);
    for (let i = 0; i < vs.eccPerBlock; i++)
      for (let b = 0; b < vs.blocks; b++) stream.push(eccBlocks[b][i]);

    const sz = vs.size;
    const base = new Uint8Array(sz * sz);
    const isFn = new Uint8Array(sz * sz);
    const set = (m, x, y, dark, fn) => {
      if (x < 0 || y < 0 || x >= sz || y >= sz) return;
      m[y * sz + x] = dark ? 1 : 0;
      if (fn) isFn[y * sz + x] = 1;
    };

    for (let i = 0; i < sz; i++) {
      set(base, 6, i, i % 2 === 0, true);
      set(base, i, 6, i % 2 === 0, true);
    }
    const drawFinder = (cx, cy) => {
      for (let dy = -4; dy <= 4; dy++)
        for (let dx = -4; dx <= 4; dx++) {
          const d = Math.max(Math.abs(dx), Math.abs(dy));
          set(base, cx + dx, cy + dy, d !== 2 && d !== 4, true);
        }
    };
    drawFinder(3, 3);
    drawFinder(sz - 4, 3);
    drawFinder(3, sz - 4);
    for (const ay of vs.align) {
      for (const ax of vs.align) {
        if ((ax <= 8 && ay <= 8) || (ax <= 8 && ay >= sz - 8) || (ax >= sz - 8 && ay <= 8)) continue;
        for (let dy = -2; dy <= 2; dy++)
          for (let dx = -2; dx <= 2; dx++) {
            const d = Math.max(Math.abs(dx), Math.abs(dy));
            set(base, ax + dx, ay + dy, d !== 1, true);
          }
      }
    }
    if (vs.version >= 7) {
      let rem = vs.version;
      for (let i = 0; i < 12; i++) rem = (rem << 1) ^ (((rem >> 11) & 1) * 0x1f25);
      const vbits = (vs.version << 12) | rem;
      for (let i = 0; i < 18; i++) {
        const bit = ((vbits >> i) & 1) !== 0;
        const a = sz - 11 + (i % 3);
        const b = Math.floor(i / 3);
        set(base, a, b, bit, true);
        set(base, b, a, bit, true);
      }
    }
    set(base, 8, sz - 8, true, true);
    for (let i = 0; i <= 5; i++) { set(base, 8, i, false, true); set(base, i, 8, false, true); }
    set(base, 8, 7, false, true); set(base, 8, 8, false, true); set(base, 7, 8, false, true);
    for (let i = 0; i < 8; i++) set(base, sz - 1 - i, 8, false, true);
    for (let i = 0; i < 7; i++) set(base, 8, sz - 7 + i, false, true);

    let bitIdx = 0;
    const totalBits = stream.length * 8;
    for (let right = sz - 1; right >= 1; right -= 2) {
      if (right === 6) right = 5;
      for (let vert = 0; vert < sz; vert++) {
        for (let j = 0; j < 2; j++) {
          const x = right - j;
          const y = ((right + 1) & 2) === 0 ? sz - 1 - vert : vert;
          if (!isFn[y * sz + x] && bitIdx < totalBits) {
            set(base, x, y, ((stream[bitIdx >> 3] >> (7 - (bitIdx & 7))) & 1) !== 0, false);
            bitIdx++;
          }
        }
      }
    }

    const maskFn = (mask, x, y) => {
      switch (mask) {
        case 0: return (x + y) % 2 === 0;
        case 1: return y % 2 === 0;
        case 2: return x % 3 === 0;
        case 3: return (x + y) % 3 === 0;
        case 4: return (Math.floor(x / 3) + Math.floor(y / 2)) % 2 === 0;
        case 5: return ((x * y) % 2 + (x * y) % 3) === 0;
        case 6: return ((x * y) % 2 + (x * y) % 3) % 2 === 0;
        default: return ((x + y) % 2 + (x * y) % 3) % 2 === 0;
      }
    };

    const drawFormat = (m, mask) => {
      const d = (1 << 3) | mask;
      let rem = d;
      for (let i = 0; i < 10; i++) rem = (rem << 1) ^ (((rem >> 9) & 1) * 0x537);
      const bits = ((d << 10) | rem) ^ 0x5412;
      for (let i = 0; i <= 5; i++) set(m, 8, i, ((bits >> i) & 1) !== 0, false);
      set(m, 8, 7, ((bits >> 6) & 1) !== 0, false);
      set(m, 8, 8, ((bits >> 7) & 1) !== 0, false);
      set(m, 7, 8, ((bits >> 8) & 1) !== 0, false);
      for (let i = 9; i < 15; i++) set(m, 14 - i, 8, ((bits >> i) & 1) !== 0, false);
      for (let i = 0; i < 8; i++) set(m, sz - 1 - i, 8, ((bits >> i) & 1) !== 0, false);
      for (let i = 8; i < 15; i++) set(m, 8, sz - 15 + i, ((bits >> i) & 1) !== 0, false);
      set(m, 8, sz - 8, true, false);
    };

    const score = (m) => {
      let pen = 0, dark = 0;
      for (let y = 0; y < sz; y++) {
        let run = 1;
        for (let x = 0; x < sz; x++) {
          dark += m[y * sz + x];
          if (x > 0) {
            if (m[y * sz + x] === m[y * sz + x - 1]) {
              run++; if (run === 5) pen += 3; else if (run > 5) pen++;
            } else run = 1;
          }
        }
      }
      for (let x = 0; x < sz; x++) {
        let run = 1;
        for (let y = 1; y < sz; y++) {
          if (m[y * sz + x] === m[(y - 1) * sz + x]) {
            run++; if (run === 5) pen += 3; else if (run > 5) pen++;
          } else run = 1;
        }
      }
      for (let y = 0; y < sz - 1; y++)
        for (let x = 0; x < sz - 1; x++) {
          const c = m[y * sz + x];
          if (c === m[y * sz + x + 1] && c === m[(y + 1) * sz + x] && c === m[(y + 1) * sz + x + 1]) pen += 3;
        }
      pen += Math.floor(Math.abs(dark * 20 - sz * sz * 10) / (sz * sz)) * 10;
      return pen;
    };

    let best = null, bestPen = Infinity;
    for (let mask = 0; mask < 8; mask++) {
      const m = base.slice();
      for (let y = 0; y < sz; y++)
        for (let x = 0; x < sz; x++)
          if (!isFn[y * sz + x] && maskFn(mask, x, y)) m[y * sz + x] ^= 1;
      drawFormat(m, mask);
      const p = score(m);
      if (p < bestPen) { bestPen = p; best = m; }
    }
    return { version: vs.version, size: sz, modules: best };
  }

  function renderCanvas(canvas, text, boxPx) {
    if (!canvas || typeof canvas.getContext !== "function") return false;
    const qr = encode(text);
    if (!qr) return false;
    const quiet = 4;
    const total = qr.size + quiet * 2;
    const cell = Math.max(4, Math.floor((boxPx || 260) / total));
    canvas.width = total * cell;
    canvas.height = total * cell;
    const ctx = canvas.getContext("2d");
    ctx.fillStyle = "#ffffff";
    ctx.fillRect(0, 0, canvas.width, canvas.height);
    ctx.fillStyle = "#000000";
    for (let y = 0; y < qr.size; y++)
      for (let x = 0; x < qr.size; x++)
        if (qr.modules[y * qr.size + x])
          ctx.fillRect((x + quiet) * cell, (y + quiet) * cell, cell, cell);
    return true;
  }

  function buildJoinUri(host, port, room, role) {
    const r = String(room || "").trim().toUpperCase();
    return `ckb://join?host=${encodeURIComponent(host)}&port=${port}&room=${r}&role=${role === "spectator" ? "spectator" : "player"}`;
  }

  function isLoopbackHost(host) {
    const normalizedHost = String(host || "").trim().toLowerCase();
    return normalizedHost === "localhost" ||
      normalizedHost.endsWith(".localhost") ||
      normalizedHost === "::1" || normalizedHost === "[::1]" ||
      /^127(?:[.][0-9]{1,3}){3}$/.test(normalizedHost);
  }

  function normalizeApiBase(value) {
    const raw = String(value || "").trim();
    if (!raw) return "";
    try {
      const parsed = new URL(raw);
      if (parsed.protocol !== "https:" && parsed.protocol !== "http:") return "";
      return parsed.origin;
    } catch {
      return "";
    }
  }

  function buildWebJoinUrl(room, role, apiBase) {
    const base = location.href.split("#")[0];
    const params = new URLSearchParams({
      room: String(room || "").trim().toUpperCase(),
      role: role === "spectator" ? "spectator" : "player"
    });
    const api = normalizeApiBase(apiBase);
    if (api) params.set("api", api);
    return `${base}#join?${params.toString()}`;
  }

  function buildWebCreateUrl(apiBase) {
    const base = location.href.split("#")[0];
    const params = new URLSearchParams();
    const api = normalizeApiBase(apiBase);
    if (api) params.set("api", api);
    return params.size ? `${base}#create?${params.toString()}` : `${base}#create`;
  }

  function parseCreateText(raw) {
    const t = String(raw || "").trim();
    if (!t || !t.includes("#create")) return null;
    const q = t.includes("?") ? t.slice(t.indexOf("?") + 1) : "";
    const p = new URLSearchParams(q);
    const host = (p.get("host") || "").trim();
    const rawPort = p.get("port") || "";
    const port = /^\d+$/.test(rawPort) ? Number(rawPort) : 0;
    const hasBroker = Boolean(host && port >= 1 && port <= 65535);
    if ((host || rawPort) && !hasBroker) return null;
    if (/[\s/?#@]/.test(host)) return null;
    const rawApi = p.get("api") || "";
    const apiBase = normalizeApiBase(rawApi);
    if (rawApi && !apiBase) return null;
    return { host, port, hasBroker, apiBase };
  }

  function parseJoinText(raw) {
    const t = String(raw || "").trim();
    if (!t) return null;
    if (t.startsWith("ckb://join?") || t.includes("#join?")) {
      const q = t.includes("?") ? t.slice(t.indexOf("?") + 1) : "";
      const p = new URLSearchParams(q);
      const room = (p.get("room") || "").toUpperCase();
      if (!/^\d{6}$/.test(room)) return null;
      const role = p.get("role") === "spectator" ? "spectator" : "player";
      const host = (p.get("host") || "").trim();
      const rawPort = p.get("port") || "";
      const port = /^\d+$/.test(rawPort) ? Number(rawPort) : 0;
      const hasBroker = Boolean(host && port >= 1 && port <= 65535);
      // Reject partial or unsafe Broker metadata instead of silently downgrading it.
      if ((host || rawPort) && !hasBroker) return null;
      if (/[\s/?#@]/.test(host)) return null;
      const rawApi = p.get("api") || "";
      const apiBase = normalizeApiBase(rawApi);
      if (rawApi && !apiBase) return null;
      return { room, role, host, port, hasBroker, apiBase };
    }
    const upper = t.toUpperCase();
    if (/^\d{6}$/.test(upper))
      return { room: upper, role: "player", host: "", port: 0, hasBroker: false };
    return null;
  }

  return { encode, renderCanvas, buildJoinUri, buildWebJoinUrl, buildWebCreateUrl, parseCreateText, parseJoinText };
})();
