// The dashboard's behaviour. It reads /stats.json every 3 seconds and redraws.
// Every change is a request such as /allow?d=example.com (see src/app/routes.h).

// ============================== settings ==============================
const REFRESH_MS = 3000;
const HISTORY_REFRESH_MS = 60000;    // the board adds a point every 5 minutes
const ACTIVITY_REFRESH_MS = 3000; // 15000;
const TOP_REFRESH_MS = 15000;
const LIVE_POINTS = 200;             // 10 minutes of 3-second readings
const rowsPerPage = () => matchMedia('(max-width: 620px), (pointer: coarse) and (max-height: 500px)').matches ? 5 : 10;
// The board refuses changes without this header, which other websites cannot send.
const HEADERS = { 'X-Requested-With': 'c3-adblock' };
// Time zones offered: [label, the board's spelling, the browser's name].
const ZONES = [
  ['US Eastern', 'EST5EDT,M3.2.0,M11.1.0', 'America/New_York'],
  ['US Central', 'CST6CDT,M3.2.0,M11.1.0', 'America/Chicago'],
  ['US Mountain', 'MST7MDT,M3.2.0,M11.1.0', 'America/Denver'],
  ['US Arizona', 'MST7', 'America/Phoenix'],
  ['US Pacific', 'PST8PDT,M3.2.0,M11.1.0', 'America/Los_Angeles'],
  ['Alaska', 'AKST9AKDT,M3.2.0,M11.1.0', 'America/Anchorage'],
  ['Hawaii', 'HST10', 'Pacific/Honolulu'],
  ['Atlantic', 'AST4ADT,M3.2.0,M11.1.0', 'America/Halifax'],
  ['Mexico City', 'CST6', 'America/Mexico_City'],
  ['Bogota, Lima', '<-05>5', 'America/Bogota'],
  ['Sao Paulo, Buenos Aires', '<-03>3', 'America/Sao_Paulo'],
  ['UTC', 'UTC0', 'UTC'],
  ['UK, Ireland', 'GMT0BST,M3.5.0/1,M10.5.0', 'Europe/London'],
  ['Central Europe', 'CET-1CEST,M3.5.0,M10.5.0/3', 'Europe/Paris'],
  ['Eastern Europe', 'EET-2EEST,M3.5.0/3,M10.5.0/4', 'Europe/Athens'],
  ['India', 'IST-5:30', 'Asia/Kolkata'],
  ['China', 'CST-8', 'Asia/Shanghai'],
  ['Japan', 'JST-9', 'Asia/Tokyo'],
  ['Sydney', 'AEST-10AEDT,M10.1.0,M4.1.0/3', 'Australia/Sydney'],
];
const DAYS = ['Sun', 'Mon', 'Tue', 'Wed', 'Thu', 'Fri', 'Sat'];
const BAN = 0, BLOCK = 1, ALLOW = 2; // rule actions
// Why a lookup ended as it did, in the board's order (see Outcome in domain_rules.h).
const WHY = ['Allowed', 'Allowed · paused', 'Allowed · your list', 'Allowed · by rule', 'Allowed · family filter',
  'Safe search', 'Blocked · family filter', 'Blocked · blocklist', 'Blocked · your list', 'Blocked · rule', 'Blocked · banned'];
const FAMILY_BLOCKED = WHY.indexOf('Blocked · family filter');
const SAFE_SEARCH = 1, FAMILY = 2;   // group filter switches

// ============================== helpers ===============================
const $ = id => document.getElementById(id);
const number = n => n.toLocaleString();
const escapes = { '&': '&amp;', '<': '&lt;', '>': '&gt;', '"': '&quot;', "'": '&#39;' };
// Anything that came from the network goes through esc() before it becomes HTML.
const esc = s => String(s).replace(/[&<>"']/g, c => escapes[c]);
const query = encodeURIComponent;

// How long ago, in the largest whole unit: 45s, 3m, 2h, 5d, 2w, 1mo.
function ago(seconds) {
  const units = [[2592000, 'mo'], [604800, 'w'], [86400, 'd'], [3600, 'h'], [60, 'm']];
  const unit = units.find(u => seconds >= u[0]);
  return unit ? Math.floor(seconds / unit[0]) + unit[1] : seconds + 's';
}
const dateText = epoch => new Date(epoch * 1000).toLocaleString([], { month: 'short', day: 'numeric', hour: 'numeric', minute: '2-digit' });

// ============================== requests ==============================
// Runs work with its controls disabled, so nothing can be started twice.
async function busy(controls, work) {
  controls.forEach(c => c.disabled = true);
  try { await work(); } finally { controls.forEach(c => c.disabled = false); }
}

// Every change goes through here. Tables redraw while a request runs, which
// would re-enable their buttons, so a URL still in flight is also refused.
const inFlight = new Set();
async function act(urls, button) {
  const all = [].concat(urls), key = all.join();
  if (!all.length || inFlight.has(key)) return;
  inFlight.add(key);
  await busy([button], async () => {
    try {
      for (const url of all) {                        // one at a time: the board is small
        const response = await fetch(url, { headers: HEADERS });
        if (!response.ok) { alert('✗ ' + await response.text()); break; }
      }
      document.querySelectorAll('tbody').forEach(body => delete body.shown);
      await load();
    } finally {
      inFlight.delete(key);
    }
  });
}
const actionButton = (url, label) => `<button data-u="${esc(url)}">${label}</button>`;
// Any element with data-u="/some/url" performs that change when clicked.
document.addEventListener('click', e => {
  const url = e.target.dataset.u;
  if (url) act(url, e.target);
});
function onClick(id, handler) {
  $(id).addEventListener('click', e => handler(e.target));
}

// ============================== tables ================================
const pages = {};
// What the search box holds. Tables keep only the rows that mention it, and cards without it hide.
let searchText = '';
// A row's words; of a drop-down, only the chosen entry.
const textOf = row => row.replace(/<select[^>]*>(.*?)<\/select>/gs, (_, options) => (options.match(/ selected>([^<]*)/) || [])[1] || '')
  .replace(/<[^>]*>/g, ' ').toLowerCase();
function filterCards() {
  let shown = 0;
  document.querySelectorAll('section.on .panel').forEach(card => {
    const copy = card.cloneNode(true);
    copy.querySelectorAll('select, thead, .pager, td.mut').forEach(part => part.remove());
    const row = card.querySelector('tbody td:first-child:not(.mut)');     // its tables are filtered already
    card.hidden = !!searchText && !row && !copy.textContent.toLowerCase().includes(searchText);
    if (!card.hidden) shown++;
  });
  $('no-match').hidden = !searchText || shown > 0;
  drawHistory();                 // a chart that was hidden has lost its width
}
// Draws one page of rows, with Prev/Next under any table that has some.
function showRows(id, allRows, emptyText) {
  const table = $(id);
  // Redrawing would close an open drop-down inside the table.
  if (table.contains(document.activeElement) && document.activeElement.tagName === 'SELECT') return;

  const rows = searchText ? allRows.filter(row => textOf(row).includes(searchText)) : allRows;
  const size = rowsPerPage();
  const last = Math.max(0, Math.ceil(rows.length / size) - 1);
  const page = pages[id] = Math.min(pages[id] || 0, last);
  // Unchanged rows are left alone, so a click is never lost to a redraw.
  const body = table.tBodies[0];
  const content = rows.slice(page * size, (page + 1) * size).join('') || `<tr><td class=mut>${searchText ? 'nothing matches' : emptyText}</td></tr>`;
  if (body.shown !== content) {
    body.innerHTML = body.shown = content;
    const names = table.tHead ? [...table.tHead.rows[0].cells].map(cell => cell.textContent) : [];
    for (const row of body.rows) [...row.cells].forEach((cell, i) => cell.dataset.label = names[i] || '');
  }

  drawPager(table, rows.length, page, last, step => { pages[id] += step; load(); });
}
// Prev, the position and Next, under whatever `above` is; nothing when there is nothing to page.
function drawPager(above, count, page, last, turn) {
  let bar = $(above.id + '-pager');
  if (!bar) {
    bar = document.createElement('div');
    bar.id = above.id + '-pager';
    bar.className = 'pager';
    above.after(bar);
  }
  bar.onclick = e => { const step = Number(e.target.dataset.step); if (step) turn(step); };
  const html = !count ? '' :
    `<button data-step=-1 ${page ? '' : 'disabled'}>Prev</button>
     <span class=mut>${page + 1} / ${last + 1} (${count})</span>
     <button data-step=1 ${page < last ? '' : 'disabled'}>Next</button>`;
  if (bar.dataset.html !== html) { bar.dataset.html = html; bar.innerHTML = html; }
}

// The latest /stats.json answer, shared by the drawing functions below.
let stats = { clients: [], groups: [], rules: [] };
const deviceName = device => device.name || device.ip;
// Names, groups and rules follow the hardware address, which an absent device has not told us.
const identified = device => !!device.mac && device.mac !== '00:00:00:00:00:00';

// ============================== graphs ================================
// Redrawing under a mouse pointer is rude. A touch screen keeps :hover after a tap, so it does not count.
const pointedAt = box => box.matches(':hover') && matchMedia('(hover: hover)').matches;
// A small line graph. points: [{time, value}], value null = nothing to show.
function drawGraph(id, points, { min, max, unit }) {
  const box = $(id);
  if (pointedAt(box)) return;
  const known = points.filter(p => p.value !== null);
  if (known.length < 2) {
    box.innerHTML = '<div class=mut>Appears about 10 minutes after the board starts.</div>';
    return;
  }
  const W = 420, H = 130, LEFT = 30, RIGHT = 8, TOP = 8, BOTTOM = 16;
  // A given range is the usual one; it stretches so no reading is ever drawn off the graph.
  const values = known.map(p => p.value);
  const low = min === undefined ? Math.floor(Math.min(...values) - 2) : Math.min(min, ...values);
  const high = max === undefined ? Math.ceil(Math.max(...values) + 2) : Math.max(max, ...values);
  const start = points[0].time, end = points[points.length - 1].time;
  const x = time => LEFT + (W - LEFT - RIGHT) * (time - start) / (end - start || 1);
  const y = value => TOP + (H - TOP - BOTTOM) * (1 - (value - low) / (high - low || 1));
  const clock = time => new Date(time).toLocaleTimeString([], { hour: 'numeric', minute: '2-digit' });

  let path = '', drawing = false;
  for (const p of points) {
    if (p.value === null) { drawing = false; continue; }
    path += (drawing ? 'L' : 'M') + x(p.time).toFixed(1) + ' ' + y(p.value).toFixed(1);
    drawing = true;
  }
  const gridLines = [low, (low + high) / 2, high].map(v =>
    `<line class=grid x1=${LEFT} x2=${W - RIGHT} y1=${y(v)} y2=${y(v)} />
     <text x=${LEFT - 4} y=${y(v) + 3} text-anchor=end>${Math.round(v)}</text>`).join('');
  const latest = known[known.length - 1];
  const describe = p => `${clock(p.time)}: ${p.value.toFixed(1)} ${unit}`;

  box.innerHTML =
    `<svg viewBox="0 0 ${W} ${H}" role=img aria-label="Latest ${describe(latest)}">
       ${gridLines}
       <path class=series d="${path}" />
       <circle class=dot r=4 cx=${x(latest.time)} cy=${y(latest.value)} />
       <text x=${LEFT} y=${H - 3}>${clock(start)}</text>
       <text x=${W - RIGHT} y=${H - 3} text-anchor=end>${clock(end)}</text>
     </svg>
     <div class="mut readout">Point at the graph to read a value.</div>`;

  // Hover or touch: move the dot to the nearest point and say what it is.
  const svg = box.querySelector('svg');
  svg.onpointermove = e => {
    const area = svg.getBoundingClientRect();
    const at = (e.clientX - area.left) * W / area.width;
    const nearest = known.reduce((a, b) => Math.abs(x(b.time) - at) < Math.abs(x(a.time) - at) ? b : a);
    const dot = svg.querySelector('.dot');
    dot.setAttribute('cx', x(nearest.time));
    dot.setAttribute('cy', y(nearest.value));
    box.querySelector('.readout').textContent = describe(nearest);
  };
}

// Readings kept by this page only, so they cost the board nothing.
const live = { signal: [] };
function keepReading(series, value) {
  series.push({ time: Date.now(), value });
  if (series.length > LIVE_POINTS) series.shift();
}

// An analog dial: named colour segments and a needle. It is built once and then only the
// needle moves, so it glides. bands: [{to, kind, label}] ascending, starting at min.
function dial(id, { value, min, max, bands, tick, text }) {
  const box = $(id);
  const CX = 130, CY = 118, R = 82;
  const share = v => Math.min(1, Math.max(0, (v - min) / (max - min)));     // 0 = far left
  const point = (degreesRound, radius) => {
    const rad = degreesRound * Math.PI / 180;
    return [(CX - radius * Math.cos(rad)).toFixed(1), (CY - radius * Math.sin(rad)).toFixed(1)];
  };
  const key = bands.map(b => tick(b.to) + b.label).join();
  if (box.dataset.key !== key) {
    box.dataset.key = key;
    let from = min;
    const segments = bands.map(b => {
      const a = 180 * share(from), z = 180 * share(b.to), middle = (a + z) / 2;
      from = b.to;
      const [x, y] = point(middle, 100);
      const anchor = middle < 75 ? 'end' : middle > 105 ? 'start' : 'middle';
      const edge = b.to < max ? `<text class=tick x=${point(z, 49)[0]} y=${point(z, 49)[1]}>${tick(b.to)}</text>` : '';
      return `<path class="band ${b.kind}" d="M${point(a + 1, R).join(' ')}A${R} ${R} 0 0 1 ${point(z - 1, R).join(' ')}" />
        <text x=${x} y=${y} text-anchor=${anchor}>${b.label}</text>${edge}`;
    }).join('');
    const ticks = Array.from({ length: 21 }, (_, i) =>
      `<path class=notch d="M${point(i * 9, i % 5 ? 68 : 64).join(' ')}L${point(i * 9, 71).join(' ')}" />`).join('');
    box.innerHTML = `<svg class=gauge viewBox="0 0 260 178" role=img>${segments}${ticks}
      <g class=pointer><path class=needle d="M${CX - 73} ${CY}L${CX} ${CY - 5}L${CX + 15} ${CY - 3}A3 3 0 0 1 ${CX + 15} ${CY + 3}L${CX} ${CY + 5}Z" />
        <circle class=hub cx=${CX} cy=${CY} r=10 /><circle class=pin cx=${CX} cy=${CY} r=3.500 /></g>
      <text class=value x=${CX} y=157></text><text class=word x=${CX} y=174></text></svg>`;
  }
  // The band the needle is in lights up, and names itself under the number.
  const at = Math.max(0, bands.findIndex(b => value < b.to));
  const band = value >= max ? bands.length - 1 : at;
  box.querySelectorAll('.band').forEach((path, i) => path.classList.toggle('lit', i === band));
  const [figure, word = ''] = text.split(' · ');
  box.querySelector('.needle').style.transform = `rotate(${180 * share(value)}deg)`;
  box.querySelector('.value').textContent = figure;
  const label = box.querySelector('.word');
  label.textContent = word;
  label.setAttribute('class', 'word ' + bands[band].kind);
  box.querySelector('.pointer').setAttribute('class', 'pointer ' + bands[band].kind);      // the needle wears the band's colour
  box.querySelector('svg').setAttribute('aria-label', text);
}
function pie(id, part, whole) {
  const percent = Math.min(100, 100 * part / (whole || 1));
  $(id).innerHTML = `<div class=pie role=img aria-label="${part} of ${whole}"
    style="background:conic-gradient(var(--series) ${percent}%, var(--soft) 0)"><span>${Math.round(percent)}%</span></div>`;
}

// The clock hour a column covers, e.g. "Tue 3 PM – 4 PM". `ago` is 0 for this hour.
function hourText(ago) {
  const start = new Date();
  start.setMinutes(0, 0, 0);
  start.setHours(start.getHours() - ago);
  const hour = date => date.toLocaleTimeString([], { hour: 'numeric' });
  const day = start.toLocaleDateString([], { weekday: 'short' });
  return `${day} ${hour(start)} – ${ago ? hour(new Date(start.getTime() + 3600000)) : 'now'}`;
}
const columnText = (n, ago) => `${hourText(ago)}: ${n} lookups`;

// One column per hour. The invisible full-height box makes short columns easy to point at.
function columns(counts, most, width, height) {
  const slot = width / counts.length;
  return counts.map((n, i) => {
    const tall = n ? Math.max(2, n / most * height) : 1;
    const x = (i * slot).toFixed(1), wide = (slot - 1).toFixed(1);
    return `<g class=hour data-text="${columnText(n, counts.length - 1 - i)}"><title>${columnText(n, counts.length - 1 - i)}</title>
      <rect class=hit x=${x} y=0 width=${slot.toFixed(1)} height=${height} />
      <rect class="${n ? 'column' : 'base'}" x=${x} y=${(height - tall).toFixed(1)} width=${wide} height=${tall.toFixed(1)} /></g>`;
  }).join('');
}
// Every device is drawn against the same number: the busiest hour of any of them.
const busiestHour = () => Math.max(1, ...activity.devices.flatMap(d => d.n));
const smallColumns = counts => `<svg class=bars viewBox="0 0 120 26" width=120 height=26 role=img
  aria-label="Up to ${Math.max(...counts)} lookups an hour">${columns(counts, busiestHour(), 120, 26)}</svg>`;
// The device page's chart: a scale up the side, clock hours along the bottom.
function bigColumns(counts) {
  const most = Math.max(4, ...counts);
  const lines = [most, Math.round(most / 2), 0].map(v => {
    const y = 8 + 120 * (1 - v / most);
    return `<line x1=34 x2=600 y1=${y} y2=${y} /><text x=28 y=${y + 4} text-anchor=end>${v}</text>`;
  }).join('');
  const slot = 566 / counts.length;
  const hours = counts.map((_, i) => {
    if ((counts.length - 1 - i) % 4) return '';               // label every fourth column
    const time = new Date(Date.now() - (counts.length - 1 - i) * 3600000);
    const last = i === counts.length - 1;                     // keep its label inside the chart
    return `<text x=${last ? 600 : (34 + slot * (i + .5)).toFixed(1)} y=143 text-anchor=${last ? 'end' : 'middle'}>${time.toLocaleTimeString([], { hour: 'numeric' })}</text>`;
  }).join('');
  return `<svg class=axis viewBox="0 0 600 146" role=img aria-label="Busiest hour: ${Math.max(...counts)} lookups">
    ${lines}<g transform="translate(34 8)">${columns(counts, most, 566, 120)}</g>${hours}</svg>
    <div class="mut readout">Point at a column to see its hour.</div>`;
}

let activity = { devices: [] };
let activityLoaded = 0;
const countsFor = ip => (activity.devices.find(d => d.ip === ip) || {}).n;
async function loadActivity() {
  if (!$('t-devices').classList.contains('on') || Date.now() - activityLoaded < ACTIVITY_REFRESH_MS) return;
  activity = await (await fetch('/activity.json')).json();
  activityLoaded = Date.now();
}

let historyLoaded = 0;
let history24 = null;                // the last /history.json answer: {step, age, points: [[blocked, allowed]]}
async function loadGraphs() {
  if (Date.now() - historyLoaded < HISTORY_REFRESH_MS) return;
  history24 = await (await fetch('/history.json')).json();
  historyLoaded = Date.now();
  drawHistory();
  drawTrends();
}
// The board's 5-minute samples added up by clock hour, oldest first, 24 columns.
function hourlyHistory() {
  const newest = historyLoaded - history24.age * 1000;
  const thisHour = new Date(newest).setMinutes(0, 0, 0);
  const hours = Array.from({ length: 24 }, (_, i) => ({ time: thisHour - (23 - i) * 3600000, blocked: 0, allowed: 0 }));
  history24.points.forEach(([blocked, allowed], i) => {
    const time = newest - (history24.points.length - 1 - i) * history24.step * 1000;
    const hour = hours[23 - Math.ceil((thisHour - time) / 3600000)];
    if (hour) { hour.blocked += blocked; hour.allowed += allowed; }
  });
  return hours;
}
// Paired columns per hour. Drawn at the box's own width, so text stays readable on a phone.
function drawHistory() {
  const box = $('history-chart');
  if (!history24 || pointedAt(box)) return;
  const hours = hourlyHistory();
  const W = Math.max(280, box.clientWidth || 700), H = 240, LEFT = 38, TOP = 52, BOTTOM = 22;
  const most = Math.max(4, ...hours.map(h => Math.max(h.blocked, h.allowed)));
  const slot = (W - LEFT) / hours.length, wide = Math.max(2, slot * .32);
  const y = value => TOP + (H - TOP - BOTTOM) * (1 - value / most);
  const bar = (x, value, kind) => {
    const floor = H - BOTTOM, top = Math.min(y(value), floor - 2), r = Math.min(wide / 2, floor - top);   // zero keeps a stub
    return `<path class=${kind} d="M${x} ${floor}V${top + r}Q${x} ${top} ${x + wide / 2} ${top}Q${x + wide} ${top} ${x + wide} ${top + r}V${floor}Z" />`;
  };
  const grid = [0, .25, .5, .75, 1].map(part => {
    const value = Math.round(most * part);
    return `<line class=grid x1=${LEFT} x2=${W} y1=${y(value)} y2=${y(value)} /><text x=${LEFT - 6} y=${y(value) + 4} text-anchor=end>${value}</text>`;
  }).join('');
  const every = slot < 24 ? 6 : 3;
  const columns = hours.map((h, i) => {
    const x = LEFT + i * slot, hour = new Date(h.time).toLocaleTimeString([], { hour: 'numeric' });
    const label = (23 - i) % every ? '' : `<text x=${i === 23 ? W : x + slot / 2} y=${H - 6} text-anchor=${i === 23 ? 'end' : 'middle'}>${hour}</text>`;
    return `<g class="pair${i === 23 ? ' picked' : ''}" data-at=${(x + slot / 2) / W * 100} data-tip="${hour}: ${number(h.allowed)} allowed, ${number(h.blocked)} blocked">
      <rect x=${x} y=${TOP} width=${slot} height=${H - TOP - BOTTOM} fill=transparent />
      ${bar(x + slot / 2 - wide - 1, h.allowed, 'allowed')}${bar(x + slot / 2 + 1, h.blocked, 'blocked')}</g>${label}`;
  }).join('');
  box.innerHTML = `<svg viewBox="0 0 ${W} ${H}" height=${H} role=img aria-label="Allowed and blocked lookups per hour">${grid}${columns}</svg><div class=tip></div>
    ${hours.some(h => h.blocked || h.allowed) ? '' : '<div class=mut>No history yet. The board adds a point every 5 minutes.</div>'}`;
  showTip(box.querySelector('.picked'));
}
// The floating note over one hour of the history chart.
function showTip(pair) {
  if (!pair) return;
  const box = $('history-chart'), tip = box.querySelector('.tip');
  box.querySelectorAll('.pair').forEach(p => p.classList.toggle('picked', p === pair));
  tip.textContent = pair.dataset.tip;
  const half = tip.offsetWidth / 2, at = box.clientWidth * pair.dataset.at / 100;
  tip.style.left = Math.min(box.clientWidth - half, Math.max(half, at)) + 'px';
}
addEventListener('resize', drawHistory);          // turning a phone changes the width
$('history-chart').addEventListener('pointermove', e => showTip(e.target.closest('.pair')));

// A filled line with dashed guides, no scale: the shape of the last 24 hours.
function sparkline(id, values) {
  const step = 200 / (values.length - 1), most = Math.max(1, ...values);
  const line = values.map((v, i) => `${i ? 'L' : 'M'}${(i * step).toFixed(1)} ${(60 - 56 * v / most).toFixed(1)}`).join('');
  const marks = [25, 60, 95, 130, 165].map(x => `<line class=mark x1=${x} x2=${x} y1=0 y2=62 />`).join('');
  $(id).innerHTML = `<svg viewBox="0 0 200 62" preserveAspectRatio=none aria-hidden=true>
    ${marks}<path class=area d="${line}L200 62L0 62Z" /><path class=line d="${line}" /></svg>`;
}
// The last hour against the one before it. With no earlier hour to compare, say what there is.
function trend(id, values) {
  const sum = list => list.reduce((a, b) => a + b, 0);
  const now = sum(values.slice(-12)), before = sum(values.slice(-24, -12));
  const change = values.length >= 24 && before ? Math.round(100 * (now - before) / before) : now ? null : 0;
  const arrow = change > 0 ? '▲' : change < 0 ? '▼' : '●';
  $(id).textContent = change === null ? `● ${number(now)} last hour` : `${arrow} ${Math.abs(change)}% last hour`;
}
function drawTrends() {
  const blocked = history24.points.map(p => p[0]), all = history24.points.map(p => p[0] + p[1]);
  const coarse = values => values.reduce((out, v, i) => { if (i % 6) out[out.length - 1] += v; else out.push(v); return out; }, []);
  // A young board has little history: the missing hours are drawn as zero.
  const day = values => coarse(Array(Math.max(0, 288 - values.length)).fill(0).concat(values));
  sparkline('spark-blocked', day(blocked));
  sparkline('spark-lookups', day(all));
  trend('trend-blocked', blocked);
  trend('trend-lookups', all);
}
// Half a ring: the blocked share against everything else.
function donut(share, known) {
  const arc = (from, to, kind) => {
    const point = part => `${(130 - 100 * Math.cos(part * Math.PI)).toFixed(1)} ${(125 - 100 * Math.sin(part * Math.PI)).toFixed(1)}`;
    return to - from > .004 ? `<path class=${kind} d="M${point(from)}A100 100 0 0 1 ${point(to)}" />` : '';
  };
  $('share-donut').innerHTML = `<svg class=donut viewBox="0 0 260 134" role=img aria-label="${Math.round(share * 100)} percent blocked">
    ${known ? arc(0, share, 'part-blocked') + arc(share + .008, 1, 'part-allowed') : arc(0, 1, 'part-none')}
    <text class=big x=130 y=112>${(share * 100).toFixed(1)}%</text><text class=small x=130 y=130>blocked since restart</text></svg>`;
}
// Today's place in the week, then the rules with what each is doing.
function drawSchedule() {
  const today = DAYS.indexOf((stats.clock || '').split(' ')[0]);
  $('week').innerHTML = DAYS.map((day, i) => `<span class="${i === today ? 'today' : ''}">${day}</span>`).join('');
  const rules = [...stats.rules].sort((a, b) => b.on - a.on);
  $('schedule').innerHTML = rules.slice(0, 4).map(r => `<div class=event>
      <b>${esc(ruleName(r))} <span class="badge ${r.on ? 'live' : ''}">${ruleState(r)}</span></b>
      <div class=mut>${esc(targetName(r))} · ${esc(whenText(r))}</div></div>`).join('')
    + (rules.length > 4 ? `<div class=mut>${rules.length - 4} more under Rules.</div>` : '')
    || '<div class=mut>No rules yet.</div>';
}

// The ten most blocked domains in the board's lookup log.
let topLoaded = 0;
async function loadTop() {
  if (!$('t-overview').classList.contains('on') || Date.now() - topLoaded < TOP_REFRESH_MS) return;
  const lookups = await (await fetch('/queries.json')).json();
  topLoaded = Date.now();
  const times = new Map();
  for (const q of lookups) if (q.b) times.set(q.d, (times.get(q.d) || 0) + q.n);
  const top = [...times].sort((a, b) => b[1] - a[1]).slice(0, 10);
  drawTop('top-ring', 'top-list', top, 'blocked', 'Nothing blocked yet.');
}
// A ring split between the named counts, the total in its middle, and a colour key.
function drawTop(ringId, listId, top, unit, emptyText) {
  const sum = top.reduce((total, [, n]) => total + n, 0);
  let from = 0;
  const arcs = top.map(([, n], i) => {
    const size = 100 * n / sum, start = from;
    from += size;
    const drawn = top.length > 1 ? Math.max(.5, size - 1) : size;       // a gap between slices
    return `<circle class=s${i} r=40 cx=50 cy=50 pathLength=100 stroke-dasharray="${drawn} 100" stroke-dashoffset=${-start} />`;
  }).join('');
  $(ringId).innerHTML = `<svg class=ring viewBox="0 0 100 100" role=img aria-label="${sum} ${unit}">
    <circle class=track r=40 cx=50 cy=50 /><g transform="rotate(-90 50 50)">${arcs}</g>
    <text x=50 y=51>${number(sum)}</text><text class=small x=50 y=64>${unit}</text></svg>`;
  $(listId).innerHTML = top.map(([domain, n], i) =>
    `<li><i class=s${i}></i><span title="${esc(domain)}">${esc(domain)}</span><b>${number(n)}</b></li>`).join('')
    || `<li class=mut>${emptyText}</li>`;
}

// ============================== overview ==============================
function drawMemory() {
  const free = Math.round(stats.heap / 1024), total = Math.round(stats.totalRam / 1024);
  const word = free >= 40 ? 'healthy' : free >= 20 ? 'tight' : 'low';
  dial('memory-gauge', {
    value: free, min: 0, max: Math.max(120, free), tick: v => v + ' KB', text: `${free} KB free · ${word}`,
    bands: [{ to: 20, kind: 'hot', label: 'low' }, { to: 40, kind: 'warm', label: 'tight' },
      { to: Math.max(120, free), kind: 'good', label: 'healthy' }],
  });
  $('memory-note').textContent = `${total - free} of ${total} KB in use. Lowest free since restart: ${Math.round(stats.minHeap / 1024)} KB.`;
}
// Celsius or Fahrenheit, remembered by this browser. The bands are set in Celsius.
let fahrenheit = localStorage.getItem('unit') === 'F';
const degrees = celsius => fahrenheit ? Math.round((celsius * 9 / 5 + 32) * 10) / 10 : celsius;
const degreeUnit = () => fahrenheit ? '°F' : '°C';
$('unit-button').onclick = () => {
  fahrenheit = !fahrenheit;
  localStorage.setItem('unit', fahrenheit ? 'F' : 'C');
  drawTemperature();
};

function drawTemperature() {
  const t = stats.temp;
  const word = t < 60 ? 'normal' : t < 75 ? 'warm' : 'too hot';
  dial('temperature-gauge', {
    value: t, min: 0, max: 100, tick: v => degrees(v) + '°', text: `${degrees(t)} ${degreeUnit()} · ${word}`,
    bands: [{ to: 60, kind: 'good', label: 'normal' }, { to: 75, kind: 'warm', label: 'warm' }, { to: 100, kind: 'hot', label: 'hot' }],
  });
  $('unit-button').textContent = fahrenheit ? 'Show °C' : 'Show °F';
  $('temperature-note').textContent = `Inside the chip, not the room. Green below ${degrees(60)}, red from ${degrees(75)} ${degreeUnit()}.`;
}
function signalWord(dbm) {
  return dbm >= -55 ? ['Excellent', 4] : dbm >= -67 ? ['Good', 3] : dbm >= -75 ? ['Fair', 2] : ['Weak', 1];
}
function drawSignal() {
  const [word, lit] = signalWord(stats.rssi);
  $('signal-word').textContent = word;
  $('signal-bars').querySelectorAll('i').forEach((bar, i) => bar.classList.toggle('lit', i < lit));
  $('signal-dbm').textContent = stats.rssi + ' dBm.';
  $('signal-ap').textContent = stats.ap ? `Joined to access point ${stats.ap}, channel ${stats.channel}.` : '';
  keepReading(live.signal, stats.rssi);
  drawGraph('signal-chart', live.signal, { min: -90, max: -30, unit: 'dBm' });
}
function drawLoad() {
  pie('device-pie', stats.clients.length, stats.maxDevices);
  pie('peak-pie', stats.peakWaiting, stats.maxWaiting);
  $('device-count').textContent = `${stats.clients.length} of ${stats.maxDevices}`;
  $('peak-waiting').textContent = `${stats.peakWaiting} of ${stats.maxWaiting} waiting`;
}

function drawHealth() {
  const h = stats.health;
  const speed = h.replyMs < 50 ? 'fast' : h.replyMs < 150 ? 'fair' : 'slow';
  dial('reply-gauge', {
    value: h.replyMs, min: 0, max: 200, tick: v => v + ' ms',
    text: h.replyMs ? `${h.replyMs} ms · ${speed}` : 'no answers yet',
    bands: [{ to: 50, kind: 'good', label: 'fast' }, { to: 150, kind: 'warm', label: 'fair' }, { to: 200, kind: 'hot', label: 'slow' }],
  });
  const state = $('health-state');
  state.textContent = h.down ? 'not answering' : h.asked ? 'answering' : 'none yet';
  state.className = h.down ? 'b' : h.asked ? 'a' : '';
  $('health-lost').textContent = h.asked ? `${number(h.lost)} of ${number(h.asked)} (${(100 * h.lost / h.asked).toFixed(1)} %)` : 'none';
  $('health-restart').textContent = h.restart;
}
// What the rules are doing at this moment, in one line.
function rulesNow() {
  const running = stats.rules.filter(r => r.on);
  if (!running.length) return 'No rules running now.';
  const until = r => r.days && r.start !== r.end ? ' until ' + timeOfDay(r.end) : r.until ? ' until ' + dateText(r.until) : '';
  const shown = running.slice(0, 2).map(r => `${ruleName(r)} for ${targetName(r)}${until(r)}`);
  return 'Now: ' + shown.join(' · ') + (running.length > 2 ? ` · ${running.length - 2} more` : '');
}
// Why it was refused, as a small coloured label.
function whyBadge(why) {
  const text = (WHY[why] || 'Blocked').replace('Blocked · ', '');
  const kind = text === 'blocklist' ? 'list' : text === 'your list' ? 'own' : 'live';
  return `<span class="badge ${kind}">${text}</span>`;
}
function drawTopDevices() {
  const busiest = stats.clients.map(c => [deviceName(c), c.blocked + c.allowed])
    .filter(([, n]) => n).sort((a, b) => b[1] - a[1]).slice(0, 5);
  drawTop('device-ring', 'device-list-top', busiest, 'lookups', 'No lookups yet.');
}
function drawOverview() {
  const on = stats.blocking !== false;
  $('blockstate').dataset.on = on ? '1' : '0';
  $('blockdot').textContent = on ? '🛡️' : '⏸️';
  $('blockbar').classList.toggle('paused', !on);
  $('blockstate').textContent = on ? 'Blocking active' : stats.resumeIn > 0 ? `Paused — resumes in ${stats.resumeIn}s` : 'Paused';
  $('pause-button').textContent = on ? 'Pause' : 'Resume';
  $('pause-length').hidden = !on;

  const total = stats.blocked + stats.allowed;
  const share = total ? stats.blocked / total : 0;
  donut(share, total > 0);
  $('share').textContent = number(stats.blocked);
  $('total-blocked').textContent = number(stats.blocked);
  $('total-lookups').textContent = number(total);
  $('total-allowed').textContent = number(stats.allowed);
  $('domain-count').textContent = number(stats.domains);
  $('started').textContent = dateText(Date.now() / 1000 - stats.up);
  $('uptime').textContent = stats.uptime;
  drawSchedule();
  drawTopDevices();
  drawHistory();
  drawTemperature();
  drawMemory();
  drawSignal();
  drawLoad();
  drawHealth();
  $('rules-now').textContent = rulesNow();

  const names = Object.fromEntries(stats.clients.map(c => [c.ip, deviceName(c)]));
  showRows('recent-table', stats.recent.sort((a, b) => a.ago - b.ago).map(r =>
    `<tr><td>${esc(r.d)}</td><td>${esc(names[r.ip] || r.ip)}</td><td>${whyBadge(r.w)}</td><td>${r.n}</td><td>${ago(r.ago)}</td>
     <td class=end>${actionButton('/allow?d=' + query(r.d), 'Allow')}</td></tr>`), 'nothing blocked yet');
}

$('pause-button').onclick = e =>
  act($('blockstate').dataset.on === '1' ? '/pause?s=' + $('pause-length').value : '/resume', e.target);

// ============================== devices ===============================
function drawDevices() {
  const groupOptions = selected => '<option value=0>No group</option>' +
    stats.groups.map(g => `<option value=${g.id}${g.id === selected ? ' selected' : ''}>${esc(g.name)}</option>`).join('');

  const busiest = [...stats.clients].sort((a, b) => (b.blocked + b.allowed) - (a.blocked + a.allowed));
  $('activity-scale').textContent = `full height = ${busiestHour()} lookups.`;
  showRows('device-table', busiest.map(c => {
    const title = c.name ? `${esc(c.name)}<br><span class=mut>${c.ip}</span>` : c.ip;
    const held = c.banned || c.ruled;
    const tag = (c.bonus ? ` <span class=tag>BONUS ${Math.ceil(c.bonus / 60)} MIN</span>`
      : c.banned ? ' <span class=tag>BANNED</span>' : c.ruled ? ' <span class=tag>BLOCKED BY RULE</span>' : '') +
      (c.new ? ' <span class=tag>NEW</span>' : '');
    const bonus = c.bonus ? actionButton(`/bonus?mac=${c.mac}&m=0`, 'End bonus')
      : held && identified(c) ? actionButton(`/bonus?mac=${c.mac}&m=30`, '+30 min') : '';
    return `<tr><td>${title}${tag}</td>
      <td><select data-mac="${c.mac}" aria-label=Group ${identified(c) ? '' : 'disabled'}>${groupOptions(c.group)}</select></td>
      <td>${identified(c) ? c.mac : '<span class=mut>waiting for address</span>'}</td>
      <td class=b>${number(c.blocked)}</td>
      <td class=a>${number(c.allowed)}</td>
      <td>${countsFor(c.ip) ? smallColumns(countsFor(c.ip)) : ''}</td>
      <td class=end>
        <a class=btn href="#devices/${c.ip}">Activity</a>
        ${bonus}
        <button class=ban data-u="/ban?ip=${c.ip}">${c.banned ? 'Unban' : 'Ban'}</button>
        <button data-rename="${c.mac}" data-name="${esc(c.name)}" ${identified(c) ? '' : 'disabled title="Turn the device on first"'}>Name</button>
      </td></tr>`;
  }), 'no devices yet');
}

function drawNewDevices() {
  const fresh = stats.clients.filter(c => c.new);
  $('new-devices').hidden = !fresh.length;
  $('new-names').textContent = fresh.slice(0, 4).map(deviceName).join(', ') + (fresh.length > 4 ? '…' : '');
  $('new-count').textContent = fresh.length === 1 ? '1 new device' : fresh.length + ' new devices';
}
$('known-button').onclick = e => act('/known', e.target);

// "#devices/192.168.1.20" opens one device.
const openDevice = () => (location.hash.match(/^#devices\/([0-9.]+)$/) || [])[1];

const EVERYONE = 9;                    // a rule's group number when it is for every device
const appliesTo = (r, device) => r.g === EVERYONE || (r.g ? r.g === device.group : r.mac === device.mac);
// A plain entry covers its subdomains; one with a * must match the whole name.
const isPattern = entry => entry.includes('*');
const covers = (rule, domain) => isPattern(rule)
  ? new RegExp('^' + rule.split('*').map(part => part.replaceAll('.', '\\.')).join('.*') + '$').test(domain)
  : domain === rule || domain.endsWith('.' + rule);
// The block or ban that applies to this lookup right now, whatever happened last time.
function blockNow(lookup, device) {
  const active = stats.rules.filter(r => r.on && appliesTo(r, device));
  if (!device.bonus && active.some(r => r.a === BAN)) return { ban: true };
  const rule = active.find(r => r.a === BLOCK && covers(r.d, lookup.d));
  if (rule) return { rule };
  const listed = !stats.allow.some(d => covers(d, lookup.d)) && stats.custom.find(d => covers(d, lookup.d));
  return listed ? { listed } : null;
}
// What can be done about one lookup. Whatever is blocking it now can be lifted here,
// because "Allow" would not override a rule.
function lookupActions(lookup, device) {
  const now = blockNow(lookup, device);
  if (now && now.ban) return '<a class=btn href=#rules>Banned by a rule</a>';
  if (now && now.rule) return actionButton('/rule?del=' + now.rule.id, now.rule.g === EVERYONE ? 'Unblock everywhere' : now.rule.g ? 'Unblock for group' : 'Unblock here');
  // A pattern blocks other names too, so this one is excepted from it.
  if (now) return isPattern(now.listed) ? actionButton('/allow?d=' + query(lookup.d), 'Allow everywhere')
    : actionButton('/unblock?d=' + query(now.listed), 'Unblock everywhere');
  // Only an Allow rule gets past the family filter.
  if (lookup.w === FAMILY_BLOCKED)
    return identified(device) ? actionButton(ruleUrl(ALLOW, lookup.d, 'mac=' + device.mac), 'Allow here') : '';
  if (lookup.b) return actionButton('/allow?d=' + query(lookup.d), 'Allow everywhere');

  let html = actionButton('/addblock?d=' + query(lookup.d), 'Block everywhere');
  if (identified(device)) {
    html += ' ' + actionButton(ruleUrl(BLOCK, lookup.d, 'mac=' + device.mac), 'Block here');
    if (device.group) html += ' ' + actionButton(ruleUrl(BLOCK, lookup.d, 'g=' + device.group), 'Block for group');
  }
  return html;
}
// The result of the latest lookup, plus a note when the next one will be refused.
function resultText(lookup, device) {
  const note = !lookup.b && blockNow(lookup, device) ? '<br><span class=mut>blocked from now on</span>' : '';
  return (WHY[lookup.w] || '') + note;
}

async function drawActivity() {
  const ip = openDevice();
  if (!ip) return;
  const lookups = await (await fetch('/queries.json')).json();
  const device = stats.clients.find(c => c.ip === ip) || {};
  $('device-title').textContent = device.name ? `${device.name} (${ip})` : ip;

  const counts = countsFor(ip);
  if (!pointedAt($('device-chart')))
    $('device-chart').innerHTML = counts ? bigColumns(counts) : '<div class=mut>No lookups yet.</div>';

  const wanted = $('result-filter').value;
  showRows('activity-table', lookups
    .filter(e => e.ip === ip && (wanted === '' || String(e.b ? 1 : 0) === wanted))
    .sort((a, b) => a.ago - b.ago)
    .map(e => `<tr><td>${esc(e.d)}</td><td class=${e.b ? 'b' : 'a'}><div>${resultText(e, device)}</div></td>
      <td>${e.n}</td><td>${ago(e.ago)}</td><td class=end>${lookupActions(e, device)}</td></tr>`), 'no recent lookups');
}
$('device-chart').addEventListener('pointermove', e => {
  const column = e.target.closest('g[data-text]');
  if (column) $('device-chart').querySelector('.readout').textContent = column.dataset.text;
});

$('result-filter').onchange = () => { pages['activity-table'] = 0; load(); };

$('add-group').onclick = e => {
  const name = $('group-name').value.trim();
  if (!name) return;
  act('/group?name=' + query(name), e.target);
  $('group-name').value = '';
};
$('device-table').addEventListener('change', e => {
  if (!e.target.dataset.mac) return;
  e.target.blur();
  act(`/assign?mac=${e.target.dataset.mac}&g=${e.target.value}`, e.target);
});
onClick('device-table', button => {
  const mac = button.dataset.rename;
  if (!mac) return;
  const name = prompt('Device name (empty to remove)', button.dataset.name);
  if (name !== null) act(`/name?mac=${query(mac)}&n=${query(name)}`, button);
});
onClick('group-table', button => {
  if (button.dataset.filter) act(`/filter?g=${button.dataset.filter}&f=${button.dataset.value}`, button);
  const id = button.dataset.group;
  if (id && confirm(`Remove group "${button.dataset.name}" and its rules?`)) act('/group?del=' + id, button);
});

// ============================== domains ===============================
// Everyone's list first, then what was chosen for one device or group.
function domainRows(entries, action, removeUrl, removeLabel, moveUrl, moveLabel) {
  const row = (domain, who, buttons) =>
    `<tr><td>${esc(domain)}</td><td class=mut>${esc(who)}</td><td class=end>${buttons}</td></tr>`;
  return entries.map(d => row(d, 'Everyone', actionButton(removeUrl + query(d), removeLabel) +
      (isPattern(d) ? '' : ' ' + actionButton(moveUrl + query(d), moveLabel))))
    .concat(stats.rules.filter(r => r.a === action).map(r =>
      row(r.d, targetName(r) + (whenText(r) === 'always' ? '' : ' · ' + whenText(r)), actionButton('/rule?del=' + r.id, removeLabel))));
}
function drawDomains() {
  const lists = [
    ['allow', domainRows(stats.allow, ALLOW, '/unallow?d=', 'Remove', '/addblock?d=', 'Block')],
    ['block', domainRows(stats.custom, BLOCK, '/unblock?d=', 'Unblock', '/allow?d=', 'Allow')]];
  for (const [name, rows] of lists) {
    showRows(name + '-table', rows, 'none yet');
    $('clear-' + name).disabled = !rows.length || inFlight.has('/clear?list=' + name);
    fillTargets($(name + '-who'), '<option value="">Everyone</option>' + targetOptions());
  }
  fillTargets($('app-who'), '<option value="">Everyone</option>' + targetOptions());
  fillTargets($('why-who'), '<option value="">Any device</option>' + targetOptions());
}
// Refills a drop-down only when its entries change, keeping the choice.
function fillTargets(select, options) {
  if (document.activeElement === select || select.dataset.html === options) return false;
  const chosen = select.value;
  select.dataset.html = options;
  select.innerHTML = options;
  if ([...select.options].some(o => o.value === chosen)) select.value = chosen;
  return true;
}
// Everyone goes on the list; a device or a group gets a rule.
function addDomain(name, action, listUrl, button) {
  const input = $(name + '-domain'), domain = input.value.trim(), who = $(name + '-who').value;
  if (!domain) return;
  act(who ? ruleUrl(action, domain, who) : listUrl + query(domain), button);
  input.value = '';
}
$('add-allow').onclick = e => addDomain('allow', ALLOW, '/allow?d=', e.target);
$('add-block').onclick = e => addDomain('block', BLOCK, '/addblock?d=', e.target);
$('clear-allow').onclick = e => {
  if (confirm('Remove every allowed domain, including device and group rules?')) act('/clear?list=allow', e.target);
};
$('clear-block').onclick = e => {
  if (confirm('Unblock every domain you blocked, including device and group rules?')) act('/clear?list=block', e.target);
};

// Best effort: the names each service is known to use. Apps change them.
const APPS = {
  TikTok: ['tiktok.com', 'tiktokv.com', 'tiktokcdn.com', 'tiktokcdn-us.com', 'byteoversea.com', 'ibytedtos.com', 'musical.ly'],
  YouTube: ['youtube.com', 'youtu.be', 'ytimg.com', 'googlevideo.com', 'youtubei.googleapis.com'],
  Roblox: ['roblox.com', 'rbxcdn.com'],
  Fortnite: ['fortnite.com', 'epicgames.com', 'epicgames.dev'],
  Instagram: ['instagram.com', 'cdninstagram.com'],
  Snapchat: ['snapchat.com', 'sc-cdn.net', 'snapkit.com'],
  Facebook: ['facebook.com', 'fbcdn.net', 'facebook.net'],
  Netflix: ['netflix.com', 'nflxvideo.net', 'nflximg.net', 'nflxso.net'],
  Discord: ['discord.com', 'discord.gg', 'discordapp.com', 'discordapp.net'],
};
$('app-name').innerHTML = Object.keys(APPS).map(name => `<option>${name}</option>`).join('');
// The rule-target text ("g=1", "mac=..") as the fields a rule or device carries.
const targetOf = who => who.startsWith('g=') ? { g: Number(who.slice(2)) } : { g: 0, mac: who.slice(4) };
$('app-block').onclick = e => {
  const who = $('app-who').value;
  act(APPS[$('app-name').value].map(d => who ? ruleUrl(BLOCK, d, who) : '/addblock?d=' + d), e.target);
};
$('app-unblock').onclick = e => {
  const who = $('app-who').value, domains = APPS[$('app-name').value], target = who && targetOf(who);
  act(who ? stats.rules.filter(r => r.a === BLOCK && domains.includes(r.d) && r.g === target.g && (r.g || r.mac === target.mac))
      .map(r => '/rule?del=' + r.id)
    : domains.filter(d => stats.custom.includes(d)).map(d => '/unblock?d=' + d), e.target);
};

// One line of an answer: what happens, to whom, and what decides it.
const TONES = { Refused: 'act-0', Blocked: 'act-1', Allowed: 'act-2', 'Not blocked': '' };
const verdict = (state, who, why) => ({ state, who, why });
const ruleVerdict = r => verdict(r.a === BLOCK ? 'Blocked' : 'Allowed', targetName(r), `rule ${r.d}${r.on ? '' : ', not active now'}`);
// Why a name is or is not answered, in the order the board decides. No device: what everyone gets.
function explain(domain, who, listed) {
  const target = who ? targetOf(who) : null;
  const device = !target ? {} : target.g ? { group: target.g } : stats.clients.find(c => c.mac === target.mac) || target;
  const rules = stats.rules.filter(r => r.on && appliesTo(r, device));
  if (!device.bonus && (device.banned || rules.some(r => r.a === BAN))) return verdict('Refused', 'This device', 'banned: every name is');
  const rule = action => rules.find(r => r.a === action && covers(r.d, domain));
  const decided = rule(BLOCK) || rule(ALLOW);
  if (decided) return ruleVerdict(decided);
  if (stats.blocking === false) return verdict('Not blocked', 'Everyone', 'blocking is paused');
  const own = stats.allow.find(d => covers(d, domain)), mine = stats.custom.find(d => covers(d, domain));
  if (own) return verdict('Allowed', 'Everyone', `your allow list: ${own}`);
  if (mine) return verdict('Blocked', 'Everyone', `your block list: ${mine}`);
  return listed ? verdict('Blocked', 'Everyone', 'downloaded blocklist') : verdict('Not blocked', 'Everyone', 'nothing blocks it');
}
// A name with its verdicts. With no device picked, every device's or group's own rule comes first.
function whyItem(domain, part, who, listed) {
  const own = who ? [] : stats.rules.filter(r => r.a !== BAN && r.g !== EVERYONE && covers(r.d, domain)).map(ruleVerdict);
  const lines = [...own, explain(domain, who, listed)].map(v =>
    `<div class=why-line><span class="badge ${TONES[v.state]}">${v.state}</span><b>${esc(v.who)}</b><span class=mut>${esc(v.why)}</span></div>`);
  const name = domain.split(part).map(esc).join(`<mark>${esc(part)}</mark>`);
  return `<li><div class=why-name>${name}</div>${lines.join('')}</li>`;
}

// The blocklist holds only hashes, so part of a name is looked for among names the board knows as text:
// what devices asked for lately, and the domains on the lists and rules.
async function namesWith(part) {
  const lookups = await (await fetch('/queries.json')).json();
  const known = [...lookups.map(q => q.d), ...stats.custom, ...stats.allow, ...stats.rules.map(r => r.d)];
  const found = [...new Set(known)].filter(d => d && !isPattern(d) && d.includes(part) && d !== part).sort();
  return part.includes('.') ? [part, ...found] : found;            // a whole name is checked even if unseen
}
const WHY_PAGE = 5;
let why = null;                       // the last search: {part, who, names}
// Only the page shown is asked about, so a wide search costs the board no more than a narrow one.
async function drawWhy() {
  const { part, who, names } = why;
  const last = Math.max(0, Math.ceil(names.length / WHY_PAGE) - 1);
  const page = pages.why = Math.min(pages.why || 0, last);
  const items = [];
  for (const name of names.slice(page * WHY_PAGE, (page + 1) * WHY_PAGE)) {      // one at a time: the board is small
    const response = await fetch('/listed?d=' + query(name), { headers: HEADERS });
    if (response.ok) items.push(whyItem(name, part, who, await response.text() === '1'));
  }
  const group = stats.groups.find(g => 'g=' + g.id === who || stats.clients.some(c => 'mac=' + c.mac === who && c.group === g.id));
  const note = !items.length ? `No name seen lately contains "${part}". Type the whole domain.`
    : group && group.filter & FAMILY ? 'The family filter may still refuse these.' : '';
  $('why-answer').innerHTML = (items.length ? `<ul class=why-list>${items.join('')}</ul>` : '') +
    (note ? `<div class=mut>${esc(note)}</div>` : '');
  drawPager($('why-answer'), items.length && names.length, page, last,
    step => busy([...$('why-answer-pager').querySelectorAll('button'), $('why-check')], () => {
      pages.why += step;
      delete $('why-answer-pager').dataset.html;                    // redraw, which re-enables the buttons
      return drawWhy();
    }));
}
$('why-check').onclick = async e => {
  const part = $('why-domain').value.trim().toLowerCase().replace(/^[a-z]+:\/\//, '').split('/')[0].replace(/^www\./, '');
  if (!part) return;
  await busy([e.target], async () => {
    why = { part, who: $('why-who').value, names: await namesWith(part) };
    pages.why = 0;
    await drawWhy();
  });
};

// =============================== rules ================================
// target is "g=<group id>" or "mac=<address>".
const ruleUrl = (action, domain, target) => `/rule?a=${action}&d=${query(domain)}&${target}`;
const ruleName = r => r.a === BAN ? 'Ban all internet' : (r.a === BLOCK ? 'Block ' : 'Allow ') + r.d;
function targetName(rule) {
  if (rule.g === EVERYONE) return 'Everyone';
  if (rule.g) return 'Group: ' + ((stats.groups.find(g => g.id === rule.g) || {}).name || rule.g);
  const device = stats.clients.find(c => c.mac === rule.mac);
  return 'Device: ' + (device ? deviceName(device) : rule.mac);
}
// Every group and known device a rule can be for, as drop-down entries.
const targetOptions = () =>
  stats.groups.map(g => `<option value="g=${g.id}">Group: ${esc(g.name)}</option>`).join('') +
  stats.clients.filter(identified)
    .map(c => `<option value="mac=${c.mac}">Device: ${esc(deviceName(c))}</option>`).join('');
const clockText = minutes => String(minutes / 60 | 0).padStart(2, '0') + ':' + String(minutes % 60).padStart(2, '0');
function whenText(r) {
  const parts = [];
  if (r.days) {
    const days = DAYS.filter((_, i) => r.days >> i & 1).join(' ');
    parts.push(days + (r.start === r.end ? ', all day' : `, ${clockText(r.start)}–${clockText(r.end)}`));
  }
  if (r.from) parts.push('from ' + dateText(r.from));
  if (r.until) parts.push('until ' + dateText(r.until));
  return parts.join(', ') || 'always';
}
// Minutes after midnight as the viewer writes a time.
const timeOfDay = minutes => new Date(2000, 0, 1, 0, minutes).toLocaleTimeString([], { hour: 'numeric', minute: '2-digit' });
// Whether a rule is running, and if not, when it will next start (in the board's time).
function ruleState(r) {
  if (r.on) return 'active now';
  if (r.until && r.until * 1000 < Date.now()) return 'ended';
  if (r.from * 1000 > Date.now()) return 'starts ' + dateText(r.from);
  const [day, time] = (stats.clock || '').split(' ');
  const today = DAYS.indexOf(day);
  if (!r.days || today < 0) return 'waiting for the clock';
  const [hours, minutes] = time.split(':').map(Number);
  const start = r.start === r.end ? 0 : r.start;                       // all day begins at midnight
  for (let ahead = 0; ahead <= 7; ahead++) {
    const weekday = (today + ahead) % 7;
    if (!(r.days >> weekday & 1) || (!ahead && start <= hours * 60 + minutes)) continue;
    const at = timeOfDay(start);
    return 'starts ' + (ahead === 0 ? '' : ahead === 1 ? 'tomorrow ' : DAYS[weekday] + ' ') + at;
  }
  return 'waiting';
}

const ACTIONS = ['Ban', 'Block', 'Allow'];
// A coloured tag for what the rule does, then what it does it to.
const ruleCells = (action, domain, who, when, state, tone, url) =>
  `<tr><td><span class="badge act-${action}">${ACTIONS[action]}</span> ${action === BAN ? 'all internet' : esc(domain)}</td>
   <td>${esc(who)}</td><td>${esc(when)}</td><td><span class="badge ${tone}">${state}</span></td>
   <td class=end>${actionButton(url, 'remove')}</td></tr>`;
// Running rules first, then the ones waiting. The lists for everyone stop while blocking is paused; rules do not.
function ruleRows() {
  const paused = stats.blocking === false;
  const own = [...stats.rules].sort((a, b) => b.on - a.on).map(r => ruleCells(r.a, r.d, targetName(r), whenText(r),
    ruleState(r), r.on ? 'on' : '', '/rule?del=' + r.id));
  const everyone = (action, url) => d =>
    ruleCells(action, d, 'Everyone', 'always', paused ? 'paused' : 'active now', paused ? 'own' : 'on', url + query(d));
  return own.concat(stats.custom.map(everyone(BLOCK, '/unblock?d=')), stats.allow.map(everyone(ALLOW, '/unallow?d=')));
}

function drawRules() {
  const rows = ruleRows();
  const active = stats.rules.filter(r => r.on).length + (stats.blocking === false ? 0 : stats.custom.length + stats.allow.length);
  $('rules-count').textContent = rows.length ? `${active} of ${rows.length} active` : '';
  showRows('rule-table', rows, 'No rules yet. Add one above, or try a quick start.');

  const filterSwitch = (group, flag, label) =>
    `<input type=checkbox data-filter=${group.id} data-value=${group.filter ^ flag}
      ${group.filter & flag ? 'checked' : ''} aria-label="${label} for ${esc(group.name)}">`;
  showRows('group-table', stats.groups.map(g =>
    `<tr><td>${esc(g.name)}</td><td>${stats.clients.filter(c => c.group === g.id).length}</td>
     <td>${filterSwitch(g, SAFE_SEARCH, 'Safe search')}</td><td>${filterSwitch(g, FAMILY, 'Family filter')}</td>
     <td class=end><button data-group=${g.id} data-name="${esc(g.name)}">remove</button></td></tr>`), 'no groups yet');

  if (fillTargets($('rule-target'), targetOptions() + `<option value="g=${EVERYONE}">Everyone</option>`)) describeRule();
  // Names seen lately, offered while typing a rule's domain.
  const seen = [...new Set(stats.recent.map(r => r.d))].map(d => `<option value="${esc(d)}">`).join('');
  if ($('seen-domains').innerHTML !== seen) $('seen-domains').innerHTML = seen;
}

function browserZone() {
  const name = Intl.DateTimeFormat().resolvedOptions().timeZone;
  return (ZONES.find(z => z[2] === name) || ZONES.find(z => z[2] === 'UTC'))[1];
}
$('time-zone').innerHTML = ZONES.map(z => `<option value="${esc(z[1])}">${z[0]}</option>`).join('');
$('time-zone').onchange = e => e.target.dataset.picked = 1;
$('save-zone').onclick = e => {
  delete $('time-zone').dataset.picked;
  act('/timezone?tz=' + query($('time-zone').value), e.target);
};

$('rule-days').innerHTML = DAYS.map((day, i) =>
  `<label><input type=checkbox value=${i} ${i > 0 && i < 6 ? 'checked' : ''}><span>${day}</span></label>`).join('');

const minutesOf = text => { const [h, m] = text.split(':'); return h * 60 + Number(m); };
const epochOf = text => text ? Math.floor(new Date(text).getTime() / 1000) : 0;
// The schedule described by the form, or null while it is incomplete.
function formSchedule() {
  const when = $('rule-when').value;
  const schedule = { days: 0, start: 0, end: 0, from: 0, until: 0 };
  if (when === 'week') {
    schedule.days = [...$('rule-days').querySelectorAll(':checked')].reduce((sum, box) => sum | 1 << box.value, 0);
    if (!schedule.days || !$('rule-start').value || !$('rule-end').value) return null;
    schedule.start = minutesOf($('rule-start').value);
    schedule.end = minutesOf($('rule-end').value);
  } else if (when === 'dates') {
    schedule.from = epochOf($('rule-from').value);
    schedule.until = epochOf($('rule-to').value);
    if (!schedule.from && !schedule.until) return null;
  } else if (when !== 'always') {
    schedule.until = Math.floor(Date.now() / 1000) + Number(when);     // "for 1 week"
  }
  return schedule;
}
function formRule() {
  const a = Number($('rule-action').value);
  return { a, d: a === BAN ? '' : $('rule-domain').value.trim(), target: $('rule-target').value, schedule: formSchedule() };
}
// Shows the fields that apply and says the rule in words before it is added.
function describeRule() {
  const rule = formRule();
  $('rule-domain-field').hidden = rule.a === BAN;
  $('rule-week').hidden = $('rule-when').value !== 'week';
  $('rule-dates').hidden = $('rule-when').value !== 'dates';
  const who = $('rule-target').selectedOptions[0];
  $('rule-summary').textContent = !who ? 'First add a group, or wait for a device to appear.'
    : !rule.schedule ? 'Pick the days and times, or a date.'
    : `${ruleName({ a: rule.a, d: rule.d || '…' })} for ${who.textContent}, ${whenText(rule.schedule)}.`;
}
$('rule-builder').addEventListener('input', describeRule);
$('rule-builder').addEventListener('change', describeRule);

const PRESETS = {
  school: { when: 'week', days: [1, 2, 3, 4, 5], start: '08:00', end: '18:00' },
  bedtime: { when: 'week', days: [0, 1, 2, 3, 4, 5, 6], start: '21:00', end: '07:00' },
  hour: { when: '3600' },
};
// A preset only fills the form; nothing is added until "Add rule".
document.querySelectorAll('[data-preset]').forEach(button => button.onclick = () => {
  const preset = PRESETS[button.dataset.preset];
  $('rule-action').value = BAN;
  $('rule-when').value = preset.when;
  if (preset.days) {
    $('rule-days').querySelectorAll('input').forEach(box => box.checked = preset.days.includes(Number(box.value)));
    $('rule-start').value = preset.start;
    $('rule-end').value = preset.end;
  }
  describeRule();
});

$('add-rule').onclick = async e => {
  const rule = formRule();
  if (!rule.target) return alert('No device or group yet.');
  if (rule.a !== BAN && !rule.d) return alert('Enter a domain.');
  if (!rule.schedule) return alert('Pick the days and times, or a date.');
  if (rule.a === BAN && rule.target === 'g=' + EVERYONE && !confirm('Cut the internet for every device, including this one?')) return;
  const when = Object.entries(rule.schedule).filter(([, value]) => value)
    .map(([key, value]) => `&${key}=${value}`).join('');
  const button = e.target;
  // Weekly hours mean nothing until the board has a time zone: save the one shown.
  if (rule.schedule.days && !stats.tz) await act('/timezone?tz=' + query($('time-zone').value), button);
  act(ruleUrl(rule.a, rule.d, rule.target) + when, button);
  $('rule-domain').value = '';
  describeRule();
};

// ============================== settings ==============================
// Fields are only refreshed while the user is not typing in them.
const fill = (id, value) => {
  const field = $(id);
  if (document.activeElement !== field && !field.dataset.edited) field.value = value;
};
const SETTING_FIELDS = ['update-url', 'update-hours', 'dns-ip'];
SETTING_FIELDS.forEach(id => $(id).addEventListener('input', () => $(id).dataset.edited = 1));
const saved = (...ids) => ids.forEach(id => delete $(id).dataset.edited);
function drawSettings() {
  fill('update-url', stats.upurl || '');
  fill('update-hours', stats.upiv || 24);
  fill('dns-ip', stats.dns || '');
  $('dns-source').textContent = stats.dnsSource ? `In use: ${stats.dns}, ${stats.dnsSource}` : '';
  // Light up the choice in use.
  const source = stats.dnsSource || '';
  document.querySelectorAll('.choices button').forEach(b => b.setAttribute('aria-pressed',
    b.dataset.dnsMode === 'router' ? source.startsWith('router')
      : b.dataset.dnsMode ? source === 'built-in'
      : source === 'custom' && b.dataset.dnsIp === stats.dns));
  $('update-status').textContent = stats.upstat || '—';

  // A board that does not know the time takes it from this browser.
  if (stats.clockSet === false) fetch('/time?t=' + Math.floor(Date.now() / 1000), { headers: HEADERS });
  $('board-time').textContent = stats.clock || (stats.clockSet ? 'choose a time zone below' : 'not known yet');
  const zone = $('time-zone');
  if (document.activeElement !== zone && !zone.dataset.picked) zone.value = stats.tz || browserZone();
}

$('save-update').onclick = async e => {
  await act(`/setupdate?u=${query($('update-url').value.trim())}&h=${parseInt($('update-hours').value) || 24}`, e.target);
  saved('update-url', 'update-hours');
};
$('fetch-now').onclick = e => { $('update-status').textContent = 'fetching...'; act('/fetchnow', e.target); };

async function changeDns(url, button) {
  if (!confirm('Change who answers lookups for the whole house?')) return;
  await act(url, button);
  saved('dns-ip');
}
$('save-dns').onclick = e => {
  const ip = $('dns-ip').value.trim();
  if (ip) changeDns('/setdns?ip=' + query(ip), e.target);
};
document.querySelectorAll('[data-dns-ip]').forEach(b => b.onclick = () => changeDns('/setdns?ip=' + b.dataset.dnsIp, b));
document.querySelectorAll('[data-dns-mode]').forEach(b => b.onclick = () => changeDns(`/setdns?${b.dataset.dnsMode}=1`, b));

$('forget-wifi').onclick = e => {
  if (!confirm('Forget saved WiFi and reboot into the setup portal?')) return;
  const button = e.target;
  button.disabled = true;
  fetch('/forgetwifi', { headers: HEADERS }).then(r => r.text()).then(text => alert(text), () => button.disabled = false);
};

// Sends the chosen file to url and reports into the message element.
async function upload(form, fileId, messageId, url, verb, done) {
  const file = $(fileId).files[0];
  if (!file) return;
  const message = $(messageId);
  message.textContent = `${verb} ${(file.size / 1048576).toFixed(2)} MB...`;
  const data = new FormData();
  data.append('f', file);
  await busy([...form.querySelectorAll('input, button')], async () => {
    let response = null;
    try { response = await fetch(url, { method: 'POST', headers: HEADERS, body: data }); }
    catch (_) { /* the board may restart before it answers */ }
    await done(response, message);
  });
}
$('list-form').onsubmit = e => {
  e.preventDefault();
  upload(e.target, 'list-file', 'list-message', '/upload', 'uploading', async (response, message) => {
    message.textContent = !response ? '✗ upload failed' : response.ok ? '✓ updated' : '✗ ' + await response.text();
    $('list-file').value = '';
    setTimeout(load, 600);
  });
};
$('firmware-form').onsubmit = e => {
  e.preventDefault();
  upload(e.target, 'firmware-file', 'firmware-message', '/update', 'flashing', async (response, message) => {
    if (response && !response.ok) message.textContent = '✗ ' + await response.text();
    else await waitForRestart(message, e.target, 'update installed');
  });
};
$('restore-form').onsubmit = e => {
  e.preventDefault();
  if (!confirm('Replace your lists, rules, groups and names with this backup? The board restarts.')) return;
  upload(e.target, 'restore-file', 'restore-message', '/restore', 'restoring', async (response, message) => {
    if (response && !response.ok) message.textContent = '✗ ' + await response.text();
    else await waitForRestart(message, e.target, 'settings restored');
  });
};
// Waits for the board to return; a fresh uptime proves it really restarted.
async function waitForRestart(message, form, done) {
  const sleep = ms => new Promise(resolve => setTimeout(resolve, ms));
  message.textContent = '✓ rebooting, about 15s...';
  await sleep(8000);
  for (let attempt = 0; attempt < 20; attempt++) {
    try {
      const after = await (await fetch('/stats.json', { signal: AbortSignal.timeout(3000) })).json();
      message.textContent = after.up < 60 ? `✓ ${done}, board is back` : '✗ board did not restart; not done';
      form.reset();
      return;
    } catch (_) {
      await sleep(2000);
    }
  }
  message.textContent = '✗ board not back; check power, then reload';
}

// ========================= look and navigation ========================
// Dark or light: the browser's preference until the button chooses, then remembered.
let theme = localStorage.getItem('theme') || (matchMedia('(prefers-color-scheme: light)').matches ? 'light' : 'dark');
function applyTheme() {
  document.documentElement.dataset.theme = theme;
  $('theme-icon').setAttribute('href', theme === 'dark' ? '#i-sun' : '#i-moon');
}
$('theme-button').onclick = () => {
  theme = theme === 'dark' ? 'light' : 'dark';
  localStorage.setItem('theme', theme);
  applyTheme();
};
applyTheme();

// On a phone the sidebar slides in over the page.
function setMenu(open) {
  document.body.classList.toggle('menu-open', open);
  $('menu-button').setAttribute('aria-expanded', open);
}
$('menu-button').onclick = () => setMenu(!document.body.classList.contains('menu-open'));
$('scrim').onclick = () => setMenu(false);
$('sidebar').addEventListener('click', e => { if (e.target.closest('a')) setMenu(false); });
addEventListener('keydown', e => { if (e.key === 'Escape') setMenu(false); });

let searchTimer;
$('search').addEventListener('input', () => {
  clearTimeout(searchTimer);
  searchTimer = setTimeout(() => {
    searchText = $('search').value.trim().toLowerCase();
    for (const id in pages) pages[id] = 0;
    refresh();
  }, 250);
});

// ======================= navigation and refresh =======================
// One tab per URL hash, so a reload stays where you were.
function showTab() {
  const links = [...document.querySelectorAll('nav a')];
  let wanted = location.hash.slice(1).split('/')[0];
  if (!links.some(a => a.hash === '#' + wanted)) wanted = 'overview';
  links.forEach(a => a.classList.toggle('on', a.hash === '#' + wanted));
  document.querySelectorAll('section').forEach(s => s.classList.toggle('on', s.id === 't-' + wanted));
  $('device-list').hidden = !!openDevice();
  $('device-detail').hidden = !openDevice();
  pages['activity-table'] = 0;
  $('search').value = searchText = '';
  const lookups = $('activity-table').tBodies[0];
  lookups.innerHTML = '';
  delete lookups.shown;
  $('device-title').textContent = '';
  $('device-chart').innerHTML = '';
  activityLoaded = 0;
}

async function load() {
  stats = await (await fetch('/stats.json')).json();
  $('host').textContent = stats.ip;
  await loadActivity();
  drawOverview();
  drawDevices();
  drawNewDevices();
  drawDomains();
  drawRules();
  drawSettings();
  await drawActivity();
  await loadGraphs();
  await loadTop();
  filterCards();
}
function refresh() {
  if (document.hidden) return;       // a tab nobody is looking at costs the board nothing
  load().then(() => $('offline').style.display = 'none', () => $('offline').style.display = 'block');
}

document.addEventListener('visibilitychange', refresh);
addEventListener('hashchange', () => { showTab(); refresh(); });
showTab();
refresh();
setInterval(refresh, REFRESH_MS);
