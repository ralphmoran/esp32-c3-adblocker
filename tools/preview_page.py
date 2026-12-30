"""Builds the dashboard with sample data, to check an edit without a board.

    python3 tools/preview_page.py    then open .pio/preview.html in a browser
"""
import os

from gzip_page import page

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))

if __name__ == "__main__":
    with open(os.path.join(ROOT, "tools", "preview_data.js"), encoding="utf-8") as f:
        html = page(os.path.join(ROOT, "web")).replace("<body>", "<body><script>" + f.read() + "</script>", 1)
    out = os.path.join(ROOT, ".pio", "preview.html")
    os.makedirs(os.path.dirname(out), exist_ok=True)
    with open(out, "w", encoding="utf-8") as f:
        f.write(html)
    print(out)
