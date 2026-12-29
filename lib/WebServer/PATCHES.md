# Local copy of the arduino-esp32 3.3.7 `WebServer` library (LGPL-2.1-or-later)

Changes are marked `PATCH (c3-adblock)`. All were reachable before any login check:

| Problem upstream | Change |
|---|---|
| Silent client looped the multipart parser forever | Line reads fail on timeout or disconnect |
| Unbounded lines, form fields and bodies | Size limits, and 4 KB across all form fields |
| Trickling client held the parser | Deadline for headers and form fields |
| Attacker-sized stack buffer from the boundary | Boundary limited to 70 characters |
| Failed form left its fields for the next request | Cleared at the start of each request |
| Non-multipart POST to an upload route crashed | Raw callbacks disabled |
| Thousands of arguments exhausted memory | At most 32 |
| Trickled bodies and uploads never ended | 10 s for bodies, 120 s for uploads |

Drop this copy once upstream handles these, and re-check it when `platform` is bumped.
