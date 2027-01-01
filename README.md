# esp32-c3-adblocker

[![Build and tests](https://github.com/ralphmoran/esp32-c3-adblocker/actions/workflows/build.yml/badge.svg)](https://github.com/ralphmoran/esp32-c3-adblocker/actions/workflows/build.yml)
[![License: MIT](https://img.shields.io/github/license/ralphmoran/esp32-c3-adblocker)](LICENSE)
[![Blocklist downloads per month](https://img.shields.io/endpoint?url=https%3A%2F%2Fraw.githubusercontent.com%2Fralphmoran%2Fesp32-c3-adblocker%2Fbadges%2Fbadge.json)](https://github.com/ralphmoran/esp32-c3-adblocker/releases/tag/blocklist)
![Boards](https://img.shields.io/badge/boards-ESP32--C3%20%7C%20ESP32-blue)
![PlatformIO](https://img.shields.io/badge/built%20with-PlatformIO-orange)
![Last commit](https://img.shields.io/github/last-commit/ralphmoran/esp32-c3-adblocker)

A **whole-home DNS ad blocker** on a **$2 ESP32-C3**, no PSRAM needed.

![Dashboard, dark theme](screenshots/dashboard-dark.png)

| Rules | Settings |
|---|---|
| ![Rules and groups](screenshots/rules.png) | ![Settings](screenshots/settings.png) |

![Domains: who each block or allow applies to](screenshots/domains.png)

![Phone layout: dashboard, devices and rules](screenshots/phones.png)

<details>
<summary>Light theme</summary>

![Dashboard, light theme](screenshots/dashboard-light.png)

</details>

<sub>Screenshots use sample data.</sub>

## What it does

| Area | What you get |
|---|---|
| Blocking | About 160k domains by default, up to 250k |
| Family | Ban, block or allow by device or group, on schedules |
| Bans | Follow the device's MAC, not its IP |
| Filters | Safe search and family filtering per group |
| Dashboard | Live graphs, gauges, dark and light, phone layout |
| Security | Passwords chosen at setup, login lockout, `BOOT` press to flash |
| Updates | Firmware over WiFi; blocklists up to 650 KB too |
| Network | Joins the strongest mesh access point; finds the time itself |
| Reliability | Separate DNS task; web server patched against malformed requests |
| Safe updates | A bad download never replaces a working list |
| Quality | Unit tests and builds run on every push to `main` |

Forked from [M-Abozaid/esp32-c3-adblock](https://github.com/M-Abozaid/esp32-c3-adblock).
This fork added passwords, rules, groups, filters and the new dashboard.

## Quick start

One USB flash to get going — after that, **firmware updates over WiFi**, as do smaller blocklists (see below).

> ⚠️ Use a **current PlatformIO** — the VSCode PlatformIO extension's bundled core, or
> `pip install -U platformio` in a venv. The distro/apt `platformio` package (e.g. 4.3.4) is
> too old and fails with `AttributeError: ... 'resultcallback'` (issue #4). The platform version is
> pinned in `platformio.ini` (newer ones build the C3 image too big for the OTA slot).

```bash
# 1. no secrets file: WiFi and the admin password are chosen on the setup page (below)

# 2. build the blocklist hash table (default = StevenBlack base + Hagezi Light,
#    about 160k domains, WhatsApp/social safe)
python3 tools/build_blocklist.py data/blocklist.bin

# 3. flash firmware + the blocklist filesystem (the one and only USB flash)
pio run -t upload
pio run -t uploadfs          # classic ESP32: add -e esp32dev to BOTH commands

# 4. watch it boot, note the IP / open the dashboard
pio device monitor          # shows the setup code and the IP address
```

### First-time setup

1. Open the serial monitor (`pio device monitor`) and note the **setup code**.
2. Join the WPA2 hotspot **`C3-AdBlock-XXXX`**, using that code as its password.
3. Pick your WiFi, enter its password, and create the admin password (user `admin`).
4. Open `http://c3adblock.local`. If that fails, use the IP address.

The code is random per device and survives resets, so it can go on a label. To move to a
new network, click **Forget WiFi** on the dashboard (the admin password is kept and is
required to save). Forgot it? Hold **BOOT** for 5 seconds *while the device is running*:
WiFi, password and every setting are erased (rules, groups, names, lists).
The blocklist and setup code stay. Holding BOOT during power-on enters download mode instead.

Some C3 SuperMini boards have a poorly matched antenna and misbehave at full TX power
(#50). The setup AP always runs at 8.5 dBm, and if the C3 can't join your WiFi at full
power it retries once at 8.5 dBm. To pin a power level, build with e.g.
`-DWIFI_TX_POWER=WIFI_POWER_8_5dBm` in `build_flags`.

## Using it

<details>
<summary><b>Dashboard pages and behaviour</b></summary>

| Page | Shows |
|---|---|
| Dashboard | Trends, health and board gauges, top devices, recent and top blocked, history, schedule |
| Devices | Devices and their group, 24-hour activity columns, each device's lookups |
| Domains | Why-blocked check, app blocks, your lists, `*` patterns |
| Rules | Schedules with quick starts, groups, group filters |
| Settings | Time zone; advanced: lists, upstream DNS, backup, firmware, WiFi |

- Temperature, memory and reply time are needle dials; the current band glows.
- With no history yet, graphs show zero and `0% last hour`.
- `Recently blocked` sits above the history; lists show 10 rows per page.
- *Top blocked* rings the ten busiest blocked domains in the lookup log.
- *Top devices* rings the five devices with the most lookups.
- Lists keep a full page's height, even when empty.
- Reply time is the middle of the last 15 replies.
- Settings marks the DNS choice in use, under a warning banner.
- Temperature switches between °C and °F.
- *Health* shows resolver reply time, unanswered lookups and the last restart reason.
- The sun or moon button switches dark and light; the browser remembers it.
- The search box filters rows and hides cards without a match.
- On phones the menu slides in; lists become compact cards, 5 per page.
- History covers 24 hours; WiFi signal is live.
- The signal graph runs -90 to -30 dBm, and stretches for stronger readings.
- A device not yet identified shows `waiting for address`; turn it on.
- A rule not yet running shows when it next starts.
- Activity columns are lookups per clock hour, on one shared scale.
- All history lives in memory and clears on restart.

</details>

<details>
<summary><b>What the Result column means</b></summary>

*Devices → Activity* shows the latest lookup of each name, and why it ended that way.

| Label | Meaning |
|---|---|
| `Allowed` | Nothing matched |
| `Allowed · paused` | Blocking was paused, so the lists were not applied |
| `Allowed · your list` | On your allowed domains |
| `Allowed · by rule` | An allow rule covers this device or group |
| `Allowed · family filter` | Sent to the family resolver, which did not refuse it |
| `Safe search` | Redirected to the search site's restricted version |
| `Blocked · family filter` | The family resolver refused it |
| `Blocked · blocklist` | On the downloaded blocklist |
| `Blocked · your list` | On your blocked domains |
| `Blocked · rule` | A block rule for this device, group or schedule |
| `Blocked · banned` | The device is banned from all lookups |

A note saying `blocked from now on` means the next lookup will be refused.

</details>

<details>
<summary><b>Point devices at it</b></summary>

**iPhones:** turn off *Settings → Wi-Fi → Connectivity Assist* (older iOS: *Cellular →
Wi-Fi Assist*). Otherwise blocked pages load over cellular.

`Ban` stops name lookups only. Use your router's pause to cut internet.

Point a device's DNS at the C3's IP, or add it as a **secondary resolver** behind
your main DNS.

**Upstream resolver:** allowed lookups go to Quad9 by default. You can change it under
*Settings → Upstream DNS* (presets, any IPv4, or "use router's DNS"). Keep a public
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

</details>

<details>
<summary><b>Groups and rules</b></summary>

- *Rules*: add a group. *Devices*: pick each device's group (one per device).
- *Rules*: ban, block or allow, for a device, a group or everyone.
- *Why is this blocked?* names the list or rule deciding a domain.
- Part of a name works: `static` finds recently seen `gstatic.com`.
- Unseen names need the whole domain: the blocklist stores hashes.
- Matches show five per page.
- *Block an app*: TikTok, YouTube, Roblox and others, best effort.
- *+30 min* lifts a device's bans; blocks stay. A restart ends it.
- New devices raise a notice until you choose *I know them*.
- *Settings → Backup* saves lists, rules and names; restore reboots.
- A backup holds names and MAC addresses; keep it private.
- WiFi, passwords, update address and resolver are not backed up.
- Running rules list first; *Groups* holds their filters too.
- When: always, for a while, weekly hours, or between dates.
- A ban beats a block, which beats an allow.
- Rules override both domain lists and stay on while blocking is paused.
- Per group: safe search (Google, YouTube strict, Bing, DuckDuckGo).
- Per group: family filter through Cloudflare 1.1.1.3, which sees those lookups.
- Both stay on while paused; an Allow rule skips the family filter.
- Weekly hours need a time zone, set under Settings.
- Time comes from your router, else public servers, else your browser.
- After a power cut, dated bans stay on; weekly hours wait for the time.
- Up to 8 groups, 32 grouped devices, 100 rules; subdomains included.
- `*` is a wildcard: `*googlevideo*`, `rr*---sn*`. It matches the whole name.
- Patterns: 16 allowed, 16 blocked, up to 63 characters.
- Too broad ones like `*com*` are rejected. Allow wins over block.
- *Domains*: block or allow for everyone, a group, or a device.
- Its rows say who each applies to; *Unblock all* clears.
- Saving a weekly rule also saves the time zone, if none is set.

</details>

<details>
<summary><b>Updates over WiFi</b></summary>

Everything is under *Settings* at **http://c3adblock.local**, or the board's IP:

- **Blocklist** — drop a freshly built `blocklist.bin` into *Upload blocklist*, or set a
  URL under *Automatic updates* and the device pulls a prebuilt `blocklist.bin`
  on a schedule. With the `blocklist` workflow enabled under Actions, a list is rebuilt
  **every Monday** and published at this URL:
  `https://github.com/ralphmoran/esp32-c3-adblocker/releases/download/blocklist/blocklist.bin`
- **Firmware** — tap the board's `BOOT` button once (XIAO: `B`, beside the USB plug; do not
  hold), then within 5 minutes upload `.pio/build/c3/firmware.bin` under *Firmware update*.
  For 1 minute, the same tap also lifts the sign-in slowdown caused by others' wrong guesses.
  To watch the board meanwhile, connect USB and run `pio device monitor`. Or push over WiFi from the CLI:
  ```bash
  pio run -t upload --upload-port c3adblock.local --upload-protocol espota
  ```

The default list (about 800 KB) is too big to replace over WiFi.
That weekly list holds about 60k domains, fewer than the default.
The same workflow counts its downloads for the badge at the top.

**4 MB flash tradeoff:** firmware OTA needs *two* app slots, which leaves ~1.3 MB for the
blocklist (**~250k domains max**). The aggressive 537k "ultimate" list only fits the
single-app partition table (no firmware OTA). Pick your tradeoff in `partitions.csv`.

</details>

<details>
<summary><b>Your own blocklists</b></summary>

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

</details>

## How it works

<details>
<summary><b>A lookup</b></summary>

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

</details>

<details>
<summary><b>First start</b></summary>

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

</details>

<details>
<summary><b>Updating a running board</b></summary>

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

</details>

<details>
<summary><b>Working on the code</b></summary>

```mermaid
flowchart LR
    C[Change] --> P[Preview web/ changes] --> T[pio test -e native] --> B[Build c3, esp32dev] --> F[Flash over USB] --> V[Check on the board]
    B --> CI[GitHub Actions repeats tests and builds]
```

</details>

## Before you rely on it

<details>
<summary><b>Security</b></summary>

The whole dashboard, including `/` and `/stats.json`, needs **HTTP Basic Auth**: user
`admin` and the password chosen at setup. Nothing is compiled into the firmware. Twenty wrong
passwords in a minute, from anywhere, slow new sign-ins to one every 2 seconds for 30 seconds. Five wrong
passwords lock that client out for 30 seconds. State-changing endpoints:

- `/ban`, `/bonus`, `/known`, `/addblock`, `/unblock`, `/clear`, `/forgetwifi`
- `/backup`, `/restore`, `/listed` (is a name in the blocklist)
- `/upload`, `/update` (blocklist and firmware OTA)
- `/setupdate`, `/fetchnow`
- `/allow`, `/unallow`, `/name`, `/pause`, `/resume`, `/setdns`
- `/group`, `/assign`, `/rule`, `/filter`, `/timezone`, `/time`

The dashboard also lists recently blocked domains (RAM only), keeps an allow list that
overrides every blocklist, and lets you name devices.

**Your own weekly list:** in a fork, enable the `blocklist` workflow under Actions, run it
once, and set `https://github.com/<owner>/<repo>/releases/download/blocklist/blocklist.bin`
as the URL under Automatic updates. The old list stays until the new one checks out, so a list over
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

**Blocklist downloads** must be `https://` and, are certificate-verified
against the roots in `src/update_roots.h` (GitHub, Let's Encrypt, USERTrust, DigiCert).
Passwords are stored unencrypted in flash.

The dashboard is plain HTTP, so anyone able to sniff your LAN can read the password.

</details>

<details>
<summary><b>Limitations</b></summary>

Know these before relying on it.

**Activity log**
- Holds 300 entries (classic ESP32: 100), shared by all devices.
- One entry per domain and device, showing its latest result and reason.
- `Blocked · family filter` appears once the family resolver answers `0.0.0.0`.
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
- *Started* shows when the board rebooted; *Health* shows why.
- Table rows redraw every 3 seconds, so a busy button may look enabled.

</details>

<details>
<summary><b>Gotchas</b></summary>

- **Mesh WiFi:** the access point is chosen when connecting, not later.
- **Serial logs need a USB cable;** over WiFi, only the dashboard is available.
- **Antenna:** boards needing one show weak, jumping signal without it.
- **Firmware over WiFi:** tap `BOOT`; holding it 5 seconds erases WiFi, password and settings.
- **iPhones:** Connectivity Assist loads blocked pages over cellular. Turn it off.
- **Unblocking** can take a minute, because devices cache blocked answers.
- **Patterns** can break sites: `*googlevideo*` stops YouTube videos.
- **App blocks** use known names only; apps change and may slip through.
- **Private WiFi addresses** can make a known phone show as new.
- **Backups** restore only onto firmware with the same settings layout.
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

</details>

## Working on it

<details>
<summary><b>Editing the dashboard</b></summary>

| File | Holds |
|---|---|
| `web/index.html` | Tabs, panels, text |
| `web/style.css` | Colours and layout |
| `web/app.js` | Behaviour and graphs |

Preview without a board: `python3 tools/preview_page.py`, then open `.pio/preview.html`.
The build compresses these into the firmware.

</details>

<details>
<summary><b>Where the code is</b></summary>

`src/main.cpp` holds settings, shared data, startup and the main loop. The rest is in
`src/app/`, split by subject and included in order. Rules that need no hardware sit in
`src/*.h` and are unit-tested in `test/`.

</details>

<details>
<summary><b>Roadmap</b></summary>

- ⬜ One-click browser web-installer (needs a build made from the current code)
- ⬜ DNS answer cache (#40, #47)
- ⬜ Signed firmware and HTTPS for the dashboard
- ⬜ Status LED
- ⬜ Smaller on-flash format (#3/#21): 3-byte suffixes, ~40% more domains per MB
- ⬜ Act as the DHCP server (hand itself out as DNS) for true plug-and-play

</details>

## Original project

Background from the project this was forked from.

<details>
<summary><b>Press coverage</b></summary>

> 📰 The [original project](https://github.com/M-Abozaid/esp32-c3-adblock) was featured on [Tom's Hardware](https://www.tomshardware.com/networking/clever-hacker-fits-537-000-domains-in-a-tiny-usd5-esp32-ad-blocking-dongle-firmware-uses-only-around-50kb-of-ram-and-can-answer-blocked-lookups-in-10-milliseconds), [XDA Developers](https://www.xda-developers.com/this-tiny-esp32-powered-gadget-blocks-537000-domains-only-uses-50kb-of-ram/), and [Korben](https://korben.info/en/half-million-ad-blocking-domains-50kb-ram-esp32.html).

</details>

<details>
<summary><b>The hash-in-flash trick</b></summary>

The trick everyone misses: you don't need to keep the blocklist in RAM. Store the
domains as **sorted 40-bit hashes in flash** and binary-search them. 140,000+ domains
fit in ~0.7 MB of flash and are matched in ~10 ms; the lookup needs under 20 KB of RAM.

```
query in ──▶ extract domain ──▶ FNV-1a hash (+ parent suffixes)
         ──▶ binary-search the flash hash table
              ├─ hit  ──▶ answer 0.0.0.0   (sinkholed)
              └─ miss ──▶ forward to upstream resolver, relay the reply
```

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

</details>

<details>
<summary><b>Hardware and enclosure</b></summary>

- Any **ESP32-C3** board (this fork: Seeed XIAO ESP32C3; original: C3 SuperMini), 4 MB flash, **no PSRAM needed**
- Classic **ESP32** (DevKit / WROOM, 4 MB) also builds: `pio run -e esp32dev -t upload` and `pio run -e esp32dev -t uploadfs` (confirmed on real hardware in #40; the C3 is the main tested target). Its temperature reading is uncalibrated, so treat it as approximate.
- Power it from a **stable USB source** (a phone charger or your router's USB port).
  Cheap/loose USB-C→A adapters can brown out the radio during WiFi transmit.
- A **USB-A → USB-C dongle** lets it plug straight into the spare USB port on the
  back of most routers — no power supply, no extra box.

### Enclosure

A printable case for the C3 SuperMini: [`hardware/esp32-c3-supermini-enclosure.stl`](hardware/esp32-c3-supermini-enclosure.stl)

Printing notes:
- No supports needed; 0.2 mm layers, ~15% infill is plenty.
- **Keep the antenna end clear.** The C3's PCB antenna is the zig-zag trace on the
  short edge opposite the USB-C port — don't bury it in solid plastic or put metal
  near it, or your RSSI will suffer.
- Leave the vents open: the board idles around 45–55 °C.

</details>

## Credits

Forked from [M-Abozaid/esp32-c3-adblock](https://github.com/M-Abozaid/esp32-c3-adblock).

Inspired by [s60sc/ESP32_AdBlocker](https://github.com/s60sc/ESP32_AdBlocker) — the
"answer 0.0.0.0 for blocklisted domains" idea. This is an independent from-scratch
implementation focused on the hash-in-flash optimization for PSRAM-less chips.

## License

MIT — see [LICENSE](LICENSE).
