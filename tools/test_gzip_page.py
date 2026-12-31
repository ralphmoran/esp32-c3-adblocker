import gzip
import os
import re
import unittest

from gzip_page import compact, header, page

WEB = os.path.join(os.path.dirname(__file__), "..", "web")


class GzipPageTest(unittest.TestCase):
    def test_the_real_page_survives_the_round_trip(self):
        html = page(WEB)
        body = re.search(r"\{([\d,]+)\}", header(html))[1]
        self.assertEqual(gzip.decompress(bytes(map(int, body.split(",")))).decode("utf-8"), html)
        self.assertLess(len(body.split(",")), len(html) // 2)

    def test_style_and_script_are_put_in(self):
        html = page(WEB)
        self.assertTrue(html.startswith("<!doctype html>"), html[:40])
        self.assertIn("<style>\n", html)
        self.assertIn("<script>\n", html)
        self.assertNotIn("<!-- app.js -->", html)

    def test_compacting_drops_only_indentation_and_whole_comment_lines(self):
        source = "  // note\n\n  const u = 'http://x';  // kept\n  /* gone */\n  <!-- gone -->\n  a b\n"
        self.assertEqual(compact(source), "const u = 'http://x';  // kept\na b\n")

    def test_output_is_reproducible(self):
        self.assertEqual(header("<p>"), header("<p>"))


if __name__ == "__main__":
    unittest.main()
