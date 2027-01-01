// Sample answers for tools/preview_page.py, so the dashboard runs without a board.
const sample = {
  '/stats.json': {
    ip: '192.168.1.60', blocked: 1240, allowed: 4310, domains: 251177, rssi: -50, ap: '02:00:00:00:00:AA', channel: 6, temp: 41.5, heap: 57000, minHeap: 41000, totalRam: 327680,
    uptime: '1d 2h 5m', up: 93900, dns: '9.9.9.9', dnsSource: 'built-in', blocking: true, maxDevices: 96, peakWaiting: 11, maxWaiting: 64,
    health: { asked: 5550, lost: 12, replyMs: 23, down: false, restart: 'power on' },
    clock: 'Tue 09:15', clockSet: true, tz: 'PST8PDT,M3.2.0,M11.1.0',
    clients: [
      { ip: '192.168.1.20', name: 'Kid iPad', mac: '02:00:00:00:00:01', blocked: 320, allowed: 900, banned: false, group: 1, ruled: true },
      { ip: '192.168.1.21', name: '', mac: '02:00:00:00:00:02', blocked: 90, allowed: 700, banned: false, group: 0, ruled: false, new: true },
      { ip: '192.168.1.22', name: '', mac: '00:00:00:00:00:00', blocked: 0, allowed: 0, banned: true, group: 0, ruled: false },
    ],
    groups: [{ id: 1, name: 'Kids', filter: 1 }],
    rules: [{ id: 1, a: 0, g: 1, mac: '', d: '', days: 62, start: 480, end: 1080, from: 0, until: 0, on: true },
      { id: 2, a: 1, g: 1, mac: '', d: '*googlevideo*', days: 0, start: 0, end: 0, from: 0, until: 0, on: true },
      { id: 3, a: 1, g: 0, mac: '02:00:00:00:00:01', d: 'rr3---sn*', days: 0, start: 0, end: 0, from: 0, until: 0, on: true },
      { id: 4, a: 1, g: 0, mac: '02:00:00:00:00:01', d: 'gstatic.com', days: 0, start: 0, end: 0, from: 0, until: 0, on: true }],
    custom: ['ads.example.com', 'rr*---sn*'], allow: ['school.example'],
    recent: [{ d: 'tracker.example.net', ip: '192.168.1.20', b: 1, w: 7, n: 3, ago: 12 }, { d: 'ads.example.com', ip: '192.168.1.21', b: 1, w: 8, n: 1, ago: 50 }],
  },
  '/queries.json': [{ d: 'fonts.gstatic.com', ip: '192.168.1.20', b: 0, w: 0, n: 2, ago: 30 },
    { d: 'video.example.com', ip: '192.168.1.20', b: 0, w: 4, n: 2, ago: 40 }, { d: 'adult.example', ip: '192.168.1.20', b: 1, w: 6, n: 1, ago: 5 },
    { d: 'ads.example.com', ip: '192.168.1.20', b: 0, w: 0, n: 1, ago: 90 },
    ...[['tracker.example.net', 42], ['metrics.example.com', 27], ['telemetry.example.net', 18], ['ads.doubleclick.example', 11], ['pixel.example.org', 9], ['beacon.example.org', 8], ['stats.example.net', 7], ['track.example.org', 6], ['promo.example.com', 5], ['log.example.net', 4], ['click.example.org', 3]]
      .map(([d, n]) => ({ d, ip: '192.168.1.21', b: 1, w: 7, n, ago: 200 }))],
  '/activity.json': {
    step: 3600,
    devices: ['192.168.1.20', '192.168.1.21'].map((ip, d) =>
      ({ ip, n: Array.from({ length: 24 }, (_, i) => Math.max(0, Math.round((d ? 12 : 40) * Math.sin(i / 3 + d * 2) + (d ? 6 : 25)))) })),
  },
  '/history.json': {
    step: 300, age: 20,
    points: Array.from({ length: 288 }, (_, i) =>
      [20 + Math.round(15 * Math.sin(i / 17) + 15), 80]),
  },
};
window.fetch = async url => {
  const body = sample[url.split('?')[0]];
  const listed = /tracker|metrics|telemetry|doubleclick|pixel|beacon/.test(url) ? '1' : '0';
  return { ok: true, json: async () => body, text: async () => url.startsWith('/listed') ? listed : 'ok' };
};
