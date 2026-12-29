import gzip
import os
import re
import unittest

from gzip_page import header

PAGE = os.path.join(os.path.dirname(__file__), "..", "src", "page.h")


class GzipPageTest(unittest.TestCase):
    def test_the_real_page_survives_the_round_trip(self):
        with open(PAGE, encoding="utf-8") as f:
            source = f.read()
        body = re.search(r"\{([\d,]+)\}", header(source))[1]
        html = gzip.decompress(bytes(map(int, body.split(",")))).decode("utf-8")
        self.assertTrue(html.startswith("<!doctype html>"), html[:40])
        self.assertTrue(html.endswith("</html>"), html[-40:])
        self.assertIn(html, source)
        self.assertLess(len(body.split(",")), len(html) // 2)

    def test_output_is_reproducible(self):
        self.assertEqual(header('R"HTML(<p>)HTML"'), header('R"HTML(<p>)HTML"'))


if __name__ == "__main__":
    unittest.main()
