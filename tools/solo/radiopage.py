r"""
The radio's page in the browser (radio.py serves it): it takes the device's
samples and does the rest here: spectrum and waterfall, broadcast FM, narrow FM
and AM to the computer's speaker. One file without anything from the network.

DSP is the arithmetic alone, for the page's worker and for its test under node.
"""

DSP = r"""
"use strict";
const RATE = 250000, PAIRS = 512, BINS = 2048;

// The receiver's own filter rounds the 250 kHz off, 17 dB at the edges: how much, in dB,
// by the distance from the middle (as measured). Taken off the picture, not off the sound:
// made level, it lets the stations next to it in.
function rounded(hz) { const q = (hz / RATE) ** 2; return ((((24062.2 * q - 9143.7) * q + 1229.2) * q - 100.4) * q - 73) * q; }

function lowpass(n, cut) {   // a windowed sinc (Blackman), its sum 1
  const h = new Float32Array(n), mid = (n - 1) / 2;
  let sum = 0;
  for (let i = 0; i < n; i++) {
    const x = i - mid, w = 0.42 - 0.5 * Math.cos(2 * Math.PI * i / (n - 1)) + 0.08 * Math.cos(4 * Math.PI * i / (n - 1));
    sum += h[i] = (x ? Math.sin(2 * Math.PI * cut * x) / (Math.PI * x) : 2 * cut) * w;
  }
  return h.map((v) => v / sum);
}

class Fir {   // a low-pass that keeps every `down`-th value
  constructor(n, cut, down) { this.h = lowpass(n, cut); this.n = n; this.down = down; this.line = new Float32Array(2 * n); this.at = 0; this.due = down; }
  push(v) {   // true: this.out is a new one
    const n = this.n;
    this.line[this.at] = this.line[this.at + n] = v;
    if (++this.at === n) this.at = 0;
    if (--this.due) return false;
    this.due = this.down;
    let s = 0;
    for (let i = 0, j = this.at; i < n; i++, j++) s += this.h[i] * this.line[j];
    this.out = s;
    return true;
  }
}

class Demod {   // mode wfm, nfm or am; offset: how far from the middle, in Hz
  constructor(mode, offset) {
    this.mode = mode;
    this.rate = mode === "wfm" ? RATE / 5 : RATE / 8;
    this.turn = -2 * Math.PI * offset / RATE;
    this.phase = 0;
    this.pi = this.pq = this.dc = this.de = 0;
    this.carrier = 0;
    this.gate = 0;
    this.open = true;
    if (mode === "wfm") this.audio = new Fir(101, 15000 / RATE, 5);
    else {
      const cut = (mode === "nfm" ? 7000 : 5000) / RATE;
      this.fi = new Fir(161, cut, 8);
      this.fq = new Fir(161, cut, 8);
      this.audio = new Fir(61, (mode === "nfm" ? 3600 : 4200) / this.rate, 1);
    }
  }
  turned(i, q) {   // the angle since the one before
    const re = i * this.pi + q * this.pq, im = q * this.pi - i * this.pq;
    this.pi = i; this.pq = q;
    return Math.atan2(im, re);
  }
  run(iq) {   // I, Q, I, Q...: the sound, -1 to 1
    const out = new Float32Array(Math.ceil(iq.length / 2 / (RATE / this.rate)) + 1);
    let n = 0;
    for (let k = 0; k < iq.length; k += 2) {
      let i = iq[k], q = iq[k + 1];
      if (this.turn) {
        const c = Math.cos(this.phase), s = Math.sin(this.phase), t = i * c - q * s;
        q = i * s + q * c; i = t;
        this.phase += this.turn;
        if (this.phase > Math.PI) this.phase -= 2 * Math.PI; else if (this.phase < -Math.PI) this.phase += 2 * Math.PI;
      }
      let v;
      if (this.mode === "wfm") {
        if (!this.audio.push(this.turned(i, q))) continue;
        this.de += 0.3297 * (this.audio.out - this.de);   // 50 us
        v = this.de * 0.45;                               // 75 kHz of deviation: 1.88 rad
      } else {
        const got = this.fi.push(i);
        this.fq.push(q);
        if (!got) continue;
        if (this.mode === "nfm") v = this.turned(this.fi.out, this.fq.out) * 0.55;   // 5 kHz: 1 rad
        else {
          const a = Math.hypot(this.fi.out, this.fq.out);
          this.carrier += (this.carrier ? 0.0005 : 1) * (a - this.carrier);
          v = this.carrier > 1e-9 ? 0.7 * (a / this.carrier - 1) : 0;
        }
        this.audio.push(v);
        v = this.audio.out;
      }
      this.dc += 0.0008 * (v - this.dc);   // a station a little beside its frequency
      v -= this.dc;
      this.gate += 0.01 * ((this.open ? 1 : 0) - this.gate);   // the squelch, without a click
      v *= this.gate;
      out[n++] = v > 1 ? 1 : v < -1 ? -1 : v;
    }
    return out.subarray(0, n);
  }
}

class Spectrum {   // the power in BINS over the 250 kHz, in dB of the receiver's full scale, the lowest first
  constructor(over) {
    this.over = over;   // how many are averaged
    this.re = new Float64Array(BINS); this.im = new Float64Array(BINS);
    this.sum = new Float64Array(BINS);
    this.win = new Float64Array(BINS).map((_, i) => 0.5 - 0.5 * Math.cos(2 * Math.PI * i / BINS));
    this.cos = new Float64Array(BINS / 2).map((_, i) => Math.cos(2 * Math.PI * i / BINS));
    this.sin = new Float64Array(BINS / 2).map((_, i) => -Math.sin(2 * Math.PI * i / BINS));
    this.flat = new Float32Array(BINS).map((_, i) => -rounded((i / BINS - 0.5) * RATE));
    this.n = this.got = 0;
  }
  push(iq) {   // the averaged one when it's there, else null
    let out = null;
    for (let k = 0; k < iq.length; k += 2) {
      this.re[this.n] = iq[k] * this.win[this.n]; this.im[this.n] = iq[k + 1] * this.win[this.n];
      if (++this.n < BINS) continue;
      this.n = 0;
      this.fft();
      for (let i = 0; i < BINS; i++) this.sum[i ^ BINS / 2] += this.re[i] * this.re[i] + this.im[i] * this.im[i];
      if (++this.got < this.over) continue;
      out = new Float32Array(BINS);
      const all = this.over * (BINS / 2) * (BINS / 2);
      for (let i = 0; i < BINS; i++) out[i] = 10 * Math.log10(this.sum[i] / all + 1e-14) + this.flat[i];
      this.sum.fill(0);
      this.got = 0;
    }
    return out;
  }
  fft() {
    const { re, im } = this;
    for (let i = 1, j = 0; i < BINS; i++) {
      let bit = BINS >> 1;
      for (; j & bit; bit >>= 1) j ^= bit;
      j ^= bit;
      if (i < j) { let t = re[i]; re[i] = re[j]; re[j] = t; t = im[i]; im[i] = im[j]; im[j] = t; }
    }
    for (let len = 2; len <= BINS; len <<= 1) {
      const half = len >> 1, step = BINS / len;
      for (let i = 0; i < BINS; i += len)
        for (let k = 0; k < half; k++) {
          const c = this.cos[k * step], s = this.sin[k * step], a = i + k, b = a + half;
          const x = re[b] * c - im[b] * s, y = re[b] * s + im[b] * c;
          re[b] = re[a] - x; im[b] = im[a] - y; re[a] += x; im[a] += y;
        }
    }
  }
}

function median(db) { return Float32Array.from(db).sort()[db.length >> 1]; }

// How far what's in the channel stands out of the noise, in dB.
function above(db, offset, width) {
  const mid = BINS / 2 + offset / RATE * BINS, half = width / 2 / RATE * BINS;
  let sum = 0, n = 0;
  for (let i = Math.max(0, Math.round(mid - half)); i <= Math.min(BINS - 1, Math.round(mid + half)); i++, n++) sum += 10 ** (db[i] / 10);
  return n ? 10 * Math.log10(sum / n) - median(db) : 0;
}

class Blocks {   // radio.py's stream: shift, gap, number(2), Hz(4), then the samples in 8 bits
  constructor() { this.rest = new Uint8Array(0); }
  push(chunk) {
    const size = 8 + 2 * PAIRS, all = new Uint8Array(this.rest.length + chunk.length), out = [];
    all.set(this.rest); all.set(chunk, this.rest.length);
    let at = 0;
    for (; all.length - at >= size; at += size) {
      const v = new DataView(all.buffer, at, size), iq = new Float32Array(2 * PAIRS), k = 2 ** v.getUint8(0) / 32768;
      for (let i = 0; i < 2 * PAIRS; i++) iq[i] = v.getInt8(8 + i) * k;
      out.push({ gap: v.getUint8(1), hz: v.getUint32(4, true), iq });
    }
    this.rest = all.slice(at);
    return out;
  }
}
"""

WORKER = r"""
let demod = null, spectrum = new Spectrum(5), sound = null, want = { hz: 0, mode: "wfm", squelch: 0 }, center = 0;
onmessage = (e) => {
  if (e.data.port) sound = e.data.port;
  if (e.data.want) { want = e.data.want; demod = null; }
  if ("squelch" in e.data) want.squelch = e.data.squelch;
  if (e.data.url) run(e.data.url);
};
function take(b) {
  if (b.hz !== center) { center = b.hz; demod = null; spectrum = new Spectrum(5); }
  const db = spectrum.push(b.iq), offset = want.hz - center;
  if (db) {
    const snr = above(db, offset, want.mode === "wfm" ? 100000 : want.mode === "nfm" ? 10000 : 7000);
    if (demod) demod.open = want.mode === "wfm" || !want.squelch || snr >= want.squelch - (demod.open ? 2 : 0);
    postMessage({ db, hz: center, snr, open: !!demod && demod.open }, [db.buffer]);
  }
  if (Math.abs(offset) > RATE / 2) { demod = null; return; }   // the receiver is on its way there
  if (!demod) {
    demod = new Demod(want.mode, offset);
    demod.open = want.mode === "wfm" || !want.squelch;
  }
  const pcm = demod.run(b.iq);
  if (sound && pcm.length) { const own = pcm.slice(); sound.postMessage({ rate: demod.rate, pcm: own }, [own.buffer]); }
}
async function run(url) {
  for (;;) {
    try {
      const r = await fetch(url), rd = r.body.getReader(), blocks = new Blocks();
      if (!r.ok) throw 0;
      for (;;) {
        const { done, value } = await rd.read();
        if (done) break;
        blocks.push(value).forEach(take);
      }
    } catch (e) { }
    postMessage({ off: true });
    await new Promise((ok) => setTimeout(ok, 1000));
  }
}
"""

# The sound card's clock isn't the receiver's: what's waiting is kept near WAIT by playing a hair faster or slower.
SPEAKER = r"""
registerProcessor("speaker", class extends AudioWorkletProcessor {
  constructor() {
    super();
    this.ring = new Float32Array(1 << 17); this.w = 0; this.r = 0; this.rate = 50000; this.going = false; this.trim = 0;
    this.port.onmessage = (e) => { e.data.port.onmessage = (m) => this.take(m.data); };
  }
  take({ rate, pcm }) {
    if (rate !== this.rate) { this.rate = rate; this.r = this.w; this.going = false; }
    for (let i = 0; i < pcm.length; i++) this.ring[this.w++ & 131071] = pcm[i];
    if (this.w - this.r > this.rate) this.r = this.w - this.rate * 0.2;   // a second behind: the tab slept
  }
  process(inputs, outputs) {
    const out = outputs[0][0], want = this.rate * 0.15, ring = this.ring;
    if (!this.going) { if (this.w - this.r < want) return true; this.going = true; this.trim = 0; }
    this.trim += 0.002 * (Math.max(-1, Math.min(1, (this.w - this.r - want) / want)) - this.trim);
    const step = this.rate / sampleRate * (1 + 0.01 * this.trim);
    for (let n = 0; n < out.length; n++) {
      if (this.w - this.r < 4) { this.going = false; break; }
      const i = Math.floor(this.r), f = this.r - i;
      const a = ring[i & 131071], b = ring[i + 1 & 131071], c = ring[i + 2 & 131071], d = ring[i + 3 & 131071];
      out[n] = b + 0.5 * f * (c - a + f * (2 * a - 5 * b + 4 * c - d + f * (3 * (b - c) + d - a)));
      this.r += step;
    }
    for (let k = 1; k < outputs[0].length; k++) outputs[0][k].set(out);
    return true;
  }
});
"""

PAGE = r"""<!DOCTYPE html>
<html lang="en"><head><meta charset="utf-8"><meta name="viewport" content="width=device-width, initial-scale=1">
<title>Solo radio</title><link rel="icon" href="data:,">
<style>
:root { --bg: #0a0a0a; --card: #161616; --line: #2a2a2a; --text: #f2efe6; --dim: #9a968a; --amber: #ffb000; }
* { box-sizing: border-box; }
html, body { height: 100%; }
body { margin: 0; background: var(--bg); color: var(--text); font: 15px/1.4 system-ui, sans-serif; display: flex; flex-direction: column; min-height: 460px; }
header { display: flex; align-items: center; flex-wrap: wrap; gap: 10px 28px; padding: 14px 20px 10px; }
#freq { font-size: 46px; font-weight: 600; font-variant-numeric: tabular-nums; line-height: 1; white-space: nowrap; cursor: ns-resize; user-select: none; }
#freq span { display: inline-block; padding: 3px 0; border-radius: 5px; }
#freq span.d:hover { background: #333; }
#freq span.lead { color: #4a4740; }
#freq small { font-size: 18px; font-weight: 400; color: var(--dim); margin-left: 8px; }
.group { display: flex; gap: 2px; background: var(--card); border-radius: 9px; padding: 3px; }
button, select, input[type=text] { font: inherit; color: var(--text); background: var(--card); border: 0; border-radius: 7px; padding: 7px 13px; }
button { cursor: pointer; white-space: nowrap; }
button:hover, select:hover { background: #2b2b2b; }
button.on { color: #000; background: var(--amber); font-weight: 600; }
:focus-visible { outline: 2px solid var(--amber); outline-offset: 1px; }
#listen { font-weight: 600; padding: 10px 22px; }
#meter { display: flex; align-items: center; gap: 10px; color: var(--dim); font-variant-numeric: tabular-nums; min-width: 190px; }
#meter i { flex: 1; height: 8px; border-radius: 4px; background: var(--card); overflow: hidden; min-width: 100px; }
#meter b { display: block; height: 100%; width: 0; background: var(--amber); }
main { flex: 1; min-height: 0; display: flex; flex-direction: column; position: relative; cursor: crosshair; touch-action: none; }
canvas { display: block; width: 100%; }
#plot { height: 38%; min-height: 130px; border-top: 1px solid var(--line); }
#fall { flex: 1; min-height: 0; image-rendering: auto; }
#over { position: absolute; inset: 0; display: none; align-items: center; justify-content: center; flex-direction: column; gap: 14px; background: #0a0a0ad8; text-align: center; padding: 20px; cursor: default; }
footer { display: flex; flex-wrap: wrap; align-items: center; gap: 10px 20px; padding: 11px 20px; border-top: 1px solid var(--line); }
label { display: flex; align-items: center; gap: 9px; color: var(--dim); white-space: nowrap; }
label output { color: var(--text); min-width: 2.8em; font-variant-numeric: tabular-nums; }
#places { width: 150px; }
input[type=range] { width: 96px; accent-color: var(--amber); }
#says { padding: 0 20px 12px; color: var(--dim); font-size: 13px; min-height: 31px; }
#says b { color: var(--text); font-weight: 500; }
.warn { color: var(--amber); }
</style></head><body>
<header>
  <div id="freq" title="The wheel over a digit, or click to type"></div>
  <div class="group" id="modes" role="group" aria-label="What to hear"><button data-m="wfm">FM radio</button><button data-m="nfm">Narrow FM</button><button data-m="am">AM</button></div>
  <button id="listen">Listen</button>
  <div id="meter" title="How far it stands out of the noise"><i><b></b></i><span></span></div>
</header>
<main><canvas id="plot"></canvas><canvas id="fall"></canvas><div id="over"><div></div><button id="again" class="on">Start again</button></div></main>
<footer>
  <select id="places" aria-label="Go to"></select>
  <label>Step <select id="step"></select></label>
  <label>Volume <input type="range" id="volume" min="0" max="100"></label>
  <label id="sq">Squelch <input type="range" id="squelch" min="0" max="30"><output></output></label>
  <label>Gain <input type="range" id="gain" min="0" max="13"><output></output></label>
  <button id="rec" title="The raw samples to a WAV, for SDR programs and decoders">Record I/Q</button>
</footer>
<div id="says"></div>
<script type="text/plain" id="dsp">@DSP@</script>
<script type="text/plain" id="worker">@WORKER@</script>
<script type="text/plain" id="speaker">@SPEAKER@</script>
<script>
"use strict";
const $ = (s) => document.querySelector(s), RATE = 250000, MIN = 85e6, MAX = 960e6;
const kept = JSON.parse(localStorage.getItem("solo-radio") || "{}");
const S = { hz: 100e6, mode: "wfm", step: 0, volume: 70, squelch: 8, ...kept, gain: 0, center: 0 };
const STEPS = [5e3, 6.25e3, 8333.333, 10e3, 12.5e3, 25e3, 50e3, 100e3, 200e3], OWN = { wfm: 100e3, nfm: 12.5e3, am: 25e3 };
const PLACES = [["FM radio", 100e6, "wfm"], ["Aircraft, 121.5 MHz", 121.5e6, "am", 25e3], ["2 m amateurs", 145.5e6, "nfm"], ["70 cm amateurs", 433.5e6, "nfm"],
                ["PMR 1", 446.00625e6, "nfm"], ["433 MHz sensors", 433.92e6, "am", 5e3], ["Around the mesh, 869.5 MHz", 869.525e6, "nfm", 25e3]];
const file = (id, ...more) => URL.createObjectURL(new Blob([...more.map((m) => $("#" + m).textContent), $("#" + id).textContent], { type: "text/javascript" }));
const worker = new Worker(file("worker", "dsp"));
const save = () => localStorage.setItem("solo-radio", JSON.stringify({ hz: S.hz, mode: S.mode, step: S.step, volume: S.volume, squelch: S.squelch }));
const clear = (v) => Math.round(Math.max(MIN, Math.min(MAX, v)));
const mhz = (hz, n) => (hz / 1e6).toFixed(n);

// ── Tuning: the receiver hears 250 kHz at once, so near things need no new tuning ──
let asked = 0, sending = false, next = null, first = true;
async function post(what, body) {
  try { show(await (await fetch(what, { method: "POST", body: JSON.stringify(body) })).json()); } catch (e) { gone(); }
}
async function ask(hz) {   // the last of several
  next = hz; asked = performance.now();
  if (sending) return;
  sending = true;
  while (next !== null) { const now = next; next = null; S.sent = now; await post("tune", { hz: now }); await new Promise((ok) => setTimeout(ok, 40)); }
  sending = false;
}
function middle() {   // broadcast FM fills the whole of it; the rest beside the middle, where a receiver has its own carrier
  return S.mode === "wfm" ? S.hz : clear(S.hz - 30e3);
}
function tune(hz, far) {
  S.hz = clear(hz);
  const at = S.sent || S.center;
  if (S.mode === "wfm" ? at !== S.hz : far || Math.abs(S.hz - at) > 100e3) ask(middle());
  worker.postMessage({ want: { hz: S.hz, mode: S.mode, squelch: S.squelch } });
  digits(); save(); draw();
}
function mode(m) {
  S.mode = m; S.step = 0;
  document.querySelectorAll("#modes button").forEach((b) => { b.classList.toggle("on", b.dataset.m === m); b.setAttribute("aria-pressed", b.dataset.m === m); });
  $("#sq").style.visibility = m === "wfm" ? "hidden" : "";
  steps();
  tune(S.hz, true);
}
const step = () => S.step || OWN[S.mode];
function by(n) { const s = step(); tune(Math.round((Math.round(S.hz / s) + n) * s)); }
function steps() { $("#step").value = step(); }

// ── The frequency's digits ──
let typing = false;
function digits() {
  if (typing) return;
  const t = String(S.hz).padStart(9, "0"), el = $("#freq");
  el.replaceChildren();
  [...t].forEach((c, i) => {
    if (i === 3 || i === 6) { const p = document.createElement("span"); p.textContent = i === 3 ? "." : "\u2009"; el.append(p); }
    const d = document.createElement("span");
    d.textContent = c; d.className = "d" + (i === 0 && c === "0" ? " lead" : ""); d.dataset.w = 10 ** (8 - i);
    el.append(d);
  });
  const u = document.createElement("small"); u.textContent = "MHz"; el.append(u);
}
let wheel = 0;
function wheeled(e) { wheel += e.deltaY || e.deltaX; const n = Math.trunc(wheel / 40); wheel -= n * 40; return -Math.max(-5, Math.min(5, n)); }
$("#freq").addEventListener("wheel", (e) => { e.preventDefault(); const n = wheeled(e); if (n) tune(S.hz + n * (+e.target.dataset.w || 1e5)); }, { passive: false });
$("#freq").addEventListener("click", () => type(""));
function type(begun) {
  if (typing) return;
  typing = true;
  const i = document.createElement("input");
  i.type = "text"; i.inputMode = "decimal"; i.value = begun || mhz(S.hz, 6).replace(/0+$/, "").replace(/\.$/, ""); i.style.cssText = "font-size:34px;width:240px"; i.setAttribute("aria-label", "MHz");
  $("#freq").replaceChildren(i); i.focus(); begun || i.select();
  const end = (go) => { if (!typing) return; typing = false; const v = parseFloat(i.value.replace(",", ".")); go && v >= MIN / 1e6 && v <= MAX / 1e6 ? tune(Math.round(v * 1e6), true) : digits(); };
  i.onblur = () => end(true);
  i.onkeydown = (e) => { e.stopPropagation(); if (e.key === "Enter") end(true); if (e.key === "Escape") end(false); };
}

// ── Sound ──
let audio = null, vol = null;
async function listen() {
  if (!audio) {
    audio = new AudioContext({ latencyHint: "playback" });
    vol = audio.createGain(); vol.connect(audio.destination);
    await audio.audioWorklet.addModule(file("speaker"));
    const node = new AudioWorkletNode(audio, "speaker", { numberOfInputs: 0, outputChannelCount: [1] }), pipe = new MessageChannel();
    node.connect(vol);
    node.port.postMessage({ port: pipe.port1 }, [pipe.port1]);
    worker.postMessage({ port: pipe.port2 }, [pipe.port2]);
    volume();
  } else if (audio.state === "running") await audio.suspend();
  else await audio.resume();
  const on = audio.state === "running";
  $("#listen").textContent = on ? "Mute" : "Listen"; $("#listen").classList.toggle("on", !on);
}
function volume() { if (vol) vol.gain.setTargetAtTime((S.volume / 100) ** 2 * 1.6, audio.currentTime, 0.02); }

// ── The pictures ──
const plot = $("#plot"), fall = $("#fall"), p = plot.getContext("2d"), f = fall.getContext("2d");
const COLS = 1024, ROWS = 400, rows = Object.assign(document.createElement("canvas"), { width: COLS, height: ROWS }), rc = rows.getContext("2d");
rc.fillStyle = "#000"; rc.fillRect(0, 0, COLS, ROWS);
const COLOURS = Array.from({ length: 256 }, (_, i) => { const x = i / 255; return [10 + Math.min(245, 340 * x ** 1.4), 10 + Math.max(0, Math.min(245, 290 * (x - 0.12))), 10 + Math.max(0, 420 * (x - 0.6))]; });
let db = null, floor = -100, top_ = -50, hover = null, dirty = false;
function sized(c) { const r = c.getBoundingClientRect(), k = devicePixelRatio || 1, w = Math.round(r.width * k), h = Math.round(r.height * k); if (c.width !== w || c.height !== h) { c.width = w; c.height = h; } return [w, h, k]; }
function got(m) {
  if (m.hz !== S.center) {   // what was heard stays over its own frequencies
    const by = Math.round((S.center - m.hz) / RATE * COLS);
    if (S.center && Math.abs(by) < COLS) { rc.globalCompositeOperation = "copy"; rc.drawImage(rows, by, 0); rc.globalCompositeOperation = "source-over"; } else rc.clearRect(0, 0, COLS, ROWS);
    S.center = m.hz; db = null;
    if (performance.now() - asked > 1500 && m.hz !== S.sent) {   // tuned by an SDR program
      S.sent = m.hz;
      if (Math.abs(S.hz - m.hz) > 100e3 || S.mode === "wfm") { S.hz = m.hz; worker.postMessage({ want: { hz: S.hz, mode: S.mode, squelch: S.squelch } }); digits(); }
    }
  }
  const now = new Float32Array(COLS);
  for (let i = 0; i < COLS; i++) now[i] = Math.max(m.db[2 * i], m.db[2 * i + 1]);
  db = db ? db.map((v, i) => v + 0.5 * (now[i] - v)) : now;
  const sorted = Float32Array.from(now).sort(), k = floor === -100 ? 1 : 0.06;
  floor += k * (sorted[COLS >> 2] - 6 - floor);
  top_ += k * (Math.max(sorted[COLS - 4] + 8, floor + 35) - top_);
  rc.drawImage(rows, 0, 0, COLS, ROWS - 1, 0, 1, COLS, ROWS - 1);
  const line = rc.createImageData(COLS, 1);
  for (let i = 0; i < COLS; i++) { const c = COLOURS[Math.max(0, Math.min(255, Math.round((now[i] - floor) / (top_ - floor) * 255)))]; line.data.set([c[0], c[1], c[2], 255], 4 * i); }
  rc.putImageData(line, 0, 0);
  $("#meter b").style.width = Math.max(0, Math.min(100, m.snr / 40 * 100)) + "%";
  $("#meter b").style.background = m.open ? "" : "#777";
  $("#meter span").textContent = Math.max(0, m.snr).toFixed(0) + " dB";
  $("#over").style.display = "none";
  draw();
}
function draw() { if (!dirty) { dirty = true; requestAnimationFrame(paint); } }
function paint() {
  dirty = false;
  const [w, h, k] = sized(plot), x = (hz) => ((hz - S.center) / RATE + 0.5) * w;
  p.clearRect(0, 0, w, h);
  if (S.center) {
    const axis = 22 * k, wide = S.mode === "wfm" ? 180e3 : S.mode === "nfm" ? 12.5e3 : 8e3, y = (v) => (h - axis) * (1 - Math.max(0, Math.min(1, (v - floor) / (top_ - floor))));
    p.fillStyle = "#ffb00022"; p.fillRect(x(S.hz - wide / 2), 0, wide / RATE * w, h - axis);
    p.font = `${12 * k}px system-ui, sans-serif`; p.textAlign = "center"; p.fillStyle = "#9a968a"; p.strokeStyle = "#242424"; p.lineWidth = k;
    const tick = w / k < 700 ? 50e3 : 25e3;
    for (let t = Math.ceil((S.center - RATE / 2) / tick) * tick; t < S.center + RATE / 2; t += tick) {
      p.beginPath(); p.moveTo(x(t), 0); p.lineTo(x(t), h - axis); p.stroke();
      if (x(t) > 28 * k && x(t) < w - 28 * k) p.fillText(mhz(t, 3), x(t), h - 6 * k);
    }
    if (db) {
      p.beginPath(); db.forEach((v, i) => p.lineTo((i + 0.5) / COLS * w, y(v))); p.strokeStyle = "#f2efe6"; p.lineWidth = 1.2 * k; p.stroke();
      p.lineTo(w, h - axis); p.lineTo(0, h - axis); p.fillStyle = "#f2efe614"; p.fill();
    }
    p.fillStyle = "#ffb000"; p.fillRect(x(S.hz) - k, 0, 2 * k, h - axis);
    if (hover !== null) { p.fillStyle = "#ffffff50"; p.fillRect(hover * w, 0, k, h - axis); p.fillStyle = "#f2efe6"; p.textAlign = hover > 0.85 ? "right" : "left"; p.fillText(mhz(under(hover), 4), hover * w + (hover > 0.85 ? -6 : 6) * k, 14 * k); }
  }
  const [fw, fh, fk] = sized(fall);
  f.clearRect(0, 0, fw, fh);
  f.drawImage(rows, 0, 0, COLS, Math.min(ROWS, fh / fk), 0, 0, fw, Math.min(ROWS * fk, fh));
  if (S.center) { f.fillStyle = "#ffb00066"; f.fillRect(x(S.hz) / w * fw - fk / 2, 0, fk, fh); }
}
const under = (at) => { const s = step(); return Math.round((S.center + (at - 0.5) * RATE) / s) * s; };
const view = $("main");
view.addEventListener("pointermove", (e) => { hover = e.clientX / view.clientWidth; draw(); });
view.addEventListener("pointerleave", () => { hover = null; draw(); });
view.addEventListener("click", (e) => { if (S.center && e.target.tagName === "CANVAS") tune(under(e.clientX / view.clientWidth)); });
view.addEventListener("wheel", (e) => { e.preventDefault(); const n = wheeled(e); if (n) by(n); }, { passive: false });
addEventListener("resize", draw);

// ── What the device says ──
function over(text) { $("#over div").textContent = text; $("#over").style.display = "flex"; }
function gone() { over("Solo's program has ended. Start it again, and it opens a new page."); $("#again").style.display = "none"; }
function show(s) {
  if (first) {
    first = false;
    S.gain = s.gain; $("#gain").value = s.gain; gainSays();
    if (kept.hz ? s.hz !== 100e6 && Math.abs(s.hz - kept.hz) > 100e3 : true) { S.hz = s.hz; S.mode = kept.mode || "wfm"; if (s.hz > 108.5e6 && S.mode === "wfm") S.mode = s.hz < 137e6 ? "am" : "nfm"; }   // what it was started with
    mode(S.mode);
  }
  if (!s.on) { over(s.error); $("#again").style.display = s.gone ? "none" : ""; }
  const says = $("#says"), rec = s.rec, line = (t, ...c) => Object.assign(document.createElement("span"), { textContent: t + "  ", className: c.join(" ") });
  says.replaceChildren();
  if (s.on && s.error) says.append(line(s.error, "warn"));
  if (rec) says.append(line(`${rec.going ? "Recording" : "Recorded"} ${rec.s.toFixed(0)} s: ${rec.file}${rec.why ? ` (${rec.why})` : ""}`, rec.going ? "warn" : ""));
  else if (s.client) says.append(line("An SDR program is connected." + (s.rate ? ` It asks for ${s.rate / 1e6} MHz of samples: choose 250 kHz there, nothing else fits.` : ""), s.rate ? "warn" : ""));
  else if (s.rtl) says.append(line(`SDR++, GQRX, SDR#: source rtl_tcp, 127.0.0.1, port ${s.rtl}, sample rate 250 kHz. The mesh waits until the program ends.`));
  if (s.gaps) says.append(line(`Gaps: ${s.gaps}`));
  $("#rec").textContent = rec && rec.going ? "Stop recording" : "Record I/Q"; $("#rec").classList.toggle("on", !!(rec && rec.going));
}
async function ticks() { try { show(await (await fetch("state")).json()); $("#again").style.display = ""; } catch (e) { gone(); } setTimeout(ticks, 1000); }
worker.onmessage = (e) => { if (e.data.db) got(e.data); };

// ── The rest of the buttons ──
const says = (id, t) => { $(`#${id}`).nextElementSibling.textContent = t; };
const gainSays = () => says("gain", +$("#gain").value ? $("#gain").value : "auto"), sqSays = () => says("squelch", S.squelch ? S.squelch + " dB" : "off");
STEPS.forEach((s) => $("#step").append(new Option(s >= 1e6 ? s / 1e6 + " MHz" : +(s / 1e3).toFixed(2) + " kHz", s)));
$("#places").append(new Option("Go to…", "")); PLACES.forEach((q, i) => $("#places").append(new Option(q[0], i)));
$("#places").onchange = (e) => { const q = PLACES[e.target.value]; e.target.value = ""; e.target.blur(); if (q) { S.hz = q[1]; mode(q[2]); if (q[3]) { S.step = q[3]; steps(); } save(); } };
$("#step").onchange = (e) => { S.step = +e.target.value; e.target.blur(); save(); };
$("#modes").onclick = (e) => e.target.dataset.m && mode(e.target.dataset.m);
$("#listen").onclick = listen; $("#listen").classList.add("on");
$("#volume").value = S.volume; $("#volume").oninput = (e) => { S.volume = +e.target.value; volume(); save(); };
$("#squelch").value = S.squelch; sqSays(); $("#squelch").oninput = (e) => { S.squelch = +e.target.value; sqSays(); worker.postMessage({ squelch: S.squelch }); save(); };
$("#gain").oninput = gainSays; $("#gain").onchange = (e) => post("tune", { gain: +e.target.value });
$("#rec").onclick = () => post("record", { on: !$("#rec").classList.contains("on") });
$("#again").onclick = () => post("tune", {});
addEventListener("keydown", (e) => {
  if (e.ctrlKey || e.metaKey || e.altKey || typing || (e.target.type === "range" && e.key.startsWith("Arrow")) || e.target.tagName === "SELECT") return;
  if (e.key === "ArrowLeft" || e.key === "ArrowRight") by((e.key === "ArrowLeft" ? -1 : 1) * (e.shiftKey ? 10 : 1));
  else if (e.key === "ArrowUp" || e.key === "ArrowDown") { S.volume = Math.max(0, Math.min(100, S.volume + (e.key === "ArrowUp" ? 5 : -5))); $("#volume").value = S.volume; volume(); save(); }
  else if (e.key === " " && e.target.tagName !== "BUTTON") listen();
  else if (/^\d$/.test(e.key)) type(e.key);
  else return;
  e.preventDefault();
});
digits();
worker.postMessage({ url: new URL("iq", location.href).href });
ticks();
</script></body></html>
""".replace("@DSP@", DSP).replace("@WORKER@", WORKER).replace("@SPEAKER@", SPEAKER)
