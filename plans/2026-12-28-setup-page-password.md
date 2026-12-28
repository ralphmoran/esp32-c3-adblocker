# Plan: choose the admin password on the setup page

Status: implemented on `feature/setup-password`; hardware test pending.

Added on approval: WPA2 hotspot with a per-device setup code,
login for stats, verified https downloads (ESP32 only).

## Goal

Flash once. WiFi and password are chosen on the setup page. `secrets.h` is removed.

## Why remove `secrets.h`

- It is gitignored and never committed (checked git history).
- But compiled firmware embeds its values; shared binaries would leak them.
- One setup path also means less code to test.

## Decisions

- One password covers the dashboard and over-WiFi updates.
- Username stays `admin`.
- Length 8 to 63 characters; typed twice.
- Stored on the board (NVS), in plain text.
- No default or compiled-in password, anywhere.

## Behaviour

| Board state | Result |
|---|---|
| New, or upgraded from `secrets.h` WiFi | Setup page asks WiFi and new password |
| Password stored, WiFi fails | Setup page requires the current password before saving |
| Upgraded, WiFi already stored, no password | Blocking works; changes locked until reset |
| "Forget WiFi" clicked | WiFi cleared; password kept |
| BOOT held 5 seconds while running | WiFi and password cleared |

Your board takes its WiFi from `secrets.h`, so upgrading opens setup.
DNS is down until setup finishes.

## Rules for every task

Security:

- Never log, echo or return a password.
- No password stored means refuse, never allow.
- Compare passwords in constant time on the setup page.
- Escape all user text shown in HTML.
- Clear forms reveal nothing about stored values.

Performance (one loop serves DNS and web):

- Never `delay()` inside a request handler.
- Read NVS once at boot; cache in RAM.
- Add nothing to the DNS query path.
- Add no new libraries.
- Record firmware size and free heap after each task.

## Files

| File | Change |
|---|---|
| `src/auth_rules.h` (new) | Pure password and lockout rules, testable on the Mac |
| `src/auth.h` (new) | Load, save, clear the password |
| `src/main.cpp` | Setup page, auth checks, OTA password, reset button |
| `src/page.h` | Remove default-password banner; add "locked" banner |
| `src/prefs_shim.h` | ESP8266: store password; `clear()` per namespace |
| `src/secrets.example.h` | Delete |
| `test/test_auth_rules/test_main.cpp` (new) | Unit tests |
| `platformio.ini` | Add `native` test environment |
| `.github/workflows/build.yml` | Run tests; drop the secrets copy step |
| `.gitignore` | Keep `src/secrets.h` ignored; old copies exist |
| `README.md`, `docs/FLASHING.md` | New setup and reset steps |

## Interfaces

```cpp
// auth_rules.h
enum class PassError { None, TooShort, TooLong, Mismatch };
PassError checkNewPassword(const char* pass, const char* confirm);
bool samePassword(const char* a, const char* b);      // constant time

struct Lockout { uint32_t untilMs; uint8_t fails; };
bool isLocked(const Lockout& l, uint32_t nowMs);      // survives millis() wrap
void recordFailure(Lockout& l, uint32_t nowMs);       // 5 fails -> 30 s lock

// auth.h
void loadAdminPassword();              // once, at boot
bool hasAdminPassword();
const char* adminPassword();           // "" when none
bool saveAdminPassword(const String& pass);
void clearAdminPassword();
```

## Tasks

Each task: failing test first where testable, then code, then commit.

| # | Task | Security check | Performance check |
|---|---|---|---|
| 1 | `native` tests and `auth_rules.h` | Bounds, mismatch, wrap-around | No allocation |
| 2 | `auth.h` | Empty store returns "no password" | One NVS read |
| 3 | ESP8266 shim | Clearing WiFi keeps password | Writes only on save |
| 4 | Remove `secrets.h` use; use `adminPassword()` | Every change route still guarded | Size recorded |
| 5 | No password: lock changes and OTA | `ArduinoOTA` never starts without one | DNS unaffected |
| 6 | Setup page fields | Current password required when stored | Page built once |
| 7 | Lockout on wrong passwords | Returns 429; per client address | No `delay()` |
| 8 | 5-second BOOT reset | Physical access only | One pin read per loop |
| 9 | Banner, CI, docs | No secrets in any file | None |

The lockout keeps a fixed table of 8 addresses.

## Checks

```bash
pio test -e native
pio run -e c3 && pio run -e esp32dev && pio run -e esp8266
grep -rn 'secrets.h\|WEB_PASS\|OTA_PASS' src   # expect nothing
```

- Firmware must stay under 1,376,256 bytes; about 100 KB free now.
- Compare `dig` query times before and after on the XIAO.
- ESP8266 can only be compile-checked; we have no board.

## Hardware test (on the XIAO)

**First set eero DNS to automatic, or the house loses lookups.**

1. Upgrade: setup hotspot appears.
2. Set WiFi and password: dashboard accepts it; wrong one fails.
3. Five wrong tries: locked for 30 seconds; DNS still answers.
4. Forget WiFi: saving needs the current password.
5. Replug: WiFi and password survive.
6. Over-WiFi update works with the new password.
7. Hold BOOT 5 seconds: setup appears, password cleared.
8. Set up again; restore eero DNS; confirm blocking.

## Risks this plan leaves open

| Risk | Impact | Fix later |
|---|---|---|
| Setup hotspot is unencrypted | Nearby sniffer reads both passwords during setup | Required before selling |
| New board: first visitor claims it | Stranger sets password; BOOT reset recovers | Per-device setup code |
| Dashboard uses plain HTTP | LAN sniffer can read the password | Hard on this chip |
| Flash is unencrypted | Physical access reads passwords | Flash encryption |
| Stats page needs no login | LAN users see device addresses | Optional login |
| Blocklist download skips certificate checks | Tampered list possible | Next security task |

## Before pushing to your fork

- Fork on GitHub; keep the original as `upstream`.
- `docs/FLASHING.md` holds your MAC, IPs and WiFi name.
- Remove those before publishing it.
- Rebuild `docs/firmware.bin` only from a clean tree.

## Not included

- Changing the password from the dashboard; reset instead.
- Browser installer (next plan).
