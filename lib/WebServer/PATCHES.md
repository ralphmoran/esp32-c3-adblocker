# Local copy of the arduino-esp32 3.3.7 `WebServer` library (LGPL-2.1-or-later)

One change, marked `PATCH (c3-adblock)` in `Parsing.cpp`: the multipart parser looped
forever when a client stopped mid-form, before any login check. Drop this copy once the
upstream library handles that, and re-check it when `platform` is bumped.
