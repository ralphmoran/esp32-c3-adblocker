import shutil
import subprocess
import sys
import tempfile
import unittest

from check_port_free import busy_message, holders


class PortCheckTest(unittest.TestCase):
    def test_silent_when_there_is_no_port_or_one_is_free(self):
        self.assertIsNone(busy_message([]))
        self.assertIsNone(busy_message(["a", "b"], lambda p: [("1", "x")] if p == "a" else []))

    def test_names_the_program_when_the_port_is_taken(self):
        message = busy_message(["/dev/x"], lambda p: [("42", "python")])
        self.assertIn("held by python (process 42)", message)
        self.assertIn("kill 42", message)

    @unittest.skipUnless(shutil.which("lsof"), "needs lsof")
    def test_finds_a_real_holder(self):
        with tempfile.NamedTemporaryFile() as f:
            child = subprocess.Popen([sys.executable, "-c", f"import sys,time; f=open({f.name!r}); print(1, flush=True); time.sleep(20)"],
                                     stdout=subprocess.PIPE)
            try:
                child.stdout.readline()
                self.assertIn(str(child.pid), [pid for pid, _ in holders(f.name)])
            finally:
                child.kill()
                child.wait()
                child.stdout.close()


if __name__ == "__main__":
    unittest.main()
