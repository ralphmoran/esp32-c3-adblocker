"""Compresses the dashboard page (src/page.h) into a byte array at build time.

src/page.h stays the file to edit; browsers unpack the result themselves.
Used by PlatformIO as a pre-build script; also importable for its tests.
"""
import gzip
import os

START, END = 'R"HTML(', ')HTML"'


def header(source):
    """The generated header for the page embedded in `source`."""
    html = source[source.index(START) + len(START):source.index(END)]
    data = gzip.compress(html.encode("utf-8"), 9, mtime=0)      # same input, same bytes
    return ("// Generated from src/page.h by tools/gzip_page.py. Do not edit.\n"
            "#pragma once\n"
            "static const uint8_t PAGE_GZ[] PROGMEM = {" + ",".join(map(str, data)) + "};\n")


def generate(source_path, out_dir):
    with open(source_path, encoding="utf-8") as f:
        text = header(f.read())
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
    generate(os.path.join(env.subst("$PROJECT_DIR"), "src", "page.h"), _out)  # noqa: F821
    env.Append(CPPPATH=[_out])                                  # noqa: F821
