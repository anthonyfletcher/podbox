/* PodBox's web page: the player's library browsed through its API
 * (/api/v1), Now Playing kept up to date by its event stream, in Scrim's
 * look. Served by the player from /.rockbox/web/; /.rockbox/web-own/ on the
 * player overrides any file of it.
 *
 * Parts: helpers; the API; icons; the event stream and the connection; Now
 * Playing; playing and queueing; the views (albums, an album, artists,
 * songs, the queue, playlists, a playlist, search); routing; page settings
 * and the toast; Disk Mode; the device; start. */
'use strict';

/* Helpers */

const API = '/api/v1';
const $ = id => document.getElementById(id);
const esc = s => String(s == null ? '' : s).replace(/[&<>"']/g,
  c => ({ '&': '&amp;', '<': '&lt;', '>': '&gt;', '"': '&quot;', "'": '&#39;' }[c]));
const num = n => n == null ? '' : Number(n).toLocaleString();
function mmss(ms) {
  const s = Math.max(0, Math.floor((ms || 0) / 1000));
  const h = Math.floor(s / 3600), m = Math.floor(s / 60) % 60, ss = ('0' + s % 60).slice(-2);
  return h ? h + ':' + ('0' + m).slice(-2) + ':' + ss : m + ':' + ss;
}
function store(key, value) {
  try {
    if (value === undefined) return JSON.parse(localStorage.getItem('podbox.' + key));
    localStorage.setItem('podbox.' + key, JSON.stringify(value));
  } catch (e) { return null; }
}

/* The API */

class ApiError extends Error {
  constructor(status, type, detail) { super(detail || 'The iPod answered ' + status + '.'); this.status = status; this.type = type; }
}
async function api(path, opt) {
  let r;
  try { r = await fetch(API + path, opt); }
  catch (e) { lost(); throw new ApiError(0, 'offline', 'The iPod is not answering.'); }
  if (r.status === 204) return null;
  const body = (r.headers.get('content-type') || '').includes('json') ? await r.json().catch(() => null) : null;
  if (!r.ok) throw new ApiError(r.status, body && body.type, body && body.detail);
  return body;
}
const get = path => api(path);
const send = (method, path, body) => api(path, {
  method, headers: { 'X-PodBox': '1', 'Content-Type': 'application/json' },
  body: body === undefined ? undefined : JSON.stringify(body)
});

/* Icons, Material Design's, drawn inline */

const ICONS = {
  play: 'M8 5v14l11-7z', pause: 'M6 5h4v14H6zm8 0h4v14h-4z',
  next: 'M6 6l8.5 6L6 18zM16 6h2v12h-2z', prev: 'M6 6h2v12H6zm3.5 6L18 6v12z',
  shuf: 'M10.6 9.2 5.4 4 4 5.4l5.2 5.2zM14.5 4l2 2L4 18.6 5.4 20 18 7.5l2 2V4zm.3 9.4-1.4 1.4 3.1 3.1-2 2H20v-5.5l-2 2z',
  rep: 'M7 7h10v3l4-4-4-4v3H5v6h2zm10 10H7v-3l-4 4 4 4v-3h12v-6h-2z',
  vol: 'M3 9v6h4l5 5V4L7 9zm13.5 3A4.5 4.5 0 0 0 14 8v8a4.5 4.5 0 0 0 2.5-4z',
  search: 'M15.5 14h-.8l-.3-.3A6.5 6.5 0 1 0 14 15.5l.3.3v.8l5 5 1.5-1.5zm-6 0a4.5 4.5 0 1 1 0-9 4.5 4.5 0 0 1 0 9z',
  disc: 'M12 2a10 10 0 1 0 0 20 10 10 0 0 0 0-20zm0 14a4 4 0 1 1 0-8 4 4 0 0 1 0 8zm0-5a1 1 0 1 0 0 2 1 1 0 0 0 0-2z',
  person: 'M12 12a4 4 0 1 0 0-8 4 4 0 0 0 0 8zm0 2c-3 0-8 1.5-8 4.5V20h16v-1.5c0-3-5-4.5-8-4.5z',
  note: 'M12 3v10.6A4 4 0 1 0 14 17V7h4V3z',
  list: 'M3 6h12v2H3zm0 5h12v2H3zm0 5h8v2H3zm14-3v-3h-2v3h-3v2h3v3h2v-3h3v-2z',
  queue: 'M4 6h16v2H4zm0 5h16v2H4zm0 5h10v2H4z',
  usb: 'M15 7v4h1v2h-3V5h2l-3-4-3 4h2v8H8v-2.1A2 2 0 1 0 6 11v2a2 2 0 0 0 2 2h3v3.1a2 2 0 1 0 2 0V15h3a2 2 0 0 0 2-2v-2h1V7z',
  popout: 'M14 3h7v7h-2V6.4l-9.3 9.3-1.4-1.4L17.6 5H14zM5 5h6v2H5v12h12v-6h2v6a2 2 0 0 1-2 2H5a2 2 0 0 1-2-2V7a2 2 0 0 1 2-2z',
  gear: 'M19.4 13a7.6 7.6 0 0 0 0-2l2.1-1.6-2-3.5-2.5 1a7 7 0 0 0-1.7-1L15 3h-4l-.3 2.9a7 7 0 0 0-1.7 1l-2.5-1-2 3.5L6.6 11a7.6 7.6 0 0 0 0 2l-2.1 1.6 2 3.5 2.5-1a7 7 0 0 0 1.7 1L11 21h4l.3-2.9a7 7 0 0 0 1.7-1l2.5 1 2-3.5zM13 15.5a3.5 3.5 0 1 1 0-7 3.5 3.5 0 0 1 0 7z',
  x: 'M18.3 5.7 16.9 4.3 12 9.2 7.1 4.3 5.7 5.7l4.9 4.9-4.9 4.9 1.4 1.4 4.9-4.9 4.9 4.9 1.4-1.4-4.9-4.9z',
  retry: 'M17.6 6.4A8 8 0 1 0 19.7 14h-2.1a6 6 0 1 1-1.4-6.2L13 11h7V4z',
  add: 'M19 13h-6v6h-2v-6H5v-2h6V5h2v6h6z',
  playnext: 'M3 10h11v2H3zm0-4h11v2H3zm0 8h7v2H3zm13-1v8l6-4z',
  save: 'M17 3H5a2 2 0 0 0-2 2v14a2 2 0 0 0 2 2h14a2 2 0 0 0 2-2V7zm-5 16a3 3 0 1 1 0-6 3 3 0 0 1 0 6zm3-10H5V5h10z',
  trash: 'M6 19a2 2 0 0 0 2 2h8a2 2 0 0 0 2-2V7H6zM19 4h-3.5l-1-1h-5l-1 1H5v2h14z'
};
const ic = name => '<svg viewBox="0 0 24 24" aria-hidden="true"><path d="' + ICONS[name] + '"/></svg>';
function fillIcons(root) {
  root.querySelectorAll('i[data-ic]').forEach(el => { el.innerHTML = ic(el.dataset.ic); });
}

/* Covers, at the art cache's three sizes; a folder with none draws its own.
 * The player refuses connections past its few, so a cover that fails is
 * asked for again, later each time, before it counts as missing; the
 * placeholder shows meanwhile, and the cover replaces it if it comes. */
const ART_TRIES = 3;
function imgHtml(url, size, lazy) {
  const src = esc(url) + '?size=' + size;
  return '<img src="' + src + '" data-src="' + src + '" alt=""' + (lazy ? ' loading="lazy"' : '') + ' onload="artOk(this)" onerror="artFail(this)">';
}
function artOk(img) {
  img.style.visibility = '';
  img.parentNode.classList.remove('none');
}
function artFail(img) {
  const n = (Number(img.dataset.tries) || 0) + 1;
  img.style.visibility = 'hidden';
  img.parentNode.classList.add('none');
  if (n > ART_TRIES) {
    img.remove();
    return;
  }
  img.dataset.tries = n;
  setTimeout(() => { if (img.isConnected) img.src = img.dataset.src + '&try=' + n; }, 700 * n);
}
function artHtml(url, size, inner) {
  return '<div class="art' + (url ? '' : ' none') + '">' + (url ? imgHtml(url, size, true) : '') + (inner || '') + '</div>';
}
function setArt(el, url, size) {
  el.classList.toggle('none', !url);
  el.innerHTML = url ? imgHtml(url, size, false) : '';
}

/* The event stream and the connection */

let player = null, t0 = 0, connected = false, everConnected = false;
let streamCtl = null, lastData = 0, retryMs = 1000, retryTimer = null, diskMode = false;

async function stream() {
  clearTimeout(retryTimer);
  retryTimer = null;
  if (streamCtl) streamCtl.abort();
  const ctl = streamCtl = new AbortController();
  try {
    const r = await fetch(API + '/events', { signal: ctl.signal });
    if (!r.ok || !r.body) throw new Error('no stream');
    setConnected(true);
    const reader = r.body.getReader(), dec = new TextDecoder();
    let buf = '';
    lastData = Date.now();
    for (;;) {
      const { value, done } = await reader.read();
      if (done) break;
      lastData = Date.now();
      buf += dec.decode(value, { stream: true }).replace(/\r/g, '');
      let at;
      while ((at = buf.indexOf('\n\n')) >= 0) {
        onEvent(buf.slice(0, at));
        buf = buf.slice(at + 2);
      }
    }
  } catch (e) { /* dropped: tried again below */ }
  if (ctl === streamCtl) lost();
}

/* A pulled cable sends nothing, not even an end: the pings, every 5 s, stop */
setInterval(() => { if (connected && streamCtl && Date.now() - lastData > 12000) streamCtl.abort(); }, 2000);

function lost() {
  if (diskMode) return;
  setConnected(false);
  if (retryTimer) return;
  retryTimer = setTimeout(stream, retryMs);
  retryMs = Math.min(retryMs * 2, 5000);
}

function setConnected(on) {
  if (on === connected) return;
  connected = on;
  document.body.classList.toggle('off', !on);
  $('banner').hidden = on || !everConnected;
  $('bannertext').innerHTML = '<b>iPod not connected.</b> Trying again.';
  $('dot').classList.toggle('w', !on);
  if (!on && player) {
    /* What was playing stops where it was last heard */
    player.position_ms = position();
    player.state = 'paused';
    t0 = performance.now();
    document.body.classList.add('paused');
    $('pp').innerHTML = $('minipp').innerHTML = ic('play');
    tick();
    pipUpdate();
  }
  if (on) {
    retryMs = 1000;
    if (everConnected) { route(); refreshCounts(); }
    everConnected = true;
    device();
  }
}

function onEvent(block) {
  let name = 'message', data = '';
  block.split('\n').forEach(line => {
    if (line.startsWith('event:')) name = line.slice(6).trim();
    else if (line.startsWith('data:')) data += line.slice(5).trim();
  });
  if (!data) return;
  let obj;
  try { obj = JSON.parse(data); } catch (e) { return; }
  if (name === 'player') onPlayer(obj);
  else if (name === 'job') onJob(obj);
  else if (name === 'mode' && obj.mode === 'disk') showDisk();
}

function onJob(job) {
  if (job.state === 'failed') note(job.detail || 'That did not work.');
  else if (job.kind === 'playlist' && currentView === 'playlists') route();
}

/* Now Playing */

let lastTrack = undefined, lastArt = undefined, localUntil = 0, dragging = false;

/* The colour the page draws in, from the cover's palette: the more colourful
 * of its vivid and accent colours, lightened until it reads against the dark
 * backdrop and carries the header's dark ink; the default gold for a cover
 * with no colour to speak of */
const GOLD = '#f2c14e';
const rgbOf = h => [1, 3, 5].map(i => parseInt(h.slice(i, i + 2), 16));
const chroma = c => (Math.max(...c) - Math.min(...c)) / 255;
function luminance(c) {
  const f = v => { v /= 255; return v <= 0.03928 ? v / 12.92 : Math.pow((v + 0.055) / 1.055, 2.4); };
  return 0.2126 * f(c[0]) + 0.7152 * f(c[1]) + 0.0722 * f(c[2]);
}
function pageColour(pal) {
  const c = [pal.vivid, pal.accent].filter(h => /^#[0-9a-f]{6}$/i.test(h || '')).map(rgbOf)
    .sort((a, b) => chroma(b) - chroma(a))[0];
  if (!c || chroma(c) < 0.15) return GOLD;
  let [h, sat, l] = toHsl(c), out = c;
  for (; l < 0.95 && luminance(out) < 0.3; l += 0.02) out = fromHsl(h, sat, l);
  return '#' + out.map(v => ('0' + v.toString(16)).slice(-2)).join('');
}
function toHsl(c) {
  const [r, g, b] = c.map(v => v / 255), max = Math.max(r, g, b), min = Math.min(r, g, b), l = (max + min) / 2;
  if (max === min) return [0, 0, l];
  const d = max - min, s = l > 0.5 ? d / (2 - max - min) : d / (max + min);
  const h = max === r ? (g - b) / d + (g < b ? 6 : 0) : max === g ? (b - r) / d + 2 : (r - g) / d + 4;
  return [h / 6, s, l];
}
function fromHsl(h, s, l) {
  const q = l < 0.5 ? l * (1 + s) : l + s - l * s, p = 2 * l - q;
  const f = t => {
    t = (t + 1) % 1;
    return t < 1 / 6 ? p + (q - p) * 6 * t : t < 1 / 2 ? q : t < 2 / 3 ? p + (q - p) * (2 / 3 - t) * 6 : p;
  };
  return [f(h + 1 / 3), f(h), f(h - 1 / 3)].map(v => Math.round(v * 255));
}
const trackKey = p => p && p.track ? (p.track.id || p.track.title + '/' + (p.track.album && p.track.album.name)) : null;

function onPlayer(p) {
  const before = player;
  player = p;
  t0 = performance.now();
  const t = p.track, key = trackKey(p);
  document.documentElement.style.setProperty('--vivid', pageColour(p.palette || {}));
  document.body.classList.toggle('paused', p.state !== 'playing');

  $('nptitle').textContent = t ? t.title : 'Nothing playing';
  $('npartist').textContent = t && t.artist ? t.artist.name : '';
  $('npalbum').textContent = t && t.album ? t.album.name + (t.year ? ' · ' + t.year : '') : '';
  $('minititle').textContent = t ? t.title : 'Nothing playing';
  $('miniartist').textContent = t && t.artist ? t.artist.name : '';
  const ppIcon = ic(p.state === 'playing' ? 'pause' : 'play');
  $('pp').innerHTML = ppIcon;
  $('minipp').innerHTML = ppIcon;
  /* A station picks what plays next itself */
  ['prev', 'next'].forEach(b => { $(b).disabled = !t || !!p.station; });
  ['shuffle', 'repeat'].forEach(b => { $(b).disabled = !!p.station; });
  $('npeyebrow').textContent = p.station ? 'Radio \u00b7 ' + p.station.name : 'Now playing';
  $('shuffle').classList.toggle('act', !!p.shuffle);
  $('repeat').classList.toggle('act', p.repeat !== 'off');
  $('repeat').innerHTML = ic('rep') + (p.repeat === 'one' ? '<span class="one">1</span>' : '');
  $('repeat').title = 'Repeat: ' + p.repeat;
  if (p.volume && !dragging) {
    $('vol').value = volLevel(p.volume.db);
    $('voldb').textContent = p.volume.db + ' dB';
  }
  $('n-queue').textContent = p.queue && p.queue.length ? num(p.queue.length) : '';
  $('qcount').textContent = p.queue && p.queue.length ? num(p.queue.length - p.queue.position - 1) + ' to come' : '';

  if (key !== lastTrack) {
    const art = (t && t.art) || null;
    if (art !== lastArt) {
      setArt($('npart'), art, 'large');
      setArt($('miniart'), art, 'small');
      backdrop(art);
      lastArt = art;
    }
    if (lastTrack !== undefined && key) trackChanged(t);
    lastTrack = key;
    titleBar();
    markPlaying();
  }
  if (!before || !p.queue || !before.queue || before.queue.position !== p.queue.position
      || before.queue.length !== p.queue.length || key !== trackKey(before)) {
    upNext();
    if (currentView === 'queue') route();
  }
  tick();
  pipUpdate();
}

function backdrop(art) {
  const bd = $('bd'), layer = document.createElement('div');
  if (art) layer.style.backgroundImage = 'url("' + art + '?size=medium")';
  layer.style.opacity = 0;
  bd.appendChild(layer);
  requestAnimationFrame(() => { layer.style.opacity = 1; });
  while (bd.children.length > 2) bd.firstChild.remove();
}

function position() {
  if (!player || !player.track) return 0;
  let at = player.position_ms || 0;
  if (player.state === 'playing') at += performance.now() - t0;
  return Math.min(at, player.track.duration_ms || at);
}

function tick() {
  const t = player && player.track, at = position(), len = t ? t.duration_ms : 0;
  const pct = len ? (100 * at / len) + '%' : '0';
  $('npbar').style.width = pct;
  $('minibarpos').style.width = pct;
  $('nppos').textContent = mmss(at);
  $('nplen').textContent = t ? '-' + mmss(len - at) : '0:00';
}
setInterval(tick, 250);

let upToken = 0;
async function upNext() {
  const box = $('upnext'), token = ++upToken;
  if (!player || !player.queue || !player.queue.length) { box.innerHTML = ''; return; }
  try {
    const r = await get('/queue/items?offset=' + (player.queue.position + 1) + '&limit=50');
    if (token !== upToken) return;
    box.innerHTML = r.items.map(it => {
      const t = it.track;
      return '<div class="q" data-jump="' + it.position + '">' + artHtml(t.art, 'small') +
        '<div><b>' + esc(t.title) + '</b><small>' + esc(t.artist ? t.artist.name : '') + '</small></div></div>';
    }).join('');
  } catch (e) {
    setTimeout(() => { if (token === upToken) upNext(); }, 2000);
  }
}

function markPlaying() {
  const id = player && player.track && player.track.id;
  document.querySelectorAll('.tr[data-track]').forEach(row => {
    const on = !!id && row.dataset.track === id;
    if (on === row.classList.contains('now')) return;
    row.classList.toggle('now', on);
    const n = row.querySelector('.num');
    if (n) n.innerHTML = on ? '<span class="eq"><i></i><i></i><i></i></span>' : esc(n.dataset.n);
  });
}

/* Playing and queueing */

function local() { localUntil = Date.now() + 4000; }
async function act(fn, done) {
  try { await fn(); if (done) note(done); } catch (e) { note(e.message); }
}
function play(source, startTrack, shuffle) {
  local();
  const body = { source };
  if (startTrack) body.start = { track: startTrack };
  if (shuffle) body.shuffle = true;
  return act(() => send('PUT', '/queue', body));
}
const enqueue = (source, where) => act(() => send('POST', '/queue/items', { source, position: where }),
  where === 'next' ? 'Plays next' : 'Added to the queue');
const patch = body => act(() => send('PATCH', '/player', body));

$('pp').onclick = $('minipp').onclick = e => {
  e.stopPropagation();
  if (!player) return;
  local();
  patch({ state: player.state === 'playing' ? 'paused' : 'playing' });
};
$('prev').onclick = () => { local(); act(() => send('POST', '/player/previous')); };
$('next').onclick = () => { local(); act(() => send('POST', '/player/next')); };
$('shuffle').onclick = () => player && patch({ shuffle: !player.shuffle });
$('repeat').onclick = () => {
  if (!player) return;
  const order = ['off', 'all', 'one'], i = order.indexOf(player.repeat);
  patch({ repeat: order[(i + 1) % order.length] });
};
$('seek').onclick = e => {
  const t = player && player.track;
  if (!t || !t.duration_ms) return;
  const r = e.currentTarget.getBoundingClientRect();
  const ms = Math.round(t.duration_ms * Math.min(1, Math.max(0, (e.clientX - r.left) / r.width)));
  player.position_ms = ms;
  t0 = performance.now();
  tick();
  patch({ position_ms: ms });
};
/* The slider is the iPod's volume bar, 0 to 1000 along Rockbox's curve:
 * the cube root of the gain across the range, so the two match */
function volLevel(db) {
  const v = player.volume, lo = Math.pow(10, (v.min_db - v.max_db) / 60);
  return Math.round(1000 * (Math.pow(10, (db - v.max_db) / 60) - lo) / (1 - lo));
}
function volDb(level) {
  const v = player.volume, lo = Math.pow(10, (v.min_db - v.max_db) / 60), step = v.step_db || 1;
  const db = 60 * Math.log10(level / 1000 * (1 - lo) + lo) + v.max_db;
  return Math.min(v.max_db, Math.max(v.min_db, Math.round(db / step) * step));
}
$('vol').oninput = e => {
  if (!player || !player.volume) return;
  dragging = true;
  $('voldb').textContent = volDb(Number(e.target.value)) + ' dB';
};
$('vol').onchange = e => {
  dragging = false;
  if (player && player.volume) patch({ volume_db: volDb(Number(e.target.value)) });
};
document.addEventListener('keydown', e => {
  if (e.code !== 'Space' || /INPUT|TEXTAREA|BUTTON|SELECT/.test(e.target.tagName)) return;
  e.preventDefault();
  $('pp').click();
});

/* The views */

const view = $('view');
let currentView = '', viewToken = 0;

function head(title, count, extra) {
  return '<div class="head"><h2>' + esc(title) + '</h2>' + (count != null ? '<span class="c">' + num(count) + '</span>' : '') + (extra || '') + '</div>';
}
function problem(e, again) {
  if (e.type === 'library-loading') {
    view.innerHTML = '<div class="empty">The iPod is loading its library. This page tries again by itself.</div>';
    setTimeout(() => { if (again === viewToken) route(); }, 5000);
  } else {
    view.innerHTML = '<div class="empty">' + esc(e.message) + '</div>';
  }
}

/* Pages of a collection as the list scrolls: load(offset) gives a page,
 * render(item, index) its HTML */
function pager(box, load, render, alive) {
  const token = viewToken, more = document.createElement('div');
  alive = alive || (() => token === viewToken);
  let offset = 0, total = Infinity, busy = false;
  more.className = 'more';
  box.after(more);
  async function next() {
    if (busy || offset >= total || !alive()) return;
    busy = true;
    try {
      const r = await load(offset);
      if (!alive()) return;
      total = r.total;
      box.insertAdjacentHTML('beforeend', r.items.map((it, i) => render(it, offset + i)).join(''));
      offset += r.items.length;
      if (!r.items.length) total = offset;
      markPlaying();
    } catch (e) {
      if (alive()) problem(e, token);
      return;
    } finally { busy = false; }
    if (offset >= total) { more.remove(); return; }
    const main = $('main').getBoundingClientRect(), at = more.getBoundingClientRect();
    if (at.top < main.bottom + 600) next();
  }
  new IntersectionObserver((es, io) => {
    if (!alive()) io.disconnect();
    else if (es.some(e => e.isIntersecting)) next();
  }, { root: $('main'), rootMargin: '600px' }).observe(more);
  next();
}

function albumTile(a) {
  return '<div class="tile" data-href="#album/' + a.id + '">' +
    artHtml(a.art, 'medium', '<button class="play" title="Play" data-play=\'' + JSON.stringify({ type: 'album', id: a.id }) + '\'>' + ic('play') + '</button>') +
    '<div class="tt">' + esc(a.title || 'Untitled') + '</div><div class="ta">' + esc(a.artist ? a.artist.name : '') + (a.year ? ' · ' + a.year : '') + '</div></div>';
}

function trackRow(t, n, withArt, context, extra) {
  const id = t.id || '';
  return '<div class="tr' + (withArt ? ' withart' : '') + '" data-track="' + esc(id) + '"' +
    (context ? ' data-ctx=\'' + esc(JSON.stringify(context)) + '\'' : '') + '>' +
    '<span class="num" data-n="' + esc(n) + '">' + esc(n) + '</span>' + (withArt ? artHtml(t.art, 'small') : '') +
    '<span class="ti">' + esc(t.title) + '</span><span class="sub">' + esc(t.artist ? t.artist.name : '') + '</span>' +
    '<span class="dur">' + (t.duration_ms ? mmss(t.duration_ms) : '') + '</span>' + (extra || '<span></span>') + '</div>';
}

const SORTS = [['name', 'A–Z'], ['artist', 'Artist'], ['year', 'Year'], ['played', 'Recently played']];
let albumSort = store('sort') || 'name';

function vAlbums() {
  const sorts = '<div class="sort">' + SORTS.map(s => '<button data-sort="' + s[0] + '" class="' + (s[0] === albumSort ? 'on' : '') + '">' + s[1] + '</button>').join('') + '</div>';
  view.innerHTML = head('Albums', null, sorts) + '<div class="pad"><div class="grid" id="grid"></div></div>';
  const order = albumSort === 'played' ? '&order=desc' : albumSort === 'year' ? '&order=desc' : '';
  pager($('grid'), o => get('/albums?sort=' + albumSort + order + '&offset=' + o + '&limit=100'), albumTile);
}

async function vAlbum(id) {
  const token = viewToken;
  try {
    const [a, tr] = await Promise.all([get('/albums/' + id), get('/albums/' + id + '/tracks?limit=500')]);
    if (token !== viewToken) return;
    const total = tr.items.reduce((s, t) => s + (t.duration_ms || 0), 0);
    const discs = new Set(tr.items.map(t => t.disc || 1)).size > 1;
    const src = JSON.stringify({ type: 'album', id: a.id });
    view.innerHTML = '<div class="ahead">' + artHtml(a.art, 'large') + '<div class="tx"><div class="eyebrow">Album</div><h2>' + esc(a.title) + '</h2>' +
      '<div class="by"><a href="#artist/' + a.artist.id + '">' + esc(a.artist.name) + '</a>' + (a.year ? ' · ' + a.year : '') +
      ' · ' + tr.total + ' songs, ' + Math.round(total / 60000) + ' min</div>' +
      '<div class="acts"><button class="btn pri" data-play=\'' + src + '\'>' + ic('play') + 'Play</button>' +
      '<button class="btn" data-shuffle=\'' + src + '\'>' + ic('shuf') + 'Shuffle</button>' +
      '<button class="btn" data-next=\'' + src + '\'>' + ic('playnext') + 'Play next</button>' +
      '<button class="btn" data-last=\'' + src + '\'>' + ic('add') + 'Add to queue</button></div></div></div>' +
      '<div class="rows"><div class="tr h"><span>#</span><span>Title</span><span class="sub">Artist</span><span class="dur">Time</span><span></span></div>' +
      tr.items.map(t => trackRow(t, (discs ? (t.disc || 1) + '-' : '') + (t.number || ''), false, { type: 'album', id: a.id })).join('') + '</div>' +
      '<div id="albumnotes"></div>';
    markPlaying();
    notesInto($('albumnotes'), '/albums/' + a.id + '/notes', 'Liner notes', { album: a, tracks: tr.items }, token);
  } catch (e) { if (token === viewToken) problem(e, token); }
}

/* The list stays as it is from one artist to the next, its place and its
 * covers with it: only the highlight and the pane change */
let artistSel = null;
async function vArtists(sel) {
  const token = viewToken;
  let list = $('alist');
  artistSel = sel;
  if (list) {
    list.querySelectorAll('a.on').forEach(a => a.classList.remove('on'));
    const cur = sel && list.querySelector('a[href="#artist/' + sel + '"]');
    if (cur) cur.classList.add('on');
    $('apane').scrollTop = 0;
    if (!sel) $('apane').innerHTML = '<div class="empty">Choose an artist.</div>';
  } else {
    view.innerHTML = '<div class="arts"><div class="alist" id="alist"></div><div id="apane"><div class="empty">Choose an artist.</div></div></div>';
    list = $('alist');
    let letter = '';
    pager(list, o => get('/artists?offset=' + o + '&limit=200'), a => {
      const first = (a.name || '#').replace(/^the\s+/i, '').charAt(0).toUpperCase();
      const l = first !== letter ? '<div class="l">' + esc(first) + '</div>' : '';
      letter = first;
      return l + '<a href="#artist/' + a.id + '" class="' + (a.id === artistSel ? 'on' : '') + '">' + artHtml(a.portrait || a.art, 'small') +
        '<span>' + esc(a.name) + '<small>' + a.album_count + ' album' + (a.album_count === 1 ? '' : 's') + '</small></span></a>';
    }, () => list.isConnected);
  }
  if (!sel) return;
  try {
    const [a, al] = await Promise.all([get('/artists/' + sel), get('/albums?artist=' + sel + '&sort=year&limit=500')]);
    if (token !== viewToken) return;
    const src = JSON.stringify({ type: 'artist', id: a.id });
    $('apane').innerHTML = head(a.name, null, '<div class="sort"><button class="btn pri" data-play=\'' + src + '\'>' + ic('play') + 'Play</button>' +
      '<button class="btn" data-shuffle=\'' + src + '\'>' + ic('shuf') + 'Shuffle</button></div>') +
      '<div class="pad"><div class="grid">' + al.items.map(albumTile).join('') + '</div></div><div id="artistnotes"></div>';
    notesInto($('artistnotes'), '/artists/' + a.id + '/bio', 'Biography', { artist: a }, token);
  } catch (e) { if (token === viewToken) $('apane').innerHTML = '<div class="empty">' + esc(e.message) + '</div>'; }
}

function vSongs() {
  view.innerHTML = head('Songs', null) + '<div class="rows"><div id="songs"></div></div>';
  pager($('songs'), o => get('/tracks?offset=' + o + '&limit=200'),
    (t, i) => trackRow(t, i + 1, true, t.album ? { type: 'album', id: t.album.id } : null));
}

async function vQueue() {
  const token = viewToken;
  try {
    const q = await get('/queue');
    if (token !== viewToken) return;
    view.innerHTML = head('Queue', q.length, '<div class="sort">' +
      '<button class="btn" id="qshuffle">' + ic('shuf') + 'Shuffle</button>' +
      '<button class="btn" id="qsave">' + ic('save') + 'Save as playlist</button>' +
      '<button class="btn" id="qclear">' + ic('trash') + 'Clear</button></div>') +
      '<div class="rows"><div id="qrows"></div></div>';
    $('qshuffle').onclick = () => act(() => send('PATCH', '/queue', { order: 'shuffled' }), 'Shuffled');
    $('qclear').onclick = () => act(() => send('DELETE', '/queue/items'), 'Cleared, but for the track playing');
    $('qsave').onclick = () => {
      const name = prompt('Name the playlist');
      if (name) act(() => send('POST', '/playlists', { name, source: { type: 'queue' } }), 'Saving the playlist');
    };
    pager($('qrows'), o => get('/queue/items?offset=' + o + '&limit=100'), it => {
      const row = trackRow(it.track, it.position + 1, true, null,
        '<button class="ib x" title="Remove" data-remove="' + it.position + '">' + ic('x') + '</button>');
      return row.replace('<div class="tr', '<div data-jump="' + it.position + '" class="tr' + (it.position === q.position ? ' now' : ''));
    });
  } catch (e) { if (token === viewToken) problem(e, token); }
}

function playlistId(href) { return href.split('/playlists/')[1]; }

/* The Playlists screen's rows as the iPod shows them, each a set of
 * buttons that play, then the saved playlists */
const playBtn = (name, source, sub, on) =>
  '<button class="mix' + (on ? ' on' : '') + '" data-play=\'' + esc(JSON.stringify(source)) + '\'>' + ic('play') +
  '<span>' + esc(name) + (sub ? '<small>' + esc(sub) + '</small>' : '') + '</span></button>';

async function mixRow(row) {
  if (row.source) return playBtn(row.name, row.source);
  const r = await get(row.href.replace(API, '') + (row.id === 'radio' ? '' : '?limit=200'));
  return r.items.map(it => {
    if (it.type === 'station') return playBtn(it.name, { type: 'station', id: it.id }, it.frequency_mhz + ' MHz', it.playing);
    if (it.source) return playBtn(it.name, it.source);
    return playBtn(it.name, { type: it.type, id: it.id });
  }).join('');
}

function plRow(p) {
  const src = esc(JSON.stringify({ type: 'playlist', id: p.id }));
  return '<div class="tr" data-href="#playlist/' + esc(playlistId(p.href)) + '"><span class="num">' + ic('list') + '</span><span class="ti">' + esc(p.name) +
    '</span><span class="sub">' + (p.built ? (p.kept_up_to_date ? 'Built, kept up to date' : 'Built') : '') +
    '</span><span class="dur"></span><button class="ib x" title="Play" data-play=\'' + src + '\'>' + ic('play') + '</button></div>';
}

async function vPlaylists() {
  const token = viewToken;
  view.innerHTML = head('Playlists', null) + '<div id="mixes"></div><div class="sect">Saved playlists</div><div class="rows"><div id="plrows"></div></div>';
  try {
    const [rows, saved] = await Promise.all([get('/mixes').catch(() => ({ items: [] })), get('/playlists?limit=500')]);
    if (token !== viewToken) return;
    saved.items.sort((a, b) => a.name.localeCompare(b.name, undefined, { sensitivity: 'base', numeric: true }));
    $('plrows').innerHTML = saved.items.length ? saved.items.map(plRow).join('') : '<div class="empty">No saved playlists yet.</div>';
    const parts = await Promise.all(rows.items.map(row => mixRow(row).catch(() => '')));
    if (token !== viewToken) return;
    /* A row that plays at once, On Repeat, needs no heading over itself */
    $('mixes').innerHTML = rows.items.map((row, i) => !parts[i] ? '' :
      (row.source ? '<div class="mixes first">' : '<div class="sect">' + esc(row.name) + '</div><div class="mixes">') + parts[i] + '</div>').join('');
  } catch (e) { if (token === viewToken) problem(e, token); }
}

async function vPlaylist(id) {
  const token = viewToken;
  try {
    const p = await get('/playlists/' + id);
    if (token !== viewToken) return;
    const src = JSON.stringify({ type: 'playlist', id: p.id });
    view.innerHTML = '<div class="ahead"><div class="tx"><div class="eyebrow">' + (p.built ? 'Built playlist' : 'Playlist') + '</div><h2>' + esc(p.name) + '</h2>' +
      '<div class="by">' + p.track_count + ' songs' + (p.built && p.kept_up_to_date ? ', kept up to date' : '') + '</div>' +
      (p.rules ? '<p class="rules">' + esc(p.rules) + '</p>' : '') +
      '<div class="acts"><button class="btn pri" data-play=\'' + esc(src) + '\'>' + ic('play') + 'Play</button>' +
      '<button class="btn" data-shuffle=\'' + esc(src) + '\'>' + ic('shuf') + 'Shuffle</button>' +
      '<button class="btn" data-last=\'' + esc(src) + '\'>' + ic('add') + 'Add to queue</button>' +
      '<button class="btn" id="pldel">' + ic('trash') + 'Delete</button></div></div></div><div class="rows"><div id="pltracks"></div></div>';
    $('pldel').onclick = async () => {
      if (!confirm('Delete the playlist ' + p.name + '?')) return;
      await act(() => send('DELETE', '/playlists/' + id), 'Deleted');
      location.hash = '#playlists';
    };
    pager($('pltracks'), o => get('/playlists/' + id + '/tracks?offset=' + o + '&limit=200'),
      it => trackRow(it.track, it.position + 1, true, { type: 'playlist', id: p.id, at: it.position }));
  } catch (e) { if (token === viewToken) problem(e, token); }
}

async function vSearch(q) {
  const token = viewToken;
  if (q.length < 2) { view.innerHTML = '<div class="empty">Type at least two letters.</div>'; return; }
  view.innerHTML = '<div class="empty">Searching…</div>';
  try {
    const r = await get('/search?q=' + encodeURIComponent(q) + '&limit=12');
    if (token !== viewToken) return;
    let html = head('“' + q + '”', null);
    if (r.artists.items.length)
      html += '<div class="sect">Artists</div><div class="pad"><div class="alist">' + r.artists.items.map(a =>
        '<a href="#artist/' + a.id + '">' + artHtml(a.portrait || a.art, 'small') + '<span>' + esc(a.name) + '<small>' + a.album_count + ' albums</small></span></a>').join('') + '</div></div>';
    if (r.albums.items.length)
      html += '<div class="sect">Albums</div><div class="pad"><div class="grid">' + r.albums.items.map(albumTile).join('') + '</div></div>';
    if (r.tracks.items.length)
      html += '<div class="sect">Songs</div><div class="rows">' + r.tracks.items.map((t, i) =>
        trackRow(t, i + 1, true, t.album ? { type: 'album', id: t.album.id } : null)).join('') + '</div>';
    if (!r.artists.items.length && !r.albums.items.length && !r.tracks.items.length)
      html += '<div class="empty">Nothing on the iPod matches.</div>';
    view.innerHTML = html;
    markPlaying();
  } catch (e) { if (token === viewToken) problem(e, token); }
}

/* Each grid takes as many columns as keep a cover no wider than the art
 * cache's grid size allows, and its covers grow to fill the row */
const TILE_MAX = 168, TILE_GAP = 18;
const gridSizer = new ResizeObserver(es => es.forEach(e => {
  const n = Math.max(1, Math.ceil((e.contentRect.width + TILE_GAP) / (TILE_MAX + TILE_GAP)));
  e.target.style.gridTemplateColumns = 'repeat(' + n + ', minmax(0, 1fr))';
}));
new MutationObserver(() => view.querySelectorAll('.grid:not([data-sized])').forEach(g => {
  g.dataset.sized = '1';
  gridSizer.observe(g);
})).observe(view, { childList: true, subtree: true });

/* Liner notes and biographies: the page's Markdown drawn with the marks the
 * player draws. The list pieces ({{tracks}} and the like) are left out with
 * the heading above them, since the album and artist pages show those; the
 * album's details fill the others. A [Name] that is an artist or album in
 * the library links to its page, and any other stays plain text. */

const LIST_PIECES = /^\{\{\s*(albums|tracks|mentions|pages|played|contents)\b[^}]*\}\}$/i;

/* A name as links match it: no case, accents or punctuation, and "Beatles,
 * The" or "Gadd, Steve" turned round */
function nameKey(s) {
  s = String(s || '').normalize('NFD').replace(/[\u0300-\u036f]/g, '').toLowerCase();
  const comma = s.match(/^([^,]+),\s*([^,]+)$/);
  if (comma) s = comma[2] + ' ' + comma[1];
  return s.replace(/&/g, ' and ').replace(/[^a-z0-9]+/g, ' ').replace(/^the /, '').trim();
}

/* The album's details for {{year}} and the rest; a piece it lacks is left
 * out with a " · " beside it */
function fillPieces(line, ctx) {
  const value = (name, args) => {
    const a = ctx.album, n = name.toLowerCase();
    if (n === 'artist') return a ? a.artist && a.artist.name : ctx.artist && ctx.artist.name;
    if (n === 'album') return a && a.title;
    if (n === 'year') return a && a.year ? (/format=decade/.test(args) ? Math.floor(a.year / 10) * 10 + 's' : String(a.year)) : '';
    if (n === 'genre') return a && a.genre && a.genre.name;
    if (n === 'tracks.count') return ctx.tracks ? String(ctx.tracks.length) : '';
    if (n === 'track') {
      const num = (args.match(/number=(\d+)/) || [])[1], disc = (args.match(/disc=(\d+)/) || [])[1] || '1';
      const t = num && !/album=/.test(args) && (ctx.tracks || []).find(x => String(x.number) === num && String(x.disc || 1) === disc);
      return t ? t.title : '';
    }
    return '';
  };
  return line.replace(/(\s*\u00b7\s*)?\{\{\s*([\w.]+)\s*(?::([^}|]*))?((?:\|[^}]*)?)\}\}(\s*\u00b7\s*)?/g,
    (all, before, name, colon, args, after) => {
      const v = value(name, (colon ? 'x=' + colon : '') + args);
      return v ? (before || '') + v + (after || '') : (before && after ? ' \u00b7 ' : '');
    });
}

/* The text of a line with its marks: **bold**, *dim*, `code`, and links,
 * each link a placeholder until its name is looked up */
function inlineMarks(text, links) {
  let s = esc(text);
  s = s.replace(/\[([^\]]+)\]\(([^)]*)\)|\[([^\]]+)\]/g, (all, label, addr, bare) => {
    if (label != null) {
      addr = addr.replace(/^&lt;|&gt;$/g, '').replace(/%20/g, ' ');
      if (/^[a-z]+:\/\//i.test(addr)) return label;
      const folder = (addr.match(/^(People|Albums)\//) || [])[1];
      links.push({ name: addr.split('/').pop(), kind: folder === 'People' ? 'artist' : folder === 'Albums' ? 'album' : '' });
      return '\u0001' + (links.length - 1) + '\u0002' + label + '\u0003';
    }
    const q = bare.match(/^(.*?)\s*\((album|person|track|section)\)$/i);
    const name = q ? q[1] : bare, kind = q ? q[2].toLowerCase() : '';
    if (kind === 'track' || kind === 'section') return name;
    links.push({ name, kind: kind === 'person' ? 'artist' : kind });
    return '\u0001' + (links.length - 1) + '\u0002' + name.replace(/\s*\([^)]*\)$/, '') + '\u0003';
  });
  return s.replace(/`([^`]+)`/g, '$1').replace(/\*\*([^*]+)\*\*/g, '<b>$1</b>').replace(/\*([^*]+)\*/g, '<span class="dim">$1</span>');
}

function notesHtml(md, ctx, links) {
  let lines = md.replace(/\r/g, '').replace(/<!--[\s\S]*?-->/g, '').split('\n');
  if (lines[0] && lines[0].trim() === '---') {
    const end = lines.indexOf('---', 1);
    lines = lines.slice(end > 0 ? end + 1 : 1);
  }
  const out = [];
  let pendingHead = null;
  const flushHead = () => { if (pendingHead !== null) { out.push(pendingHead); pendingHead = null; } };
  for (const raw of lines) {
    const line = raw.replace(/\s+$/, '');
    if (LIST_PIECES.test(line.trim())) { pendingHead = null; continue; }
    const filled = fillPieces(line, ctx);
    let m;
    if (!filled.trim()) { flushHead(); out.push('<div class="gap"></div>'); continue; }
    if ((m = filled.match(/^(#{1,6})\s+(.*)$/))) {
      flushHead();
      pendingHead = '<h4 class="h' + Math.min(m[1].length, 3) + '">' + inlineMarks(m[2], links) + '</h4>';
      continue;
    }
    flushHead();
    if ((m = filled.match(/^>\s?(.*)$/))) out.push('<blockquote>' + inlineMarks(m[1], links) + '</blockquote>');
    else if ((m = filled.match(/^(\s*)[-*+]\s+(.*)$/))) out.push('<div class="li" style="--lvl:' + Math.floor(m[1].length / 2) + '"><span>\u2022</span><span>' + inlineMarks(m[2], links) + '</span></div>');
    else if ((m = filled.match(/^(\s*)(\d+)\.\s+(.*)$/))) out.push('<div class="li" style="--lvl:' + Math.floor(m[1].length / 2) + '"><span>' + m[2] + '.</span><span>' + inlineMarks(m[3], links) + '</span></div>');
    else if (/^\s*---+\s*$/.test(filled)) out.push('<hr>');
    else out.push('<p>' + inlineMarks(filled, links) + '</p>');
  }
  /* One gap however many blank lines, none at the ends or above a heading */
  return out.join('').replace(/(<div class="gap"><\/div>)+/g, '<div class="gap"></div>')
    .replace(/<div class="gap"><\/div>(?=<h4)/g, '').replace(/^<div class="gap"><\/div>|<div class="gap"><\/div>$/g, '');
}

/* Each distinct name looked up once, a few at a time: an artist, else an
 * album ("Artist - Album", or a title alone) */
const linkCache = new Map();
async function resolveLink(l) {
  const key = l.kind + ':' + nameKey(l.name);
  if (linkCache.has(key)) return linkCache.get(key);
  const job = (async () => {
    const dash = l.name.match(/^(.+?)\s+-\s+(.+)$/), want = nameKey(l.name);
    const title = dash && l.kind !== 'artist' ? dash[2] : l.name;
    const r = await get('/search?q=' + encodeURIComponent(title.slice(0, 60)) + '&limit=8');
    if (l.kind !== 'album' && !dash) {
      const a = r.artists.items.find(x => nameKey(x.name) === want);
      if (a) return '#artist/' + a.id;
    }
    if (l.kind !== 'artist') {
      const t = nameKey(title), by = dash ? nameKey(dash[1]) : null;
      const al = r.albums.items.find(x => nameKey(x.title) === t && (!by || nameKey(x.artist && x.artist.name) === by));
      if (al) return '#album/' + al.id;
    }
    return null;
  })().catch(() => null);
  linkCache.set(key, job);
  return job;
}

async function notesInto(box, url, heading, ctx, token) {
  try {
    const page = await get(url);
    const r = await fetch(page.text_href);
    if (!r.ok || token !== viewToken) return;
    const links = [];
    const html = notesHtml(await r.text(), ctx, links);
    if (!html || token !== viewToken) return;
    box.innerHTML = '<div class="sect">' + esc(heading) + '</div><div class="notes">' +
      html.replace(/\u0001(\d+)\u0002([^\u0003]*)\u0003/g, '<span data-link="$1">$2</span>') + '</div>';
    const names = links.slice(0, 80);
    for (let i = 0; i < names.length; i += 4) {
      const hrefs = await Promise.all(names.slice(i, i + 4).map(resolveLink));
      if (token !== viewToken) return;
      hrefs.forEach((h, j) => {
        if (!h) return;
        box.querySelectorAll('[data-link="' + (i + j) + '"]').forEach(el => {
          const a = document.createElement('a');
          a.href = h;
          a.innerHTML = el.innerHTML;
          el.replaceWith(a);
        });
      });
    }
  } catch (e) { /* no notes: nothing shown */ }
}

/* Clicks in the views: play, queue, open, jump, remove */
view.addEventListener('click', e => {
  const el = e.target.closest('[data-play],[data-shuffle],[data-next],[data-last],[data-remove],[data-sort],[data-jump],[data-track],[data-href]');
  if (!el) return;
  const d = el.dataset;
  if (d.play) { e.stopPropagation(); play(JSON.parse(d.play)); }
  else if (d.shuffle) play(JSON.parse(d.shuffle), null, true);
  else if (d.next) enqueue(JSON.parse(d.next), 'next');
  else if (d.last) enqueue(JSON.parse(d.last), 'last');
  else if (d.remove) { e.stopPropagation(); act(() => send('DELETE', '/queue/items/' + d.remove)).then(() => setTimeout(route, 600)); }
  else if (d.sort) { albumSort = d.sort; store('sort', albumSort); route(); }
  else if (d.jump != null) jump(Number(d.jump));
  else if (d.track) {
    const ctx = d.ctx ? JSON.parse(d.ctx) : null;
    if (ctx && ctx.type === 'album') play(ctx, d.track);
    else if (ctx && ctx.type === 'playlist') play({ type: 'playlist', id: ctx.id }, d.track);
    else if (d.track) play({ type: 'track', id: d.track });
  } else if (d.href) location.hash = d.href;
});
$('upnext').addEventListener('click', e => {
  const q = e.target.closest('[data-jump]');
  if (q) jump(Number(q.dataset.jump));
});
function jump(pos) { local(); patch({ queue_position: pos }); }

/* Routing */

function route() {
  const h = decodeURIComponent(location.hash.slice(1)) || 'albums';
  const [name, ...rest] = h.split('/');
  const arg = rest.join('/');
  currentView = name;
  viewToken++;
  const nav = name === 'album' || name === 'search' ? 'albums' : name === 'artist' ? 'artists' : name === 'playlist' ? 'playlists' : name;
  document.querySelectorAll('#nav a,#chips a').forEach(a => a.classList.toggle('on', a.dataset.v === nav));
  $('main').scrollTop = 0;
  document.body.classList.remove('sheet');
  switch (name) {
    case 'album': vAlbum(arg); break;
    case 'artists': vArtists(null); break;
    case 'artist': vArtists(arg); break;
    case 'songs': vSongs(); break;
    case 'queue': vQueue(); break;
    case 'playlists': vPlaylists(); break;
    case 'playlist': vPlaylist(encodeURIComponent(arg)); break;
    case 'search': vSearch(arg); break;
    default: currentView = 'albums'; vAlbums();
  }
}
window.addEventListener('hashchange', route);

let searchTimer = 0;
$('q').addEventListener('input', e => {
  clearTimeout(searchTimer);
  const q = e.target.value.trim();
  searchTimer = setTimeout(() => {
    if (q.length >= 2) location.hash = '#search/' + encodeURIComponent(q);
    else if (currentView === 'search') location.hash = '#albums';
  }, 250);
});

async function refreshCounts() {
  try {
    const lib = await get('/library');
    $('n-albums').textContent = num(lib.album_count);
    $('n-artists').textContent = num(lib.artist_count);
    const t = await get('/tracks?limit=1');
    $('n-songs').textContent = num(t.total);
  } catch (e) { /* the counts wait for the library */ }
}

/* Page settings and the toast */

const settings = Object.assign({ toast: true, secs: 6, whenOpen: false, title: true }, store('settings') || {});
const panelHidden = () => $('body').classList.contains('nopanel');

function renderSettings() {
  const sw = (key, label) => '<div class="opt">' + label + '<button class="sw" role="switch" aria-checked="' + !!settings[key] + '" data-key="' + key + '"></button></div>';
  $('settings').innerHTML = '<h4>Page settings</h4><p>Saved in this browser. Each computer keeps its own.</p>' +
    sw('toast', 'Show the track when it changes') +
    '<div class="opt">For<span class="seg">' + [3, 6, 10, 20].map(s => '<button data-secs="' + s + '" class="' + (s === settings.secs ? 'on' : '') + '">' + s + ' s</button>').join('') + '</span></div>' +
    sw('whenOpen', 'Also with Now Playing showing') +
    sw('title', 'The track in the window title');
}
$('settings').addEventListener('click', e => {
  const b = e.target.closest('[data-key],[data-secs]');
  if (!b) return;
  if (b.dataset.key) settings[b.dataset.key] = !settings[b.dataset.key];
  else settings.secs = Number(b.dataset.secs);
  store('settings', settings);
  renderSettings();
  titleBar();
});
$('gear').onclick = e => { e.stopPropagation(); $('settings').hidden = !$('settings').hidden; };
document.addEventListener('click', e => {
  if (!$('settings').hidden && !e.target.closest('#settings')) $('settings').hidden = true;
});

function titleBar() {
  const t = player && player.track;
  document.title = settings.title && t ? t.title + (t.artist ? ' — ' + t.artist.name : '') : 'PodBox';
}

function trackChanged(t) {
  if (!settings.toast || Date.now() < localUntil || pipActive()) return;
  const narrow = matchMedia('(max-width:719px)').matches;
  if (!panelHidden() && !settings.whenOpen && !narrow) return;
  const box = $('toast');
  box.innerHTML = '<span class="cd" style="animation-duration:' + settings.secs + 's"></span>' + artHtml(t.art, 'small') +
    '<div class="tx"><small class="eyebrow">Now playing</small><b>' + esc(t.title) + '</b><small>' +
    esc((t.artist ? t.artist.name : '') + (t.album ? ' · ' + t.album.name : '')) + '</small></div>' +
    '<button class="ib" id="tnext" title="Next">' + ic('next') + '</button>';
  box.hidden = false;
  box.querySelector('.cd').addEventListener('animationend', () => { box.hidden = true; });
  $('tnext').onclick = () => $('next').click();
}

/* A short message in the toast's place */
let noteTimer = 0;
function note(text) {
  const box = $('toast');
  box.innerHTML = '<div class="tx"><b>' + esc(text) + '</b></div>';
  box.hidden = false;
  clearTimeout(noteTimer);
  noteTimer = setTimeout(() => { box.hidden = true; }, 3000);
}

function setPanel(hidden) {
  $('body').classList.toggle('nopanel', hidden);
  $('npopen').hidden = !hidden;
  store('panelHidden', hidden);
}
$('nphide').onclick = () => {
  if (document.body.classList.contains('sheet')) document.body.classList.remove('sheet');
  else setPanel(true);
};
$('npopen').onclick = () => setPanel(false);
$('minibar').onclick = () => document.body.classList.add('sheet');

/* Disk Mode */

$('disk').onclick = async () => {
  try {
    await send('PUT', '/device/mode', { mode: 'disk' });
    showDisk();
  } catch (e) { note(e.message); }
};

function showDisk() {
  if (diskMode) return;
  diskMode = true;
  $('veil').hidden = false;
  if (streamCtl) streamCtl.abort();
  let gone = false;
  const poll = setInterval(async () => {
    try {
      const r = await fetch(API + '/device', { cache: 'no-store', signal: AbortSignal.timeout(1500) });
      if (r.ok && gone) { clearInterval(poll); location.reload(); }
    } catch (e) { gone = true; }
  }, 2000);
}

/* The device */

async function device() {
  try {
    const d = await get('/device');
    const name = d.model.replace(/^Apple /, '').replace(/\/.*$/, '');
    $('model').textContent = name;
    $('devname').textContent = name;
    $('devmeta').textContent = 'podbox.local' + (d.disk ? ' · ' + (d.disk.free_kib / 1048576).toFixed(0) + ' GB free' : '');
    const b = $('batt');
    b.querySelector('i').style.width = Math.max(4, Math.min(100, d.battery.level)) * 0.18 + 'px';
    b.classList.toggle('charging', d.battery.charging);
    b.title = 'Battery ' + d.battery.level + '%' + (d.battery.charging ? ', charging' : '');
  } catch (e) { /* asked again in a minute */ }
}
setInterval(() => { if (connected) device(); }, 60000);

/* The mini player: Now Playing drawn on a canvas, played as a silent video
 * in the browser's picture-in-picture window, which stays above other
 * windows. Its buttons are the Media Session's actions. */

/* Drawn in a 480 x 240 space onto a smaller canvas. The window keeps the
 * video's shape, and Chrome holds it to a least height, so a wider card
 * makes a wider window. */
const PIP_W = 480, PIP_H = 240, PIP_ART = 184, PIP_SCALE = 0.75;
let pipCanvas = null, pipVideo = null, pipTimer = 0, pipCover = null, pipCoverUrl = null;
let pipBlur = null;

const pipActive = () => !!pipVideo && (document.pictureInPictureElement === pipVideo
  || pipVideo.webkitPresentationMode === 'picture-in-picture');

/* Text cut to a width, with an ellipsis */
function pipFit(g, s, w) {
  if (g.measureText(s).width <= w) return s;
  while (s.length && g.measureText(s + '\u2026').width > w) s = s.slice(0, -1);
  return s.replace(/\s+$/, '') + '\u2026';
}

/* The title on two lines at most, broken between words */
function pipWrap(g, s, w) {
  if (g.measureText(s).width <= w) return [s];
  const words = s.split(/\s+/);
  let first = '';
  while (words.length && g.measureText(first ? first + ' ' + words[0] : words[0]).width <= w)
    first = first ? first + ' ' + words.shift() : words.shift();
  return first ? [first, pipFit(g, words.join(' '), w)] : [pipFit(g, s, w)];
}

/* The cover shrunk to a few pixels: stretched back up, it is the blurred
 * backdrop, in a browser whose canvas has no blur filter too */
function pipBlurOf(img) {
  const c = document.createElement('canvas');
  c.width = c.height = 6;
  c.getContext('2d').drawImage(img, 0, 0, 6, 6);
  return c;
}

/* The cover centred in the card's height, and beside it the text and the
 * progress bar as one block centred on the cover */
function pipDraw() {
  if (!pipCanvas) return;
  const g = pipCanvas.getContext('2d'), t = player && player.track;
  const colour = getComputedStyle(document.documentElement).getPropertyValue('--vivid').trim() || GOLD;
  const font = '"Noto Sans", system-ui, -apple-system, "Segoe UI", sans-serif';
  const top = (PIP_H - PIP_ART) / 2, x = top + PIP_ART + 24, w = PIP_W - x - top;

  g.setTransform(PIP_SCALE, 0, 0, PIP_SCALE, 0, 0);
  g.textBaseline = 'middle';
  g.fillStyle = '#15181f';
  g.fillRect(0, 0, PIP_W, PIP_H);
  if (pipCover) {
    g.imageSmoothingEnabled = true;
    g.imageSmoothingQuality = 'high';
    g.drawImage(pipBlur, -PIP_W * 0.1, (PIP_H - PIP_W * 1.2) / 2, PIP_W * 1.2, PIP_W * 1.2);
    g.fillStyle = 'rgba(0,0,0,.5)';
    g.fillRect(0, 0, PIP_W, PIP_H);
    g.drawImage(pipCover, top, top, PIP_ART, PIP_ART);
  } else {
    g.fillStyle = '#2a2e38';
    g.fillRect(top, top, PIP_ART, PIP_ART);
  }

  /* Each line: its text, font, colour and height */
  const lines = [];
  g.font = '600 28px ' + font;
  pipWrap(g, t ? t.title : 'Nothing playing', w).forEach(s => lines.push([s, '600 28px ', '#fff', 34]));
  if (t && t.artist) lines.push([t.artist.name, '24px ', colour, 31]);
  const sub = !connected ? 'iPod not connected' : player && player.station ? 'Radio \u00b7 ' + player.station.name
    : (t && t.album ? t.album.name : '');
  if (sub) lines.push([sub, '20px ', '#c8c8c8', 27]);
  const timed = !!(t && t.duration_ms), barH = timed ? 46 : 0;
  let y = top + (PIP_ART - lines.reduce((n, l) => n + l[3], 0) - barH) / 2;
  lines.forEach(([text, f, c, h]) => {
    g.font = f + font;
    g.fillStyle = c;
    g.fillText(pipFit(g, text, w), x, y + h / 2);
    y += h;
  });
  if (timed) {
    const at = position();
    y += 14;
    g.fillStyle = 'rgba(255,255,255,.25)';
    g.fillRect(x, y, w, 6);
    g.fillStyle = colour;
    g.fillRect(x, y, w * Math.min(1, at / t.duration_ms), 6);
    y += 6 + 8 + 9;
    g.font = '18px ' + font;
    g.fillStyle = '#c8c8c8';
    g.fillText(mmss(at), x, y);
    const left = '-' + mmss(t.duration_ms - at);
    g.fillText(left, x + w - g.measureText(left).width, y);
  }
}

/* The cover, the drawing and the Media Session, from the player */
function pipUpdate() {
  if (!pipActive()) return;
  const t = player && player.track, url = t && t.art ? t.art + '?size=large' : '';
  if (url !== pipCoverUrl) {
    pipCoverUrl = url;
    pipCover = null;
    if (url) {
      const img = new Image();
      img.onload = () => { if (pipCoverUrl === url) { pipCover = img; pipBlur = pipBlurOf(img); pipDraw(); } };
      img.src = url;
    }
  }
  if ('mediaSession' in navigator) {
    const ms = navigator.mediaSession, radio = !!(player && player.station);
    ms.metadata = t ? new MediaMetadata({ title: t.title, artist: t.artist ? t.artist.name : '',
      album: t.album ? t.album.name : '', artwork: url ? [{ src: url, sizes: '300x300', type: 'image/bmp' }] : [] }) : null;
    ms.playbackState = player && player.state === 'playing' ? 'playing' : 'paused';
    ms.setActionHandler('nexttrack', radio ? null : () => $('next').click());
    ms.setActionHandler('previoustrack', radio ? null : () => $('prev').click());
  }
  pipDraw();
}

/* The video is playing before the button is pressed: Safari opens the
 * window only from the click itself, with nothing awaited first */
function pipPrepare() {
  pipCanvas = document.createElement('canvas');
  pipCanvas.width = Math.round(PIP_W * PIP_SCALE);
  pipCanvas.height = Math.round(PIP_H * PIP_SCALE);
  pipVideo = document.createElement('video');
  pipVideo.id = 'pipvideo';
  pipVideo.muted = true;
  pipVideo.playsInline = true;
  pipVideo.autoplay = true;
  document.body.appendChild(pipVideo);
  pipDraw();
  pipVideo.srcObject = pipCanvas.captureStream(4);
  pipVideo.play().catch(() => {});
  const left = () => {
    if (pipActive()) return;
    clearInterval(pipTimer);
    $('pip').classList.remove('act');
  };
  pipVideo.addEventListener('leavepictureinpicture', left);
  pipVideo.addEventListener('webkitpresentationmodechanged', left);
  if ('mediaSession' in navigator) {
    const set = state => () => { if (player && player.state !== state) $('pp').click(); };
    navigator.mediaSession.setActionHandler('play', set('playing'));
    navigator.mediaSession.setActionHandler('pause', set('paused'));
  }
}

function pipStarted() {
  $('pip').classList.add('act');
  pipCoverUrl = null;
  pipUpdate();
  clearInterval(pipTimer);
  pipTimer = setInterval(pipDraw, 500);
}

function pipOpen() {
  const v = pipVideo;
  if (pipActive()) {
    if (document.pictureInPictureElement) document.exitPictureInPicture().catch(() => {});
    else v.webkitSetPresentationMode('inline');
    return;
  }
  pipDraw();
  v.play().catch(() => {});
  if (v.requestPictureInPicture && document.pictureInPictureEnabled) {
    v.requestPictureInPicture().then(pipStarted, () => note('The browser would not open the mini player.'));
  } else {
    v.webkitSetPresentationMode('picture-in-picture');
    setTimeout(() => { if (pipActive()) pipStarted(); else note('The browser would not open the mini player.'); }, 500);
  }
}

const pipVideoTest = document.createElement('video');
const pipSupported = !!HTMLCanvasElement.prototype.captureStream
  && ((document.pictureInPictureEnabled && pipVideoTest.requestPictureInPicture)
      || (pipVideoTest.webkitSupportsPresentationMode && pipVideoTest.webkitSupportsPresentationMode('picture-in-picture')));
$('pip').hidden = !pipSupported;
if (pipSupported) {
  pipPrepare();
  $('pip').onclick = pipOpen;
}

/* Start */

fillIcons(document);
$('searchicon').innerHTML = ic('search');
$('gear').innerHTML = ic('gear');
$('npopen').innerHTML = ic('note');
$('retry').onclick = () => stream();
renderSettings();
if (store('panelHidden')) setPanel(true);
route();
refreshCounts();
get('/player').then(p => { if (!player) onPlayer(p); }).catch(() => {});
stream();
