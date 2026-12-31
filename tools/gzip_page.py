"""Builds the dashboard (web/) into a compressed byte array at build time.

Edit web/index.html, web/style.css and web/app.js; browsers unpack the result.
Used by PlatformIO as a pre-build script; also importable for its tests.
"""
import gzip
import os


def compact(text):
    """Drops indentation, blank lines and whole-line comments. Line breaks stay, so
    scripts and on-screen spacing behave exactly as before."""
    def keep(line):
        comment = (line.startswith("//")
                   or line.startswith("/*") and line.endswith("*/")
                   or line.startswith("<!--") and line.endswith("-->") and not line.endswith((".css -->", ".js -->")))
        return line and not comment

    return "".join(line + "\n" for line in map(str.strip, text.split("\n")) if keep(line))


def page(web_dir):
    """index.html with the stylesheet and script put where their markers are."""
    def read(name):
        with open(os.path.join(web_dir, name), encoding="utf-8") as f:
            return f.read()

    html = read("index.html")
    for name, tag in (("style.css", "style"), ("app.js", "script")):
        marker = "<!-- %s -->" % name
        if html.count(marker) != 1:
            raise ValueError("index.html needs exactly one " + marker)
        html = html.replace(marker, "<%s>\n%s</%s>" % (tag, read(name), tag))
    return compact(html)


def header(html):
    """The generated C header holding `html`, compressed."""
    data = gzip.compress(html.encode("utf-8"), 9, mtime=0)      # same input, same bytes
    return ("// Generated from web/ by tools/gzip_page.py. Do not edit.\n"
            "#pragma once\n"
            "static const uint8_t PAGE_GZ[] PROGMEM = {" + ",".join(map(str, data)) + "};\n")


def generate(web_dir, out_dir):
    text = header(page(web_dir))
    out = os.path.join(out_dir, "page_gz.h")
    os.makedirs(out_dir, exist_ok=True)
    if os.path.exists(out):
        with open(out, encoding="utf-8") as f:
            if f.read() == text:                                # unchanged: no rebuild
                return
    with open(out, "w", encoding="utf-8") as f:
        f.write(text)


try:
    Import("env")                                               # noqa: F821 (PlatformIO)
except NameError:
    pass
else:
    _out = os.path.join(env.subst("$BUILD_DIR"), "generated")   # noqa: F821
    generate(os.path.join(env.subst("$PROJECT_DIR"), "web"), _out)  # noqa: F821
    env.Append(CPPPATH=[_out])                                  # noqa: F821
