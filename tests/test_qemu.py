#!/usr/bin/env python3
"""Runs EspOS in Espressif's ESP32 emulator and checks its functions.

Needs qemu-system-xtensa, mkfs.fat and mtools, and these builds:
    tools/build.sh os qemu
    tools/build.sh elf m5stack_core apps/hello          (also apps/keys, apps/snake and tests/drawing)
    tools/build.sh standalone qemu apps/hello           (also apps/snake)
"""
import base64
import json
import re
import shutil
import socket
import subprocess
import sys
import tempfile
import time
import urllib.error
import urllib.request
from pathlib import Path

ROOT = Path(__file__).resolve().parent.parent
BUILD = ROOT / "build"
PASSWORD = "test-password"


def free_port():
    with socket.socket() as s:
        s.bind(("127.0.0.1", 0))
        return s.getsockname()[1]


class Board:
    def __init__(self, workdir):
        self.dir = Path(workdir)
        self.flash = self.dir / "flash.bin"
        self.sd = self.dir / "sd.img"
        self.web = free_port()
        self.log = ""
        self.pos = 0
        self.process = None

    def make_flash(self, build):
        subprocess.run([sys.executable, "-m", "esptool", "--chip", "esp32", "merge_bin", "--fill-flash-size", "16MB",
                        "-o", str(self.flash), "@flash_args"], cwd=build, check=True, capture_output=True)

    def make_sd(self):
        with open(self.sd, "wb") as f:
            f.truncate(64 * 1024 * 1024)
        subprocess.run(["mkfs.fat", "-F", "32", str(self.sd)], check=True, capture_output=True)
        broken = self.dir / "broken.bin"
        image = (BUILD / "qemu/standalone-hello/hello.bin").read_bytes()
        broken.write_bytes(image[:100000] + bytes([image[100000] ^ 1]) + image[100001:])
        junk = self.dir / "junk.elf"
        junk.write_bytes(b"\x7fELF" + b"junk" * 100)
        subprocess.run(["mmd", "-i", str(self.sd), "::bin"], check=True)
        for source, name in ((BUILD / "m5stack_core/elf-hello/hello.app.elf", "hello.elf"),
                             (BUILD / "m5stack_core/elf-keys/keys.app.elf", "keys.elf"),
                             (BUILD / "m5stack_core/elf-drawing/drawing.app.elf", "drawing.elf"),
                             (BUILD / "m5stack_core/elf-snake/snake.app.elf", "snake.elf"),
                             (BUILD / "qemu/standalone-hello/hello.bin", "hello.bin"), (broken, "broken.bin"), (junk, "junk.elf")):
            subprocess.run(["mcopy", "-i", str(self.sd), str(source), f"::bin/{name}"], check=True)

    def start(self, sd=True):
        args = ["qemu-system-xtensa", "-nographic", "-machine", "esp32", "-m", "4M",
                "-drive", f"file={self.flash},if=mtd,format=raw",
                "-nic", f"user,model=open_eth,hostfwd=tcp:127.0.0.1:{self.web}-:80",
                "-serial", "stdio", "-monitor", f"unix:{self.dir / 'monitor'},server,nowait", "-global", "driver=timer.esp32.timg,property=wdt_disable,value=true"]
        if sd:
            args += ["-drive", f"file={self.sd},if=sd,format=raw"]
        self.log, self.pos = "", 0
        self.process = subprocess.Popen(args, stdin=subprocess.PIPE, stdout=subprocess.PIPE, stderr=subprocess.STDOUT)
        import os
        os.set_blocking(self.process.stdout.fileno(), False)

    def stop(self):
        if self.process:
            self.process.kill()
            self.process.wait()

    def expect(self, pattern, timeout=20):
        end = time.time() + timeout
        while True:
            chunk = self.process.stdout.read()
            if chunk:
                self.log += chunk.decode("utf-8", "replace").replace("\r\n", "\n")
            match = re.compile(pattern, re.S).search(self.log, self.pos)
            if match:
                before = self.log[self.pos:match.start()]
                self.pos = match.end()
                return match, before
            if time.time() > end or self.process.poll() is not None:
                raise AssertionError(f"no {pattern!r} in:\n{self.log[self.pos:][-1500:]}")
            time.sleep(0.02)

    def send(self, line):
        self.process.stdin.write(line.encode() + b"\r")
        self.process.stdin.flush()

    def run(self, line, timeout=60):   # deleting directories takes seconds in the emulator
        """Runs a command and returns what it printed."""
        self.send(line)
        self.expect(re.escape(line) + r"\s*?\n", timeout)
        output = self.expect(r"(?:^|\n)?/\S* \$ ", timeout)[1]
        # Printed when the shell on the screen isn't done yet: files are slow in the emulator
        return output.replace("waiting for the command of the other shell...\n", "").strip()

    def screen(self):
        """The display's content, as a function: (x, y) -> (red, green, blue)"""
        path = self.dir / "screen.ppm"
        path.unlink(missing_ok=True)
        with socket.socket(socket.AF_UNIX) as monitor:
            monitor.connect(str(self.dir / "monitor"))
            monitor.sendall(f"screendump {path}\n".encode())
            end = time.time() + 10
            while not path.exists() or path.stat().st_size < 320 * 240 * 3:
                if time.time() > end:
                    raise AssertionError("no image of the screen")
                time.sleep(0.05)
        header, size, _, pixels = path.read_bytes().split(b"\n", 3)
        width = int(size.split()[0])
        return lambda x, y: tuple(pixels[(y * width + x) * 3:(y * width + x) * 3 + 3])

    def boot(self):
        self.expect(r"Type 'help'.*?\$ ", 40)

    def http(self, path, body=None, password=PASSWORD, content_type="application/json"):
        request = urllib.request.Request(f"http://127.0.0.1:{self.web}{path}", data=body)
        if body is not None:
            request.add_header("Content-Type", content_type)
        if password:
            request.add_header("Authorization", "Basic " + base64.b64encode(f"admin:{password}".encode()).decode())
        try:
            with urllib.request.urlopen(request, timeout=10) as response:
                return response.status, response.read().decode()
        except urllib.error.HTTPError as e:
            return e.code, e.read().decode()


def check(name, got, wanted):
    ok = wanted(got) if callable(wanted) else got == wanted
    print(f"{'ok  ' if ok else 'FAIL'}  {name}" + ("" if ok else f"\n      got: {got!r}"), flush=True)
    check.failed += not ok


check.failed = 0
has = lambda *parts: lambda text: all(p in text for p in parts)


def test_files(b):
    check("cwd at start", b.run("pwd"), "/data")
    check("/ lists the mounts", b.run("ls /"), lambda t: t.split() == ["data", "<DIR>", "sd", "<DIR>"])
    b.run("rm -rf /data/t")
    check("mkdir and cd", (b.run("mkdir t"), b.run("cd t"), b.run("pwd")), ("", "", "/data/t"))
    check("nested mkdir -p, cd with ..", (b.run("mkdir -p a/b/c"), b.run("cd a/b/c/../../../a"), b.run("pwd")), ("", "", "/data/t/a"))
    check("cd ..", (b.run("cd .."), b.run("pwd")), ("", "/data/t"))
    check("cd to a missing directory", b.run("cd nope"), has("no such directory"))
    check("redirection and cat", (b.run("echo one > f.txt"), b.run("echo two >> f.txt"), b.run("cat f.txt")), ("", "", "one\ntwo"))
    check("quoted > is text", b.run('echo "a > b | c"'), "a > b | c")
    check("three-stage pipe", b.run("cat f.txt | cat | wc -l"), "2")
    check("input redirection", b.run("cat < f.txt"), "one\ntwo")
    check("cp and mv", (b.run("cp f.txt g.txt"), b.run("mv g.txt a/h.txt"), b.run("cat a/h.txt")), ("", "", "one\ntwo"))
    check("copy to the SD card and back", (b.run("cp f.txt /sd/f.txt"), b.run("mv /sd/f.txt back.txt"), b.run("cat back.txt")), ("", "", "one\ntwo"))
    check("mv removed the source", b.run("ls /sd"), lambda t: "f.txt" not in t)
    check("rm keeps directories", b.run("rm a"), has("Is a directory"))
    check("mount points can't be removed", (b.run("mv /sd /data/x"), b.run("ls /")), lambda t: "cannot" in t[0] and "sd" in t[1])
    check("rm -r", (b.run("cd /data"), b.run("rm -r t"), b.run("ls t")), lambda t: "cannot access" in t[2])
    check("df", b.run("df"), has("/data", "littlefs", "/sd", "fat"))
    check("unknown command", b.run("nope"), "nope: command not found")
    check("sd unmount and mount", (b.run("sd unmount"), b.run("ls /"), b.run("sd mount"), b.run("ls /sd")),
          lambda t: "sd" not in t[1] and "bin" in t[3])


def test_web(b):
    check("no password is refused", b.http("/", password=None)[0], 401)
    check("wrong password is refused", b.http("/api/info", password="wrong-password")[0], 401)
    check("the page", b.http("/"), lambda r: r[0] == 200 and "Chercher les réseaux" in r[1])
    status, body = b.http("/api/info")
    info = json.loads(body)
    check("info", (status, info["board"], [d["path"] for d in info["disks"]]), (200, "ESP32 emulator", ["/data", "/sd"]))
    check("scan", [n["ssid"] for n in json.loads(b.http("/api/wifi/scan")[1])], ['Maison "5G" <b>', "Invités"])
    good = json.dumps({"ssid": "Maison", "password": "12345678"}).encode()
    check("a form from another site is refused", b.http("/api/wifi", good, content_type="text/plain")[0], 415)
    check("a short WiFi password is refused", b.http("/api/wifi", b'{"ssid":"x","password":"short"}')[0], 400)
    check("bad JSON is refused", b.http("/api/wifi", b'{"ssid":')[0], 400)
    check("a large body is refused", b.http("/api/wifi", b"x" * 5000)[0], 400)
    check("WiFi settings are accepted", b.http("/api/wifi", good)[0], 200)
    check("the shell sees them", b.run("wifi status"), has("Maison"))


def free_ram(b):
    return int(re.search(r"Free RAM: (\d+)", b.run("hello"))[1])


def test_elf(b):
    check("list", b.run("app list"), has("module      /sd/bin/hello.elf", "standalone  /sd/bin/hello.bin"))
    check("run by name, with arguments", b.run('hello one "two three"'),
          has("Hello from hello, on ESP32 emulator with EspOS 0.3.0", "argument 1: one", "argument 2: two three"))
    check("run by path, into a file", (b.run("app run /sd/bin/hello.elf > /data/out"), b.run("cat /data/out")), lambda t: "Hello from" in t[1])
    b.run("rm /data/out")
    check("a file that isn't an app", b.run("junk"), has("cannot be loaded"))
    before = free_ram(b)
    for _ in range(20):
        after = free_ram(b)
    check(f"20 runs leak no memory ({before} then {after} bytes)", before - after, lambda lost: lost <= 0)


def test_screen(b):
    """Uses the interface with simulated keys, and looks at what it did through the USB shell."""
    def keys(*args, wait=0.8):
        b.run("keys send " + " ".join(args))
        time.sleep(wait)

    check("keys status", b.run("keys"), has("Face    none", "Layout  qwerty"))
    keys("ok", wait=1.5)        # Home > Terminal
    keys('"echo typed > /data/s.txt"', "enter")
    check("typing in the terminal", b.run("cat /data/s.txt"), "typed")
    b.run("keys layout azerty")
    keys('"echo "')
    b.run("keys code 0x71 0x5a 0x92 0xa1")      # the keys printed A, W, Alt + E, and Alt + K that does nothing
    keys('" > /data/s.txt"', "enter")
    check("AZERTY and accents", b.run("cat /data/s.txt"), "aWé")
    b.run("keys map 0x24 up")
    check("changed key", b.run("keys"), has("Layout  azerty", "0x24  up"))
    b.run("keys code 0x24")
    keys("backspace " * 4 + "2.txt", "enter", wait=2)
    check("history with a changed key", b.run("cat /data/s2.txt"), "aWé")
    b.run("keys reset")
    b.run("keys layout qwerty")

    keys('"app run /sd/bin/keys.elf > /data/s.txt"', "enter", wait=2)
    keys("x", "up", "start", "back")
    check("an app reads the keys", b.run("cat /data/s.txt"), has("0x78\nup\nstart"))

    keys("start", "next", "next", "ok", wait=1.5)       # Home > WiFi
    keys("ok", wait=2.5)                                # scan
    keys("ok", wait=1)                                  # first network
    keys("motdepasse", "enter", wait=1)
    check("WiFi set up from the screen", b.run("wifi status"), has('Maison "5G"'))
    b.run("wifi forget")
    keys("start")


def test_drawing(b):
    red, green, blue, white, black = (255, 0, 0), (0, 255, 0), (0, 0, 255), (255, 255, 255), (0, 0, 0)
    before = b.screen()
    b.run("keys send start ok")     # Home > Terminal
    time.sleep(1.5)
    b.run('keys send "drawing > /data/s.txt" enter')
    time.sleep(3)
    s = b.screen()
    check("fill, cut at the edges", [s(0, 0), s(9, 9), s(10, 9), s(9, 10), s(319, 239)], [red, red, blue, blue, blue])
    check("rectangle", [s(20, 20), s(69, 49), s(21, 21), s(70, 49), s(20, 50)], [green, green, blue, blue, blue])
    check("lines", [s(100, 20), s(130, 35), s(160, 50), s(160, 60), s(155, 80), s(150, 100)], [green] * 3 + [red] * 3)
    check("circle", [s(200, 60), s(260, 60), s(230, 30), s(230, 90), s(210, 60), s(230, 60), s(245, 60), s(247, 60)],
          [white] * 4 + [blue, red, red, blue])
    check("image", [s(40, 100), s(43, 103), s(44, 100), s(47, 103), s(48, 100), s(316, 100), s(319, 103), s(319, 104)],
          [red, red, green, green, blue, red, red, blue])
    accent = [s(x, y) for x in range(20, 40) for y in range(130, 141)]
    check("big text with its accent", (black in accent, white in accent), (True, True))
    check("text cut at the edge", white in [s(x, y) for x in range(290, 320) for y in range(200, 213)], True)
    b.run("keys send x")
    time.sleep(2)
    s = b.screen()
    check("the interface comes back", [s(x, 5) for x in (2, 160)], [before(x, 5) for x in (2, 160)])
    width = re.search(r"text (\d+) (\d+)", b.run("cat /data/s.txt"))
    check("width of a text", width and width[1] == width[2] and int(width[1]) > 80, True)

    b.run('keys send "snake > /data/s.txt" enter')
    time.sleep(6)                   # runs into the right wall
    b.run("keys send back")
    time.sleep(1.5)
    check("snake ends", b.run("cat /data/s.txt"), has("Best score:"))
    b.run("keys send start")


def test_standalone(b):
    check("a damaged image is refused", b.run("app run /sd/bin/broken.bin", 60), has("app: /sd/bin/broken.bin"))
    for attempt in ("first start", "second start, no copy"):
        b.send("app run /sd/bin/hello.bin")
        _, before = b.expect(r"Starting /sd/bin/hello.bin", 60)
        check(f"{attempt}: image copied only when needed", "Installing" in before, attempt == "first start")
        b.expect(r"Hello from hello, on ESP32 emulator", 40)
        b.expect(r"hello: finished with code 0\s+Returning to EspOS", 20)
        b.boot()
        check(f"{attempt}: back in EspOS", b.run("pwd"), "/data")


def main():
    with tempfile.TemporaryDirectory() as workdir:
        b = Board(workdir)
        b.make_flash(BUILD / "qemu/os")
        b.make_sd()
        try:
            b.start()
            match, _ = b.expect(r"password '([a-z2-9]{12})'", 40)
            b.boot()
            check("the first password works on the web", b.http("/", password=match[1])[0], 200)
            check("passwd refuses a short password", b.run("passwd short"), has("usage"))
            b.run(f"passwd {PASSWORD}")
            test_files(b)
            test_screen(b)
            test_drawing(b)
            test_web(b)
            test_elf(b)
            test_standalone(b)
            print(b.run("info"))
            b.stop()
            b.start(sd=False)
            b.boot()
            check("boots without an SD card", b.run("ls /"), lambda t: "sd" not in t)
            check("the settings survive a restart", (b.run("passwd"), b.run("wifi status")), lambda t: PASSWORD in t[0] and "Maison" in t[1])

            standalone = Board(workdir)
            standalone.flash = Path(workdir) / "alone.bin"
            standalone.make_flash(BUILD / "qemu/standalone-hello")
            standalone.start(sd=False)
            try:
                standalone.expect(r"Hello from hello, .*finished with code 0", 40)
                check("standalone image flashed on its own", True, True)
            finally:
                standalone.stop()
            standalone.make_flash(BUILD / "qemu/standalone-snake")
            standalone.start(sd=False)
            try:
                time.sleep(8)
                s = standalone.screen()
                check("standalone app that draws", [s(0, 0), s(2, 100)], [(16, 20, 16), (57, 77, 74)])
            finally:
                standalone.stop()
        except AssertionError as e:
            print(f"FAIL  {e}")
            check.failed += 1
        finally:
            b.stop()
    print(f"\n{check.failed} failed" if check.failed else "\nAll passed")
    return 1 if check.failed else 0


if __name__ == "__main__":
    sys.exit(main())
