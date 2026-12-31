# esp32-c3-adblock


A **Pi-hole-style DNS ad-blocker** that runs on a **$2 ESP32-C3** — *no PSRAM required*.
Also builds for the **ESP8266** (NodeMCU / D1 mini, 4 MB flash) — see [ESP8266 notes](#esp8266-notes).

> 📰 The [original project](https://github.com/M-Abozaid/esp32-c3-adblock) was featured on [Tom's Hardware](https://www.tomshardware.com/networking/clever-hacker-fits-537-000-domains-in-a-tiny-usd5-esp32-ad-blocking-dongle-firmware-uses-only-around-50kb-of-ram-and-can-answer-blocked-lookups-in-10-milliseconds), [XDA Developers](https://www.xda-developers.com/this-tiny-esp32-powered-gadget-blocks-537000-domains-only-uses-50kb-of-ram/), and [Korben](https://korben.info/en/half-million-ad-blocking-domains-50kb-ram-esp32.html).

The trick everyone misses: you don't need to keep the blocklist in RAM. Store the
domains as **sorted 40-bit hashes in flash** and binary-search them. 140,000+ domains
fit in ~0.7 MB of flash and are matched in ~10 ms; the lookup needs under 20 KB of RAM.

```
query in ──▶ extract domain ──▶ FNV-1a hash (+ parent suffixes)
         ──▶ binary-search the flash hash table
              ├─ hit  ──▶ answer 0.0.0.0   (sinkholed)
              └─ miss ──▶ forward to upstream resolver, relay the reply
```

## What this fork adds

| Area | Change |
|---|---|
| Passwords | Chosen on an encrypted setup page; nothing compiled in |
| Login | Required everywhere; lockout after five wrong passwords |
| Dashboard | Tabs, gauges, graphs, names, allow list, safe buttons |
| Filters | Safe search and family filtering per group |
| WiFi | Joins the strongest access point on mesh networks |
| Time | From your router, public servers, or your browser |
| Size | 64 KB freed: compressed page, no C++ exceptions |
| Bans | Follow the device's MAC, not its IP |
| Groups and rules | Ban, block or allow by device or group, on a schedule |
| DNS | Own task, never waits for the resolver, survives bursts |
| Updates | Old list kept until the new one checks out |
| Firmware over WiFi | Needs a `BOOT` press |
| Web server | Patched against crashes from malformed requests |
| Tests | Unit tests for the DNS, domain and login rules |

## How it works

### A lookup

```mermaid
flowchart TD
    D[Device asks for a name] --> Q[Receive task queues it]
    Q --> B{Device banned?}
    B -- yes --> Z[Answer 0.0.0.0]
    B -- no --> G1{Rule active for this device or group?}
    G1 -- ban or block --> Z
    G1 -- allow --> F2[Forward upstream]
    G1 -- none --> P{Blocking paused?}
    P -- yes --> F[Forward to resolver]
    P -- no --> A{On allow list?}
    A -- yes --> F
    A -- no --> L{On your list or blocklist?}
    L -- yes --> Z
    L -- no --> F
    F --> R[Relay the reply when it arrives]
    Z --> G[Record in RAM log]
    F --> G
```

### First start

```mermaid
flowchart LR
    S[Power on] --> C{WiFi saved?}
    C -- no --> H[WPA2 hotspot with setup code]
    H --> W[Pick WiFi, create admin password]
    W --> S
    C -- yes --> J{Join works?}
    J -- no --> H
    J -- yes --> U[Blocking and dashboard up]
    U -- hold BOOT 5 s --> X[Erase WiFi and password] --> S
```

### Updating a running board

```mermaid
flowchart TD
    subgraph List ["Blocklist: dashboard upload or scheduled download"]
        N[Write new file beside the old] --> V{Complete and sorted?}
        V -- yes --> W[Replace the old list]
        V -- no --> K[Keep the old list]
    end
    subgraph Firmware [Firmware over WiFi]
        T[Tap BOOT] --> O[5 minute window] --> I[Upload with admin password] --> E[Verify and reboot]
    end
```

### Working on the code

```mermaid
flowchart LR
    C[Change] --> P[Preview web/ changes] --> T[pio test -e native] --> B[Build c3, esp32dev, esp8266] --> F[Flash over USB] --> V[Check on the board]
    B --> CI[GitHub Actions repeats tests and builds]
```

## The dashboard

| Tab | Shows |
|---|---|
| Overview | Share blocked, temperature, memory, WiFi signal, device load |
| Devices | Groups, devices, 24-hour activity columns, each device's lookups |
| Domains | Your allow and block lists |
| Rules | Schedules with quick starts, group filters, time zone |
| Settings | Advanced: lists, upstream DNS, firmware, WiFi |

- Temperature and memory are gauges; temperature switches between °C and °F.
- The blocked-share graph covers 24 hours; WiFi signal is live.
- Activity columns are lookups per clock hour, on one shared scale.
- All history lives in memory and clears on restart.

## Why this is interesting

Most ESP32 DNS sinkholes load the blocklist (domain *strings*) into RAM, so they
demand PSRAM. This project stores fixed **5-byte (40-bit) hashes in flash** instead:

| | string-in-RAM approach | this (hash-in-flash) |
|---|---|---|
| Hardware | ESP32 + PSRAM (~$8) | ESP32-C3, no PSRAM (~$2) |
| 141k domains | ~2.5 MB of RAM | **0.67 MB of flash** |
| RAM for the blocklist | most of it | **under 20 KB** |
| Lookup | string compare | ~18 flash reads (~10 ms incl. WiFi RTT) |
| Collisions | n/a | 0 at 141k (1 at 537k) |

**Why 40 bits?** It's the sweet spot for this flash budget. Collisions follow the
birthday bound — at 141k domains you get ~0, at 537k about 1 (i.e. one unlucky
domain gets over-blocked). Dropping to 32 bits would save 20% of the flash but
cost ~7 collisions at 250k; going to 64 bits wastes 3 bytes per domain to solve
a problem you don't have.

The same trick works on bigger chips — it isn't a C3 workaround. On a 16 MB
ESP32-S3 these hashes hold **~2.7M domains** vs ~466k for strings in 8 MB of
PSRAM. Hashes in flash beat strings in PSRAM basically everywhere; the C3 just
makes it undeniable.

## Hardware

- Any **ESP32-C3** board (tested on a C3 SuperMini), 4 MB flash, **no PSRAM needed**
- Classic **ESP32** (DevKit / WROOM, 4 MB) also builds: `pio run -e esp32dev -t upload` and `pio run -e esp32dev -t uploadfs` (confirmed on real hardware in #40; the C3 is the main tested target). Its temperature reading is uncalibrated, so treat it as approximate.
- **ESP8266** (NodeMCU / D1 mini / any ESP8266EX with 4 MB flash) also builds: `pio run -e esp8266 -t upload` — see [ESP8266 notes](#esp8266-notes) for what changes
- Power it from a **stable USB source** (a phone charger or your router's USB port).
  Cheap/loose USB-C→A adapters can brown out the radio during WiFi transmit.
- A **USB-A → USB-C dongle** lets it plug straight into the spare USB port on the
  back of most routers — no power supply, no extra box.

### ESP8266 notes

The ESP8266 runs the blocker too — it never had PSRAM to begin with, and the whole
blocklist lives in flash as 40-bit hashes either way. It is the slowest and most
cramped target, but it is the cheapest board you can plug into a router.

```bash
pio run -e esp8266 -t upload
pio run -e esp8266 -t uploadfs
```

What changes on the ESP8266 (the C3 and classic-ESP32 builds are untouched):

| | ESP32-C3 | ESP8266 |
|---|---|---|
| Flash used | ~1.32 MB of 1.375 MB | ~0.54 MB of a 1,044,464-byte app slot |
| Static RAM | ~133 KB of 320 KB | ~61 KB of 80 KB |
| Flash index (`INDEX_ENTRIES`) | 2048 | 1024 |
| Hash cache (`CACHE_SIZE`) | 256 | 64 |
| Tracked clients / custom domains | 96 / 200 | 32 / 50 |
| Client identification | IP + MAC (lwIP ARP table) | IP only (no ARP table exposed) |
| Temperature reading | internal sensor | 0 °C (no sensor) |
| Filesystem | 1.3 MB LittleFS | 1 MB LittleFS |

The smaller index still resolves the 112,556-domain default list with no misses: the
widest bucket is 112 hashes, well inside the 256-hash scan window, so every stored
hash stays reachable. If you load a much larger list, raise `INDEX_ENTRIES` and keep
`MAX_RANGE >= ceil(domains / INDEX_ENTRIES)` — `inFlash()` clamps the bucket it scans
to `MAX_RANGE`, so a too-small value silently misses hashes.

Two shims make it work: `src/prefs_shim.h` backs the ESP32's NVS `Preferences` API
with the ESP8266's EEPROM, and `getMac()` is stubbed out (the ESP8266 exposes no ARP
table). Firmware OTA stages the image in the free sketch space between the app and
the filesystem, and the HTTPS blocklist fetch uses BearSSL (`setInsecure()`,
`setBufferSizes(8192, 1024)`) instead of mbedTLS.

### Enclosure

A printable case for the C3 SuperMini: [`hardware/esp32-c3-supermini-enclosure.stl`](hardware/esp32-c3-supermini-enclosure.stl)

Printing notes:
- No supports needed; 0.2 mm layers, ~15% infill is plenty.
- **Keep the antenna end clear.** The C3's PCB antenna is the zig-zag trace on the
  short edge opposite the USB-C port — don't bury it in solid plastic or put metal
  near it, or your RSSI will suffer.
- Leave the vents open: the board idles around 45–55 °C.

The C3 case does **not** fit an ESP8266 dev board (it is 44 × 25 mm, sized for
the SuperMini footprint). For NodeMCU / D1 mini class boards use the parametric
case: [`hardware/esp8266-enclosure.py`](hardware/esp8266-enclosure.py) writes the
STL itself (no CAD tool needed), and
[`hardware/esp8266-enclosure.scad`](hardware/esp8266-enclosure.scad) is the same
geometry for OpenSCAD. Pre-generated for the 30 × 58 mm NodeMCU:
[`hardware/esp8266-nodemcu-enclosure.stl`](hardware/esp8266-nodemcu-enclosure.stl)

Measure the board first — width across the two header rows, and length from the
USB end to the antenna end — then regenerate:

```
python3 hardware/esp8266-enclosure.py --board-w 30 --board-l 58 --out case.stl
```

It is a tray: the board drops in from the top, the side ribs catch the header
strips, the end wall leaves a slot for the USB plug, and the antenna end is left
open. Same printing notes as above.

## Build & flash (PlatformIO)

One USB flash to get going — after that, **firmware and blocklist both update over WiFi** (see below).

> ⚠️ Use a **current PlatformIO** — the VSCode PlatformIO extension's bundled core, or
> `pip install -U platformio` in a venv. The distro/apt `platformio` package (e.g. 4.3.4) is
> too old and fails with `AttributeError: ... 'resultcallback'` (issue #4). The platform version is
> pinned in `platformio.ini` (newer ones build the C3 image too big for the OTA slot).

```bash
# 1. no secrets file: WiFi and the admin password are chosen on the setup page (below)

# 2. build the blocklist hash table (default = StevenBlack base + Hagezi Light,
#    ~100k entries, WhatsApp/social safe)
python3 tools/build_blocklist.py data/blocklist.bin

# 3. flash firmware + the blocklist filesystem (the one and only USB flash)
pio run -t upload
pio run -t uploadfs          # classic ESP32: add -e esp32dev to BOTH commands

# 4. watch it boot, note the IP / open the dashboard
pio device monitor          # -> http://c3adblock.local
```

### Editing the dashboard

| File | Holds |
|---|---|
| `web/index.html` | Tabs, panels, text |
| `web/style.css` | Colours and layout |
| `web/app.js` | Behaviour and graphs |

Preview without a board: `python3 tools/preview_page.py`, then open `.pio/preview.html`.
The build compresses these into the firmware.

### Your own blocklists

`build_blocklist.py OUT.bin [SOURCE ...]` takes any mix of URLs and local files, in any of
these formats:

- **hosts files** — `0.0.0.0 ads.example.com tracker.example.com` (all domains on the line are included)
- **plain domain lists** — one domain per line
- **AdGuard / Adblock basic rules** — `||ads.example.com^` blocks, `@@||ok.example.com^`
  removes a domain (e.g. to mirror an AdGuard Home allowlist)

A blocked domain also blocks its subdomains. Rules a DNS hash list can't express (regex,
wildcards, `$` modifiers, cosmetic `##` rules) are skipped and counted. An `@@` rule only
un-blocks that exact entry — it can't carve a subdomain out of a blocked parent. If a source
can't be downloaded the build stops instead of silently producing a smaller list
(`--allow-missing` to override).

### First-time setup (no re-flash needed)

1. Open the serial monitor (`pio device monitor`) and note the **setup code**.
2. Join the WPA2 hotspot **`C3-AdBlock-XXXX`**, using that code as its password.
3. Pick your WiFi, enter its password, and create the admin password (user `admin`).

The code is random per device and survives resets, so it can go on a label. To move to a
new network, click **Forget WiFi** on the dashboard (the admin password is kept and is
required to save). Forgot it? Hold **BOOT** for 5 seconds *while the device is running*:
WiFi and password are erased. Holding BOOT during power-on enters download mode instead.

Some C3 SuperMini boards have a poorly matched antenna and misbehave at full TX power
(#50). The setup AP always runs at 8.5 dBm, and if the C3 can't join your WiFi at full
power it retries once at 8.5 dBm. To pin a power level, build with e.g.
`-DWIFI_TX_POWER=WIFI_POWER_8_5dBm` in `build_flags`.

## Over-the-air updates (no more USB)

The dashboard at **http://c3adblock.local** does it all:

- **Blocklist** — drop a freshly built `blocklist.bin` into *Blocklist → Upload*, or set a
  URL under *Remote auto-update* and the device pulls a prebuilt `blocklist.bin`
  on a schedule. With the `blocklist` workflow enabled under Actions, a list is rebuilt
  **every Monday** and published at this URL:
  `https://github.com/ralphmoran/esp32-c3-adblocker/releases/download/blocklist/blocklist.bin`
- **Firmware** — tap the board's `BOOT` button once (XIAO: `B`, beside the USB plug; do not
  hold), then within 5 minutes upload `.pio/build/c3/firmware.bin` under *Firmware update*.
  To watch the board meanwhile, connect USB and run `pio device monitor`. Or push over WiFi from the CLI:
  ```bash
  pio run -t upload --upload-port c3adblock.local --upload-protocol espota
  ```

**4 MB flash tradeoff:** firmware OTA needs *two* app slots, which leaves ~1.3 MB for the
blocklist (**~250k domains max**). The aggressive 537k "ultimate" list only fits the
single-app partition table (no firmware OTA). Pick your tradeoff in `partitions.csv`.

## Security

The whole dashboard, including `/` and `/stats.json`, needs **HTTP Basic Auth**: user
`admin` and the password chosen at setup. Nothing is compiled into the firmware. Five wrong
passwords lock that client out for 30 seconds. State-changing endpoints:

- `/ban`, `/addblock`, `/unblock`, `/forgetwifi`
- `/upload`, `/update` (blocklist and firmware OTA)
- `/setupdate`, `/fetchnow`
- `/allow`, `/unallow`, `/name`, `/pause`, `/resume`, `/setdns`
- `/group`, `/assign`, `/rule`, `/filter`, `/timezone`, `/time`

The dashboard also lists recently blocked domains (RAM only), keeps an allow list that
overrides every blocklist, and lets you name devices.

**Your own weekly list:** in a fork, enable the `blocklist` workflow under Actions, run it
once, and set `https://github.com/<owner>/<repo>/releases/download/blocklist/blocklist.bin`
as the Remote auto-update URL. The old list stays until the new one checks out, so a list over
about 650 KB (130k domains) cannot be replaced over WiFi; load it with `pio run -t uploadfs`.

Network OTA (`ArduinoOTA`, e.g. `pio run -t upload --upload-port c3adblock.local
--upload-protocol espota`) requires the BOOT press above and the admin password:
`PLATFORMIO_UPLOAD_FLAGS="--auth=YOUR_PASSWORD" pio run -t upload ...`

Without this, anyone who could reach the device on the LAN could reflash it
with arbitrary firmware or rewrite the blocklist with zero credentials — worth
knowing given the device sits in the path of every DNS query on your network.
Custom blocked-domain names are also HTML-escaped before being rendered on the
dashboard, closing a stored-XSS path where a domain string containing markup
(added via `/addblock`) would otherwise execute in the viewing browser.

**Basic Auth here is a LAN-trust-boundary control, not encryption.** Everything
is plain HTTP on :80 — this chip has no realistic budget to run a TLS server.
Basic Auth credentials are base64 (not encrypted) and sent on every authenticated
request; anyone who can already sniff your LAN traffic (open/guest WiFi, ARP
spoofing) can read them off the wire. This hardens against the common case —
another device on your network hitting the API with no credentials at all, or a
browser tab CSRF'ing it — not against an on-path network attacker.

**CSRF via cached Basic Auth:** browsers auto-attach cached Basic Auth
credentials to *any* subsequent request to an already-authenticated origin —
including one triggered by a totally unrelated page the same browser visits
later (e.g. `<img src="http://c3adblock.local/forgetwifi">`, no JS required).
That would let any webpage silently drive this API once you've logged into the
dashboard once, regardless of who's on your LAN. Every mutating endpoint above
now also requires a custom `X-Requested-With: c3-adblock` header, which a plain
`<img>`/auto-submitted `<form>` CSRF can't attach (only same-origin `fetch()`
can, which is what the dashboard's own JS does) — this is why `/forgetwifi` is
no longer a bare URL you can visit directly; use the dashboard button instead.

**No password, no changes:** a board upgraded from an older build keeps blocking, but
refuses the dashboard and network OTA until you hold BOOT for 5 seconds and run setup.

**Blocklist downloads** must be `https://` and, on ESP32 boards, are certificate-verified
against the roots in `src/update_roots.h` (GitHub, Let's Encrypt, USERTrust, DigiCert).
The ESP8266 build does not verify certificates. Passwords are stored unencrypted in flash.

The dashboard is plain HTTP, so anyone able to sniff your LAN can read the password.

## Use it

**iPhones:** turn off *Settings → Wi-Fi → Connectivity Assist* (older iOS: *Cellular →
Wi-Fi Assist*). Otherwise blocked pages load over cellular.

`Ban` stops name lookups only. Use your router's pause to cut internet.

Point a device's DNS at the C3's IP, or add it as a **secondary resolver** behind
your main DNS.

**Upstream resolver:** allowed lookups go to Quad9 by default. You can change it under
**UPSTREAM DNS** on the dashboard (presets, any IPv4, or "use router's DNS"). Keep a public
resolver if this box is the *backup* for a Pi-hole/AdGuard your router hands out, because
forwarding to it would fail exactly when the backup is needed. (From China, AliDNS
`223.5.5.5` is much faster than Quad9; see #47.)

**IPv6:** this resolver answers over IPv4. If your router also advertises an IPv6 DNS
server (RDNSS/DHCPv6), devices may use that and bypass the blocker, so turn it off or point
it elsewhere on the router.

Test:

```bash
dig @<c3-ip> doubleclick.net   # -> 0.0.0.0  (blocked)
dig @<c3-ip> github.com        # -> real IP  (forwarded)
```

## Groups and rules

- Devices tab: add a group, then pick each device's group (one per device).
- Rules tab: ban, block or allow, for a device or a group.
- When: always, for a while, weekly hours, or between dates.
- A ban beats a block, which beats an allow.
- Rules override both domain lists and stay on while blocking is paused.
- Per group: safe search (Google, YouTube strict, Bing, DuckDuckGo).
- Per group: family filter through Cloudflare 1.1.1.3, which sees those lookups.
- Both stay on while paused; an Allow rule skips the family filter.
- Weekly hours need a time zone, set on the Rules tab.
- Time comes from your router, else public servers, else your browser.
- After a power cut, dated bans stay on; weekly hours wait for the time.
- Up to 8 groups, 32 grouped devices, 100 rules; subdomains included.
- Not available on the ESP8266, which can't see MAC addresses.

## Limitations

Know these before relying on it.

**Activity log**
- Holds 300 entries (classic ESP32: 100, ESP8266: 30), shared by all devices.
- One entry per domain, device and result; repeats raise `Times`.
- When full, the busiest device loses its own oldest entry.
- *Recently blocked* separately keeps 20.
- Lives in memory: a reboot or power cut erases it.
- Not a history. It records names only, never pages or content.
- Repeat visits answered from a device's cache aren't seen.

**What it can't block**
- Lookups that skip it: VPN, cellular data, Private Relay, "secure DNS".
- Devices with a hardcoded DNS server, or an IPv6 one from your router.
- Anything away from your home network.
- Ads served from the same domain as the content, such as video ads.
- `Ban` stops lookups only; open connections continue.
- A banned phone can switch to cellular and keep browsing.
- A phone that changes its private Wi-Fi address escapes its ban and group.

**Security**
- The dashboard is plain HTTP; a LAN sniffer can read the password.
- WiFi and admin passwords are stored unencrypted in flash.
- Firmware isn't signed.

**Capacity and reliability**
- It's your only DNS: if it's off, lookups fail.
- A public secondary DNS avoids that, but lets ads through.
- Lists over about 650 KB can only be updated over USB.
- Bursts of 40 simultaneous lookups may drop a few; devices retry.
- No DNS over TCP, so unusually large answers fail.
- ESP32 limits: 96 devices, 32 names, 32 bans, 200 entries per list.
- Device counts and pause state reset on reboot.

**Filters and schedules**
- Safe search exists only for Google, YouTube, Bing and DuckDuckGo.
- DuckDuckGo's `html`, `lite` and `start` pages: enforcement unverified.
- The family filter is Cloudflare's list; you can't edit it.
- Weekly rules don't apply until the board knows the time.
- Devices cache addresses, so changes can lag a few minutes.

**Dashboard**
- Graphs and activity clear on restart.
- *Started* shows when the board rebooted, not why.
- Table rows redraw every 3 seconds, so a busy button may look enabled.

## Gotchas (learned the hard way)

- **Mesh WiFi:** the access point is chosen when connecting, not later.
- **Antenna:** boards needing one show weak, jumping signal without it.
- **Firmware over WiFi:** tap `BOOT`; holding it 5 seconds erases WiFi and password.
- **iPhones:** Connectivity Assist loads blocked pages over cellular. Turn it off.
- **Unblocking** can take a minute, because devices cache blocked answers.
- **`0.0.0.0` on a computer** may show your own local web server.
- **Work VPNs** send some domains to their own DNS, skipping the board.
- **A large list** can't be updated over WiFi; use `pio run -t uploadfs`.
- **One program per USB port:** close the serial monitor before flashing.
  The build stops with `USB PORT BUSY` and names the program (needs `lsof`).
- **ModemManager** (default on Fedora/Ubuntu) grabs `/dev/ttyACM0` and toggles
  DTR/RTS, which **resets the C3** and blocks serial. Fix:
  ```bash
  sudo systemctl stop ModemManager
  echo 'ATTRS{idVendor}=="303a", ENV{ID_MM_DEVICE_IGNORE}="1"' | sudo tee /etc/udev/rules.d/99-esp-no-modemmanager.rules
  sudo udevadm control --reload-rules && sudo udevadm trigger
  ```
- The C3's USB-Serial-JTAG console can swallow early boot output until the host
  connects (`while(!Serial)` helps).
- DNS clients add an **EDNS OPT** record; a blocked reply must contain only the
  question + answer (ANCOUNT=1, NSCOUNT=ARCOUNT=0) or it's malformed.

## Done / how it could grow

- ✅ Web dashboard — per-device activity, bans, names, block and allow lists
- ✅ Gauges for temperature and memory; graphs for blocking, signal, device activity
- ✅ Device groups and scheduled ban, block and allow rules
- ✅ Safe search and family filtering per group
- ✅ mDNS (`c3adblock.local`) for discovery
- ✅ OTA — firmware + blocklist update over WiFi, plus scheduled remote blocklist pulls
- ✅ Captive-portal WiFi setup (no hardcoded creds)
- ✅ Weekly blocklist release + validated updates (a bad download never replaces a working list)
- ✅ Configurable upstream resolver
- ⬜ One-click browser web-installer (needs a build made from the current code)
- ✅ Non-blocking forwarding
- ⬜ DNS answer cache (#40, #47)
- ⬜ Signed firmware and HTTPS for the dashboard
- ⬜ Status LED
- ⬜ Smaller on-flash format (#3/#21): 3-byte suffixes, ~40% more domains per MB
- ⬜ Act as the DHCP server (hand itself out as DNS) for true plug-and-play

## Credits

Inspired by [s60sc/ESP32_AdBlocker](https://github.com/s60sc/ESP32_AdBlocker) — the
"answer 0.0.0.0 for blocklisted domains" idea. This is an independent from-scratch
implementation focused on the hash-in-flash optimization for PSRAM-less chips.

## License

MIT — see [LICENSE](LICENSE).
