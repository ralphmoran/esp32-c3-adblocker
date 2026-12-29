"""Stops a USB upload early, with a readable reason, when another program holds the port.

Used by PlatformIO as an extra script; also importable for its tests.
"""
import glob
import subprocess

PATTERNS = ["/dev/cu.usbmodem*", "/dev/cu.usbserial*", "/dev/ttyACM*", "/dev/ttyUSB*"]


def holders(port):
    """[(pid, program)] holding the port; empty when lsof is missing."""
    try:
        out = subprocess.run(["lsof", "-Fpc", port], capture_output=True, text=True).stdout
    except OSError:
        return []
    found, pid = [], None
    for line in out.splitlines():
        if line[:1] == "p":
            pid = line[1:]
        elif line[:1] == "c" and pid:
            found.append((pid, line[1:]))
    return found


def busy_message(ports, find=holders):
    """A warning when every candidate port is taken, else None."""
    held = {port: find(port) for port in ports}
    if not held or not all(held.values()):
        return None
    lines = ["", "USB PORT BUSY - nothing was flashed."]
    for port, users in held.items():
        lines += [f"  {port} is held by {name} (process {pid})" for pid, name in users]
    pids = " ".join(sorted({pid for users in held.values() for pid, _ in users}))
    lines += ["Close the log viewer (adblock-watch or adblock-log: press Ctrl+C),",
              f"or run: kill {pids}", "Then flash again.", ""]
    return "\n".join(lines)


def _check(source, target, env):
    if env.subst("$UPLOAD_PROTOCOL") == "espota":     # over WiFi: no port involved
        return None
    port = env.subst("$UPLOAD_PORT")
    message = busy_message([port] if port else [p for g in PATTERNS for p in glob.glob(g)])
    if message:
        print(message)
        return 1
    return None


try:
    Import("env")                                     # noqa: F821 (provided by PlatformIO)
except NameError:
    pass
else:
    for goal in ("upload", "uploadfs"):
        env.AddPreAction(goal, _check)                # noqa: F821
