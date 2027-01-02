#!/usr/bin/env python3
"""Runs EspOS in Espressif's ESP32 emulator and checks its functions.

Needs qemu-system-xtensa, mkfs.fat and mtools, and these builds:
    tools/build.sh os qemu                              (also qemu_small, qemu_large and qemu_huge)
    tools/build.sh elf m5stack_core apps/hello          (also apps/keys, apps/snake and tests/drawing)
    tools/build.sh standalone qemu apps/hello           (also apps/snake)

Without argument, runs everything in turn. `test_qemu.py parallel` runs the parts below at the same time,
and `test_qemu.py <part>` only one of them: system, web or displays.
"""
import base64
import codecs
import functools
import hashlib
import http.server
import json
import os
import re
import shutil
import socket
import struct
import subprocess
import sys
import tempfile
import threading
import time
import urllib.error
import urllib.parse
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
        self.traffic = self.dir / "traffic.pcap"
        self.traffic_seen = 0
        self.log = ""
        self.pos = 0
        self.process = None
        self.decoder = codecs.getincrementaldecoder("utf-8")("replace")
        self.held = ""
        self.size = None            # of a display that is too large for the emulator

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
                "-nic", f"user,id=net,model=open_eth,hostfwd=tcp:127.0.0.1:{self.web}-:80",
                "-object", f"filter-dump,id=dump,netdev=net,file={self.traffic}",
                "-serial", "stdio", "-monitor", f"unix:{self.dir / 'monitor'},server,nowait", "-global", "driver=timer.esp32.timg,property=wdt_disable,value=true"]
        if sd:
            args += ["-drive", f"file={self.sd},if=sd,format=raw"]
        self.log, self.pos = "", 0
        self.traffic.unlink(missing_ok=True)
        self.traffic_seen = 0
        self.process = subprocess.Popen(args, stdin=subprocess.PIPE, stdout=subprocess.PIPE, stderr=subprocess.STDOUT)
        import os
        os.set_blocking(self.process.stdout.fileno(), False)

    def stop(self):
        if self.process:
            self.process.kill()
            self.process.wait()

    def receive(self, chunk):
        """A read can stop in the middle of a character, or of the end of a line: the rest comes with the next one."""
        text = self.held + self.decoder.decode(chunk)
        self.held = "\r" if text.endswith("\r") else ""
        self.log += text.removesuffix("\r").replace("\r\n", "\n")

    def expect(self, pattern, timeout=20):
        end = time.time() + timeout
        while True:
            chunk = self.process.stdout.read()
            if chunk:
                self.receive(chunk)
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
        def complete(image):
            size = re.match(rb"P6\n(\d+) (\d+)\n255\n", image)
            return size and len(image) >= size.end() + int(size[1]) * int(size[2]) * 3

        if self.size:
            return self.screen_memory()
        path = self.monitor("screen.ppm", "screendump {}", complete)
        _, size, _, pixels = path.read_bytes().split(b"\n", 3)
        width, height = map(int, size.split())

        def pixel(x, y):
            return tuple(pixels[(y * width + x) * 3:(y * width + x) * 3 + 3])
        pixel.width, pixel.height = width, height
        return pixel

    def screen_memory(self):
        """The emulator shows nothing above 800x600, but the image is in its memory all the same"""
        width, height = self.size
        length = width * height * 2
        pixels = self.monitor("screen.raw", "memsave 0x20000000 %d \"{}\"" % length, lambda image: len(image) == length).read_bytes()

        def pixel(x, y):
            c = struct.unpack_from("<H", pixels, (y * width + x) * 2)[0]
            r, g, b = c >> 11, c >> 5 & 63, c & 31
            return r << 3 | r >> 2, g << 2 | g >> 4, b << 3 | b >> 2
        pixel.width, pixel.height = width, height
        return pixel

    def monitor(self, name, command, complete):
        """Has the emulator write a file, and waits for all of it"""
        path = self.dir / name
        path.unlink(missing_ok=True)
        with socket.socket(socket.AF_UNIX) as monitor:
            monitor.connect(str(self.dir / "monitor"))
            monitor.sendall(f"{command.format(path)}\n".encode())
            end = time.time() + 10
            while not path.exists() or not complete(path.read_bytes()):
                if time.time() > end:
                    raise AssertionError("no image of the screen")
                time.sleep(0.05)
        return path

    def boot(self):
        self.expect(r"Type 'help'.*?\$ ", 40)

    def http(self, path, body=None, password=PASSWORD, content_type="application/json", method=None, raw=False):
        request = urllib.request.Request(f"http://127.0.0.1:{self.web}{path}", data=body, method=method)
        if body is not None:
            request.add_header("Content-Type", content_type)
        if password:
            request.add_header("Authorization", "Basic " + base64.b64encode(f"admin:{password}".encode()).decode())
        try:
            with urllib.request.urlopen(request, timeout=60) as response:      # large files are slow in the emulator
                data = response.read()
                return response.status, data if raw else data.decode()
        except urllib.error.HTTPError as e:
            return e.code, e.read().decode()


def pause(seconds):
    """Lets the board act. SLOW=2 in the environment doubles it, for a slower machine."""
    time.sleep(seconds * float(os.environ.get("SLOW", 1)))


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
    check("the page", b.http("/"), lambda r: r[0] == 200 and "Search for networks" in r[1] and "/*EOS_LANG*/" not in r[1])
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


def test_web_files(b):
    quote = urllib.parse.quote

    def post(route, **body):
        return b.http(route, json.dumps(body).encode())[0]

    def put(path, data, replace=""):
        return b.http(f"/api/file?path={quote(path)}{replace}", data, method="PUT", content_type="application/octet-stream")[0]

    def names(path):
        status, body = b.http("/api/files?path=" + quote(path))
        return {e["name"]: e["size"] for e in json.loads(body)} if status == 200 else status

    def get(path):
        return b.http("/api/file?path=" + quote(path), raw=True)

    check("files: no password is refused", b.http("/api/file?path=/data/x", b"x", method="PUT", password=None)[0], 401)
    check("files: the disks", sorted(names("/")), ["data", "sd"])
    check("files: a form from another site is refused",
          b.http("/api/delete", b'{"path":"/sd/bin"}', content_type="text/plain")[0], 415)
    data = bytes(range(256)) * 100 + b"end"
    for disk in ("/data", "/sd"):
        folder = f"{disk}/web é & 100%+"
        check(f"files: new folder in {disk}", (post("/api/mkdir", path=folder), post("/api/mkdir", path=folder)), (200, 409))
        check("files: upload", (put(f"{folder}/a.bin", data), put(f"{folder}/empty", b"")), (200, 200))
        check("files: the list", names(folder), {"a.bin": len(data), "empty": 0})
        check("files: download", get(f"{folder}/a.bin"), (200, data))
        check("files: replacing has to be asked for", (put(f"{folder}/a.bin", b"new"), get(f"{folder}/a.bin")[1] == data), (409, True))
        check("files: replace", (put(f"{folder}/a.bin", b"new", "&replace=1"), get(f"{folder}/a.bin")[1]), (200, b"new"))
        check("files: rename", (post("/api/rename", **{"from": f"{folder}/a.bin", "to": f"{folder}/b.bin"}),
                                post("/api/rename", **{"from": f"{folder}/b.bin", "to": f"{folder}/empty"}), names(folder)),
              (200, 409, {"b.bin": 3, "empty": 0}))
        check("files: nested folders", (post("/api/mkdir", path=f"{folder}/x"), put(f"{folder}/x/y", b"1")), (200, 200))
        check("files: delete a full folder", (post("/api/delete", path=folder), names(folder)), (200, 404))
    check("files: the disks can't be changed", (post("/api/delete", path="/data"), post("/api/delete", path="/data/.."),
                                                post("/api/rename", **{"from": "/sd", "to": "/data/sd"})), (400, 400, 400))
    check("files: nothing outside the disks", (get("/dev/uart/0")[0], put("/data/../dev/x", b"x"), names("/dev"), names("data")), (400,) * 4)
    check("files: bad URLs", (b.http("/api/files")[0], b.http("/api/files?path=/data%0")[0], b.http("/api/files?path=/data%00x")[0]), (400,) * 3)
    check("files: a long name is refused", put("/data/" + "a" * 250, b"x"), 400)
    check("files: an upload that doesn't fit", (put("/data/big", bytes(9 * 1024 * 1024 + 500000)), "big" in str(names("/data"))), (507, False))

    # An upload cut in the middle leaves nothing
    put("/data/keep", b"old")
    with socket.create_connection(("127.0.0.1", b.web)) as s:
        token = base64.b64encode(f"admin:{PASSWORD}".encode()).decode()
        s.sendall(f"PUT /api/file?path=/data/keep&replace=1 HTTP/1.1\r\nHost: x\r\nAuthorization: Basic {token}\r\n"
                  "Content-Length: 1000\r\n\r\nabc".encode())
        time.sleep(1)
    time.sleep(1)
    check("files: an interrupted upload keeps the old file", (get("/data/keep")[1], "keep.part" in names("/data")), (b"old", False))
    post("/api/delete", path="/data/keep")


def test_web_apps(b):
    def run(path):
        status, body = b.http("/api/run", json.dumps({"path": path}).encode())
        return status, json.loads(body)

    def result(timeout=30):
        end = time.time() + timeout
        while True:
            state = json.loads(b.http("/api/run")[1])
            if not state["running"] or time.time() > end:
                return state
            time.sleep(0.3)

    check("apps: the list", json.loads(b.http("/api/apps")[1]), lambda apps: {"path": "/sd/bin/hello.elf", "standalone": False} in apps
          and {"path": "/sd/bin/hello.bin", "standalone": True} in apps)
    check("apps: a missing app", (run("/sd/bin/nope.elf")[0], run("ls")[0]), (404, 404))
    check("apps: run", (run("/sd/bin/hello.elf")[0], result()), lambda t: t[0] == 200 and not t[1]["running"] and t[1]["result"] == 0
          and "Hello from /sd/bin/hello.elf" in t[1]["output"])
    check("apps: a file that isn't an app", (run("/sd/bin/junk.elf")[0], result()), lambda t: t[1]["result"] == 126 and "cannot be loaded" in t[1]["output"])
    quoted = "/data/it's \\ \"it\".elf"
    b.http("/api/file?path=" + urllib.parse.quote(quoted), (BUILD / "m5stack_core/elf-hello/hello.app.elf").read_bytes(), method="PUT")
    check("apps: a name with quotes", (run(quoted)[0], result()["output"]), lambda t: "Hello from" in t[1])
    b.http("/api/delete", json.dumps({"path": quoted}).encode())
    check("apps: one at a time", (run("/sd/bin/keys.elf")[0], time.sleep(1), run("/sd/bin/hello.elf")), lambda t: t[0] == 200 and t[2] == (409, {"error": "running"}))
    check("apps: the shell answers meanwhile", b.run("pwd"), "/data")
    b.run("keys send x back")
    check("apps: the end of the app", result(), lambda r: not r["running"] and "0x78" in r["output"])
    before = json.loads(b.http("/api/info")[1])["ram_free"]
    for _ in range(10):
        run("/sd/bin/hello.elf")
        result()
    time.sleep(1)
    after = json.loads(b.http("/api/info")[1])["ram_free"]
    check(f"apps: 10 runs leak no memory ({before} then {after} bytes)", before - after, lambda lost: lost < 200)


def test_gpio(b):
    def post(**body):
        status, answer = b.http("/api/gpio", json.dumps(body).encode())
        return next(p for p in json.loads(answer) if p["pin"] == body["pin"]) if status == 200 else (status, json.loads(answer)["error"])

    pins = {p["pin"]: p for p in json.loads(b.http("/api/gpio")[1])}
    check("gpio: the free pins", (pins[26]["mode"], pins[26]["input_only"], pins[34]["input_only"]), ("free", False, True))
    check("gpio: the pins of the board are hidden", [p for p in (1, 2, 3, 6, 11, 14, 24) if p in pins], [])
    check("gpio: and refused", (b.run("gpio 1 up"), b.run("gpio 6 up"), b.run("gpio 24 up"), b.run("gpio 34 up")),
          lambda t: "used by the board" in t[0] and "used by the board" in t[1] and "no such pin" in t[2] and "input only" in t[3])
    check("gpio: refused on the web", (post(pin=6, mode="out"), post(pin=26, mode="busy"), post(pin=26), post(pin=-1, mode="free"), post(pin=1000, mode="in")),
          ((400, "pin"), (400, "values"), (400, "values"), (400, "pin"), (400, "pin")))
    check("gpio: the connector", b.run("gpio header"), has("J1", "IO26  5 | 6  IO25"))
    check("gpio: output", (b.run("gpio 26 up"), b.run("gpio 26 down"), post(pin=26, mode="out", level=1)["level"], b.run("gpio 26")),
          lambda t: "output: high" in t[0] and "output: low" in t[1] and t[2] == 1 and "high" in t[3])
    check("gpio: input", (b.run("gpio 25 in up"), b.run("gpio 34 in")), lambda t: "input, pull-up" in t[0] and "input:" in t[1])
    check("gpio: PWM", (b.run("gpio 26 pwm 7.5 50"), b.run("gpio 26 pwm 100"), b.run("gpio 26 pwm 101"), b.run("gpio 26 pwm 5 9"), b.run("gpio 26 pwm nan")),
          lambda t: "pwm 7.5 % at 50 Hz" in t[0] and "pwm 100 % at 1000 Hz" in t[1] and all("the duty goes" in x for x in t[2:]))
    many = [post(pin=p, mode="pwm", duty=50, frequency=1000).__class__ for p in (16, 17, 18, 19, 21, 22, 23)]
    check("gpio: 7 PWM pins", many.count(dict), 6)
    b.run("gpio 16 off")
    check("gpio: a PWM pin can change its frequency", post(pin=17, mode="pwm", duty=1, frequency=10)["frequency"], 10)
    b.run("gpio 18 pwm 5 20000")
    check("gpio: 3 frequencies", b.run("gpio 19 pwm 5 5000"), has("too many PWM pins"))
    for pin in (17, 18, 19, 21, 22, 23, 25, 26, 34):
        b.run(f"gpio {pin} off")
    check("gpio: all free again", [p["pin"] for p in json.loads(b.http("/api/gpio")[1]) if p["mode"] != "free"], [])


def test_gpio_screen(b):
    """The first free pin, from the settings, with keys only"""
    def keys(*args, wait=1):
        b.run("keys send " + " ".join(args))
        pause(wait)

    pin = int(b.run("gpio").splitlines()[1].split()[0])
    state = lambda: b.run(f"gpio {pin}").split(None, 1)[1]
    keys("start", "next", "next", "next", "ok")         # Home > Settings
    if b.screen().width >= 480:
        keys("next")                                    # orientation: only with a touch screen
    keys("next", "next", "next", "next", "next", "ok")  # GPIO: the first pin is selected
    keys("ok")
    check("gpio screen: nothing changes before a choice", state(), "free")
    keys("ok")
    check("gpio screen: high", state(), "output: high")
    keys("next", "ok")
    check("gpio screen: low", state(), "output: low")
    keys("next", "ok")
    check("gpio screen: PWM starts at 0 %", state(), "pwm 0 % at 1000 Hz")
    keys("ok", "ok", "next", "ok")
    check("gpio screen: duty by steps", state(), "pwm 10 % at 1000 Hz")
    keys("next", "ok")
    keys("backspace backspace", "7,5", "enter")
    check("gpio screen: duty typed", state(), "pwm 7.5 % at 1000 Hz")
    keys("next", "next", "next", "ok")
    keys("backspace " * 4, "9", "enter")
    check("gpio screen: a bad frequency is refused", state(), "pwm 7.5 % at 1000 Hz")
    keys("backspace", "50", "enter")
    check("gpio screen: frequency typed", state(), "pwm 7.5 % at 50 Hz")
    keys("back")
    keys("next", "next", "ok")                          # after PWM, that is selected
    check("gpio screen: input with a pull-up", state(), has("input, pull-up"))      # the emulator has no resistors
    before = b.screen()
    b.run(f"gpio {pin} in down")
    pause(1.5)
    after = b.screen()
    picture = lambda s: [s(x, y) for y in range(46, 80) for x in range(8, s.width, 2)]
    check("gpio screen: shows a change made elsewhere", picture(before) != picture(after), True)
    keys("next", "next", "ok")
    check("gpio screen: released", state(), "free")
    keys("start")


def mdns_announces(b, name, timeout=15):
    """Looks for "<name>.local is at 10.0.2.15" in what the board sent since the last call."""
    end = time.time() + timeout
    while time.time() < end:
        data = b.traffic.read_bytes()
        at = max(b.traffic_seen, 24)            # the header of the file
        while at + 16 <= len(data):
            length = struct.unpack("<I", data[at + 8:at + 12])[0]
            packet = data[at + 16:at + 16 + length]
            if len(packet) < length:
                break
            at += 16 + length
            # An answer, from the UDP port of mDNS
            if packet[12:14] == b"\x08\0" and packet[23] == 17 and packet[34:36] == struct.pack(">H", 5353) and packet[44] & 0x80 \
                    and bytes([len(name)]) + name.encode() in packet and socket.inet_aton("10.0.2.15") in packet[42:]:
                b.traffic_seen = at
                return True
        b.traffic_seen = at
        time.sleep(0.3)
    return False


def serve_time(sock, seconds):
    while True:
        try:
            data, address = sock.recvfrom(100)
        except OSError:
            return
        now = struct.pack(">2I", seconds + 2208988800, 0)
        sock.sendto(struct.pack(">4B", 0x24, 1, 4, 0xEC) + bytes(8) + b"TEST" + now + data[40:48] + now + now, address)


def test_network_name_and_time(b):
    def settings(**body):
        return b.http("/api/settings", json.dumps(body).encode())[0]

    get = lambda: json.loads(b.http("/api/settings")[1])
    check("name: by default", (b.run("hostname"), mdns_announces(b, "espos")), ("espos (http://espos.local)", True))
    check("name: changed", (b.run("hostname Salon-2"), b.run("hostname"), mdns_announces(b, "salon-2")),
          ("", "salon-2 (http://salon-2.local)", True))
    check("name: bad ones", (b.run("hostname -x"), b.run("hostname a.b"), settings(hostname="é"), settings(hostname="a" * 33), get()["hostname"]),
          lambda t: "usage" in t[0] and "usage" in t[1] and t[2:] == (400, 400, "salon-2"))
    # With Internet access, the board may already have the real time
    check("time: the default server", get()["ntp"], "pool.ntp.org")
    b.run("ntp off")
    check("time: not synchronised", (get()["ntp"], get()["synced"]), ("", False))
    b.run('timezone UTC0')
    b.run('date "2026-07-01 12:00:00"')
    check("time: zone", (b.run("timezone CET-1CEST,M3.5.0,M10.5.0/3"), b.run("date")), lambda t: t[1].startswith("2026-07-01 14:00"))
    with socket.socket(socket.AF_INET, socket.SOCK_DGRAM) as server:
        server.bind(("127.0.0.1", 123))
        threading.Thread(target=serve_time, args=(server, 1798131600), daemon=True).start()       # 2026-12-24 17:00 UTC
        check("time: server", settings(ntp="10.0.2.2"), 200)
        end = time.time() + 20
        while not get()["synced"] and time.time() < end:
            time.sleep(0.5)
        check("time: synchronised", (get(), b.run("ntp"), b.run("date")),
              lambda t: t[0]["synced"] and t[0]["time"].startswith("2026-12-24 18:00") and "synchronised" in t[1] and t[2].startswith("2026-12-24 18:00"))
    check("time: off", (b.run("ntp off"), b.run("ntp")), ("", "off"))


def free_ram(b):
    return int(re.search(r"Free RAM: (\d+)", b.run("hello"))[1])


def test_elf(b):
    check("list", b.run("app list"), has("module      /sd/bin/hello.elf", "standalone  /sd/bin/hello.bin"))
    check("run by name, with arguments", b.run('hello one "two three"'),
          has("Hello from hello, on ESP32 emulator with EspOS ", "argument 1: one", "argument 2: two three"))
    check("run by path, into a file", (b.run("app run /sd/bin/hello.elf > /data/out"), b.run("cat /data/out")), lambda t: "Hello from" in t[1])
    b.run("rm /data/out")
    check("a file that isn't an app", b.run("junk"), has("cannot be loaded"))
    # The heap moves by a few bytes, and the network can take some once while this is measured: a leak loses every time
    for _ in range(2):
        before = free_ram(b)
        for _ in range(20):
            after = free_ram(b)
        if before - after < 80:
            break
    check(f"20 runs leak no memory ({before} then {after} bytes)", before - after, lambda lost: lost < 80)


def test_store(b, workdir):
    """A catalog served by this computer: install, update, refuse what is damaged, remove"""
    site = Path(workdir) / "store"
    site.mkdir(exist_ok=True)
    app = (BUILD / "m5stack_core/elf-hello/hello.app.elf").read_bytes()
    abi = int(re.search(r"#define EOS_ABI_VERSION (\d+)", (BUILD.parent / "components/eos_core/include/eos.h").read_text())[1])

    def publish(data, sha256=None):
        (site / "greet.elf").write_bytes(data)
        entry = {"id": "greet", "name": "Greet", "about": {"en": "Says hello."}, "size": len(data),
                 "sha256": sha256 or hashlib.sha256(data).hexdigest()}
        # an id that would lead out of the apps' folder is left out
        (site / "catalog.json").write_text(json.dumps({"abi": abi, "apps": [entry, dict(entry, id="../out")]}))

    class Quiet(http.server.SimpleHTTPRequestHandler):
        def log_message(self, *args):
            pass

    publish(app)
    server = http.server.ThreadingHTTPServer(("127.0.0.1", 0), functools.partial(Quiet, directory=str(site)))
    threading.Thread(target=server.serve_forever, daemon=True).start()
    try:
        b.run(f"store url http://10.0.2.2:{server.server_port}/")
        check("store: the catalog, without what has a bad name", b.run("store"), lambda t: "greet" in t and "Says hello." in t and "out" not in t)
        check("store: install", b.run("store install greet"), has("Greet installed"))
        check("store: installed, and it runs", (b.run("store"), b.run("app run /sd/bin/greet.elf")), lambda t: "installed" in t[0] and "Hello from" in t[1])
        publish(app + b"\0")
        check("store: a newer one is offered", b.run("store"), has("update"))
        publish(app + b"\0", sha256="0" * 64)
        check("store: what differs from the catalog is refused", (b.run("store install greet"), b.run("ls /sd/bin")),
              lambda t: "not what the catalog says" in t[0] and "greet.elf" in t[1] and ".new" not in t[1])
        check("store: remove", (b.run("store remove greet"), b.run("ls /sd/bin")), lambda t: "Greet removed" in t[0] and "greet" not in t[1])
        b.run("store url default")
    finally:
        server.shutdown()


def test_update(b, workdir):
    """A new version published by this computer: refuse what is damaged, install, and start from the other place"""
    site = Path(workdir) / "update"
    site.mkdir(exist_ok=True)
    image = (BUILD / "qemu/os/espos.bin").read_bytes()
    (site / "espos.bin").write_bytes(image)

    def publish(sha256=None):
        part = {"path": "espos.bin", "size": len(image), "sha256": sha256 or hashlib.sha256(image).hexdigest()}
        (site / "manifest.json").write_text(json.dumps({"version": "99.0.0", "builds": [{"parts": [part]}]}))

    class Quiet(http.server.SimpleHTTPRequestHandler):
        def log_message(self, *args):
            pass

    server = http.server.ThreadingHTTPServer(("127.0.0.1", 0), functools.partial(Quiet, directory=str(site)))
    threading.Thread(target=server.serve_forever, daemon=True).start()
    try:
        b.run(f"update url http://10.0.2.2:{server.server_port}/")
        publish("0" * 64)
        check("update: what differs from the manifest is refused", b.run("update install", 200), has("not what was announced"))
        publish()
        check("update: a newer one is seen", b.run("update"), has("published 99.0.0"))
        b.send("update install")
        b.expect("Restarting", 200)
        # a restart by software leaves the emulator's network card as it was, which the chip doesn't: a real reset
        with socket.socket(socket.AF_UNIX) as monitor:
            monitor.connect(str(b.dir / "monitor"))
            monitor.sendall(b"system_reset\n")
            time.sleep(0.5)
        b.expect(r"Type 'help'.*?\$ ", 120)
        check("update: it starts from the other place", b.log, has("Loaded app from partition at offset 0xd00000"))
        b.run("update url default")
    finally:
        server.shutdown()


def test_screen(b):
    """Uses the interface with simulated keys, and looks at what it did through the USB shell."""
    def keys(*args, wait=0.8):
        b.run("keys send " + " ".join(args))
        pause(wait)

    check("a display with buttons stays in landscape", b.run("screen portrait"), has("stays in landscape"))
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


def test_navigation(b):
    """Back, home and recent apps, on whatever size of display"""
    def keys(*args, wait=1):
        b.run("keys send " + " ".join(args))
        pause(wait)

    def look():
        """The right half, once it no longer changes: the time is above, and the free memory on the left."""
        last = None
        for _ in range(12):
            s = b.screen()
            now = [s(x, y) for y in range(84, 140, 3) for x in range(s.width // 2, s.width, 3)]
            if now == last:
                break
            last = now
            pause(0.6)
        return now

    def shows(wanted, same=True):
        """The keys can take a while to act on a busy machine"""
        for _ in range(6):
            if (look() in wanted) == same:
                return True
        return False

    b.run("rm /data/n.txt")
    keys("start")
    home = look()
    keys("next", "ok")
    check("another screen", shows([home], same=False), True)
    apps = look()
    keys("select")
    check("recent apps", shows([home, apps], same=False), True)
    keys("back")
    check("back to the screen below", shows([apps]), True)
    keys("start")
    check("home", shows([home]), True)
    keys("next", "ok", "ok", wait=3)                    # the first app
    keys("start", "select", "ok", wait=3)               # the last one again
    keys('"echo typed > /data/n.txt"', "enter")
    check("terminal after two apps", b.run("cat /data/n.txt"), "typed")
    keys("start", "next", "next", "next", "ok")         # Home > Settings
    if b.screen().width >= 480:
        keys("next")                                    # orientation: only with a touch screen
    keys("next", "next", "next", "next", "ok")          # name of the board
    keys("backspace " * 20, "salon", "enter")
    check("name set from the screen", b.run("hostname"), has("salon"))
    b.run("hostname espos")

    keys("start", "next", "next", "next", "ok")
    keys("next", "next", "next", "ok")                  # colours: the one in use is selected
    dark = look()
    keys("next", "ok")
    check("colour chosen on the screen", b.run("theme"), has("dark #4C8DF5"))
    check("command for the colours", b.run("theme light #C04020"), has("light #C04020"))
    look()
    s = b.screen()
    check("light background", sum(s(s.width - 2, 100)) > 600, True)       # next to the list
    check("bad colour", b.run("theme #12345"), has("usage"))
    b.run("theme dark green")
    check("first colours again", shows([dark]), True)
    keys("start")


def test_touch(b):
    """With the 480x320 display, that has a touch screen"""
    def touch(*args, wait=1):
        b.run("touch " + " ".join(map(str, args)))
        pause(wait)

    b.run("rm /data/t.txt")
    touch(240, 304)
    s = b.screen()
    home = [s(x, y) for y in range(28, 140, 3) for x in range(240, 480, 3)]
    touch(240, 10)                                      # status bar: quick settings
    s = b.screen()
    check("quick settings from the status bar", home != [s(x, y) for y in range(28, 140, 3) for x in range(240, 480, 3)], True)
    touch(240, 304)
    touch(244, 146)                                     # Settings
    b.run("keys send next next next next next ok")      # name of the board, further down
    pause(1.5)
    touch(240, 100)                                     # the field: opens the keyboard
    touch(26, 159, wait=0.3)                            # a
    touch(48, 231, wait=0.3)                            # ABC
    touch(72, 159, wait=0.3)                            # Z
    touch(430, 268)                                     # OK
    check("text typed with a finger", b.run("hostname"), has("esposaz"))
    b.run("hostname espos")

    b.run('echo one > /data/t.txt')
    b.run("edit /data/t.txt")
    pause(1.5)
    touch(12, 86)                                       # the end of the file, on its second line
    touch(26, 159, wait=0.3)                            # a
    touch(430, 268, wait=0.3)                           # Enter
    touch(74, 195, wait=0.3)                            # s
    touch(448, 43)                                      # Save
    b.run("theme")                                      # waits until it is done
    check("text edited with a finger", b.run("cat /data/t.txt"), "one\na\ns")
    b.run("rm /data/t.txt")

    touch(240, 304)
    touch(244, 60)                                      # Terminal
    b.run('keys send "app run /sd/bin/keys.elf > /data/t.txt" enter')
    pause(2)
    touch(200, 150)
    touch(200, 100, 300, 100)
    touch(200, 200, 200, 120)
    touch(200, 150, 800)                                # held: ends the app
    check("gestures are keys for an app", b.run("cat /data/t.txt"), lambda t: re.search(r"\nok\n(right\n)+(up\n)+$", t + "\n"))
    touch(26, 159, wait=0.3)                            # the keyboard of the terminal
    touch(430, 268)
    touch(240, 304)
    s = b.screen()
    check("home again, nothing highlighted", home == [s(x, y) for y in range(28, 140, 3) for x in range(240, 480, 3)], True)

    b.run("calibrate")
    pause(1)
    corners = [(20, 20), (459, 20), (20, 299), (459, 299)]
    s = b.screen()
    check("calibration: the first cross", (s(20, 20), s(459, 20)), ((255, 255, 255), (0, 0, 0)))
    for _ in corners:
        touch(240, 160, 500, wait=0.2)                  # misses them all: it asks again
    s = b.screen()
    check("calibration: a miss starts again", s(20, 20), (255, 255, 255))
    for x, y in corners:
        touch(479 - x, y, 500, wait=0.2)                # as if the panel was mounted the other way round
    pause(1)
    touch(479 - 240, 304)                               # home
    s = b.screen()
    check("calibration: back to the interface", home == [s(x, y) for y in range(28, 140, 3) for x in range(240, 480, 3)], True)
    touch(479 - 330, 60)                                # an icon on the right
    s = b.screen()
    check("calibration: the touches follow it", home != [s(x, y) for y in range(28, 140, 3) for x in range(240, 480, 3)], True)


def test_portrait(b):
    """With the 480x320 display, once test_touch() has left it calibrated as if the panel was the other way round"""
    def touch(*args, wait=1):
        b.run("touch " + " ".join(map(str, args)))
        pause(wait)

    def look():
        s = b.screen()
        return s.width, [s(x, y) for y in range(28, 60, 3) for x in range(0, s.width, 3)]

    def restart():
        """Not with reboot: the emulated ESP32 crashes at its second start"""
        b.stop()
        b.start()
        b.boot()
        pause(2)

    # With Internet access, the clock would replace the name on the home screen at any moment
    b.run("ntp off")
    restart()
    touch(240, 304)                                     # home, with nothing highlighted
    landscape = look()
    check("portrait: chosen", (b.run("screen portrait"), b.run("screen")), lambda t: "reboot" in t[0] and "landscape" in t[1])
    restart()
    home = look()
    check("portrait: the display is turned", (home[0], b.run("screen")), lambda t: t[0] == 320 and "portrait" in t[1])
    touch(56, 479 - 330)                                # Settings
    settings = look()
    check("portrait: the calibration made in landscape holds", settings != home, True)
    touch(160, 479 - 464)                               # home
    check("portrait: back to the home screen", look() == home, True)

    b.run("calibrate")
    pause(1)
    s = b.screen()
    check("portrait: the first cross", (s(20, 20), s(299, 20)), ((255, 255, 255), (0, 0, 0)))
    for x, y in ((20, 20), (299, 20), (20, 459), (299, 459)):
        touch(x, y, 500, wait=0.2)                      # the right way round this time
    pause(1)
    touch(56, 330)
    check("portrait: calibrated", look() == settings, True)
    touch(160, 464)
    touch(56, 246)                                      # Terminal
    touch(26, 318, wait=0.3)                            # a
    touch(26, 318, wait=0.3)
    b.run("keys send backspace backspace")
    b.run('keys send "echo "')
    touch(26, 318, wait=0.3)
    b.run('keys send " > /data/p.txt" enter')
    pause(1)
    check("portrait: the keyboard follows the finger", b.run("cat /data/p.txt"), "a")
    b.run("rm /data/p.txt")

    check("landscape: chosen", b.run("screen landscape"), has("reboot"))
    restart()
    touch(240, 304)
    check("landscape: as before", look() == landscape, True)
    touch(330, 60)                                      # an icon on the right
    check("landscape: the calibration made in portrait holds", look() != landscape, True)


def test_huge(b):
    """With the 1024x600 display: the home screen with pages, and the settings next to their list"""
    def touch(*args, wait=1.5):
        b.run("touch " + " ".join(map(str, args)))
        pause(wait)

    def look(left, top, right, bottom):
        """Once it no longer changes"""
        last = None
        for _ in range(12):
            s = b.screen()
            now = [s(x, y) for y in range(top, bottom, 4) for x in range(left, right, 4)]
            if now == last:
                break
            last = now
            pause(0.6)
        return now

    icons, menu, entry = (400, 50, 1000, 400), (0, 40, 350, 540), (370, 40, 1024, 540)
    b.run("rm /data/h.txt")
    b.run("ntp off")
    b.run("rm /data/home.txt")
    touch(512, 575)
    first = look(*icons)
    touch(449, 95, 1200)                                # held: the icons can be moved
    touch(449, 95, 770, 285, 1500)                      # Files, to an empty place
    check("huge: an icon stays where it is dropped", b.run("cat /data/home.txt"), has("6 files", "1 bluetooth"))
    touch(900, 495)                                     # done
    b.run("rm /data/home.txt")
    touch(512, 575)
    first = look(*icons)
    s = b.screen()
    check("huge: the wallpaper is there, not the plain gradient", len({s(x, 430) for x in range(0, 380)}) > 4, True)
    touch(900, 200, 500, 200)
    second = look(*icons)
    check("huge: the next page", second != first, True)
    touch(512, 20)
    touch(512, 575)
    check("huge: home comes back to the same page", look(*icons) == second, True)
    touch(500, 200, 900, 200)
    check("huge: the first page again", look(*icons) == first, True)

    touch(880, 485)                                     # Settings: opens on WiFi
    wifi, wifi_menu = look(*entry), look(*menu)
    touch(180, 330)                                     # Colours, in the list
    check("huge: another entry next to the list", (look(*entry) != wifi, look(*menu) != wifi_menu), (True, True))
    touch(595, 145)                                     # blue
    check("huge: colour chosen with a finger", b.run("theme"), has("dark #4C8DF5"))
    b.run("theme dark green")
    touch(180, 100)                                     # WiFi
    check("huge: the first entry again", (look(*entry) == wifi, look(*menu) == wifi_menu), (True, True))
    touch(180, 480)                                     # name of the board
    touch(700, 170)                                     # the field: opens the keyboard
    touch(55, 315, wait=0.5)                            # a
    touch(155, 315, wait=0.5)                           # z
    touch(920, 510)                                     # OK
    check("huge: text typed with a finger", b.run("hostname"), has("esposaz"))
    b.run("hostname espos")
    touch(205, 575)                                     # back: the list is already there
    check("huge: back to the home screen", look(*icons) == first, True)

    touch(929, 95)                                      # Calculator
    display, grid = (400, 40, 1024, 125), (0, 100, 1024, 540)
    for x, y in ((100, 285), (900, 390), (500, 490), (300, 390)):        # 4-(2
        touch(x, y, wait=0.5)
    b.run("keys send enter")
    result = look(*display)
    b.run("keys send delete 4 - ( 2 enter")
    check("huge: calculation with a finger", look(*display) == result, True)
    touch(512, 575)

    touch(500, 485)                                     # Terminal
    b.run('keys send "echo typed > /data/h.txt" enter')
    pause(1)
    check("huge: terminal", b.run("cat /data/h.txt"), "typed")
    b.run("rm /data/h.txt")
    b.run('keys send "app run /sd/bin/snake.elf" enter')
    pause(3)
    s = b.screen()
    check("huge: an app fills the display", (s(30, 300) != s(10, 300), s(30, 300) == s(992, 300)), (True, True))        # its walls
    b.run("keys send back start")
    touch(512, 575)
    check("huge: home after an app", look(*icons) == first, True)


def test_built_in(b):
    """The calculator and the minesweeper with keys, on whatever size of display"""
    def keys(*args, wait=1):
        b.run("keys send " + " ".join(args))
        pause(wait)

    def look(top, bottom):
        last = None
        for _ in range(12):
            s = b.screen()
            now = [s(x, y) for y in range(top, bottom, 2) for x in range(0, s.width, 2)]
            if now == last:
                break
            last = now
            pause(0.6)
        return now

    s = b.screen()
    # Under the status bar, and in the grid
    display = (18, 36) if s.width < 200 else (28, 68)
    grid = (40, 138) if s.width < 200 else (62, 210)
    keys("start", "next", "ok")
    keys("prev", "prev", "ok", wait=2)
    keys("delete", "7")
    seven = look(*display)
    keys("delete", "ok")                                # the first key of the grid
    check("calculator: a selected key", look(*display) == seven, True)
    keys("delete", "3", "+", "4")
    sum_ = look(*display)
    keys("delete", "1", "+", "2", "enter", "+", "4")
    check("calculator: goes on with a result", look(*display) == sum_ != seven, True)
    keys("start")
    keys("next", "ok", "prev", "prev", "ok", wait=2)
    check("calculator: comes back as it was", look(*display) == sum_, True)
    keys("backspace " * 3)
    keys("backspace", wait=1.5)                         # nothing left to delete: leaves

    keys("start", "next", "ok")
    keys("prev", "ok", wait=2)
    keys("n")
    closed = look(*grid)
    flag = "f" if s.width >= 480 else "back"            # the middle button held down, without a touch screen
    keys(flag)
    flagged = look(*grid)
    keys("ok")
    check("mines: a flag, that OK leaves", flagged != closed and look(*grid) == flagged, True)
    keys(flag)
    check("mines: the flag removed", look(*grid) == closed, True)
    keys("down", "right", "ok")
    opened = look(*grid)
    check("mines: squares opened", opened != closed, True)
    keys("start")
    keys("next", "ok", "prev", "ok", wait=2)
    check("mines: the game goes on", look(*grid) == opened, True)
    keys("n", "ok", "back" if s.width >= 480 else "esc")
    keys("start")


def test_editor(b):
    """The files and the text editor of the screen, on whatever size of display"""
    def keys(*args, wait=1):
        b.run("keys send " + " ".join(args))
        pause(wait)
        b.run("theme")                                  # waits until the screen is done: saving takes seconds here

    b.run("rm -rf /data/ed")
    b.run("mkdir /data/ed")
    b.run("edit /data/ed/a.txt")
    pause(1)
    keys("one", "enter", "two", "up", "home", "0", "end", "1")
    check("editor: nothing is written before saving", b.run("ls /data/ed"), lambda t: "a.txt" not in t)
    keys("select")                                      # recent apps and back, then home: the text stays
    keys("back")
    keys("tab", "x", "start")
    b.run("edit /data/ed/a.txt")
    pause(1)
    keys("y", "back")
    keys("ok")                                          # Save and close
    first, second = "0one1\txy\ntwo", "one1\txy\ntwo"
    check("editor: new file", b.run("cat /data/ed/a.txt"), first)
    keys("ok", wait=1.5)                                # Files, with this one selected
    keys("backspace", "delete", "z", "back")
    keys("next", "next", "ok")                          # Discard
    check("editor: changes discarded", b.run("cat /data/ed/a.txt"), first)
    keys("ok", wait=1.5)
    keys("delete", "back")
    b.run("edit /data/ed/b.txt")                        # asks about the first one instead
    pause(1)
    keys("ok")
    check("editor: another file doesn't lose the changes", b.run("cat /data/ed/a.txt"), second)
    keys("prev", "ok")                                  # New text file
    keys("c.txt", "enter", wait=1.5)
    keys("ok")                                          # the keyboard on the screen: a, then its last key, Enter
    keys("ok", "prev", "ok", "back")
    keys("back")
    keys("ok")
    check("editor: typed on the screen's keyboard", b.run("cat /data/ed/c.txt | wc -l"), "1")
    check("editor: not a file", (b.run("edit /data"), b.run("edit /x"), b.run("edit")), lambda t: "not a file" in t[0] and "not a file" in t[1] and "usage" in t[2])
    b.run("rm -r /data/ed")
    keys("start")


def test_editor_files(b):
    """What the editor of the screen keeps of a file. Needs the web server to make them."""
    def put(path, data):
        b.http("/api/file?path=" + path, data, method="PUT")

    def get(path):
        return b.http("/api/file?path=" + path, raw=True)[1]

    def edit(path, *typed):
        b.run("edit " + path)
        pause(2)
        b.run("keys send " + " ".join(typed) + " back")
        pause(2)
        b.run("keys send ok")
        pause(1)
        b.run("theme")                                  # waits until the file is saved

    text = "# Réglages\r\n\r\n\tnom = salon ; cœur, 10 €, 😀\r\nfin".encode()
    for disk in ("/data", "/sd"):
        put(f"{disk}/ed.txt", text)
        edit(f"{disk}/ed.txt", "!")
        check(f"editor: accents and ends of lines are kept in {disk}", get(f"{disk}/ed.txt"), b"!" + text)
        b.run(f"rm {disk}/ed.txt")
    for name, data in (("binary", bytes(range(256))), ("latin-1", "été".encode("latin-1")), ("too large", b"x" * 9000)):
        put("/data/ed.bin", data)
        edit("/data/ed.bin", "!")
        check(f"editor: a {name} file is left alone", get("/data/ed.bin"), data)
        b.run("rm /data/ed.bin")
    full = b"y" * 8191
    put("/data/ed.txt", full)
    edit("/data/ed.txt", "abc")
    check("editor: no more than it can open again", get("/data/ed.txt"), b"a" + full)
    b.run("rm /data/ed.txt")
    b.run("keys send start")


def test_bluetooth(b):
    """With simulated devices: the emulator has no radio. tests/test_hid.c checks the reports in detail."""
    def report(kind, number, *data):
        b.run(f"bt report {kind} {number} " + " ".join(f"{x:02x}" for x in data))

    def key(code):
        report(1, 1, 0, 0, code)
        report(1, 1, 0, 0, 0)

    check("bt scan", b.run("bt scan"), has("1   -45 dBm  keyboard  Clavier de test", "gamepad"))
    check("pairing with a code", b.run("bt connect 1"), has("Type 123456 on the keyboard", "Connected"))
    b.run("bt connect 2")
    b.run("bt connect 3")
    check("bt", b.run("bt"), has("on", "azerty", "keyboard  connected      Clavier de test  battery 80%", "mouse     connected"))

    b.run("keys send start")
    pause(1)
    x, y = -114 & 0xFFF, 60                             # from the middle of the screen to the terminal's icon
    move = [x & 0xFF, x >> 8 | (y & 0xF) << 4, y >> 4, 0]
    report(2, 3, 0, *move)
    report(2, 3, 1, 0, 0, 0, 0)
    pause(0.3)
    report(2, 3, 0, 0, 0, 0, 0)
    pause(1.5)
    b.run('keys send "echo "')
    key(0x14)
    key(0x1F)
    b.run('keys send " > /data/b.txt" enter')
    pause(1)
    check("click on the terminal, and typing in AZERTY", b.run("cat /data/b.txt"), lambda t: re.fullmatch("a+é+", t))

    b.run('keys send "app run /sd/bin/keys.elf > /data/b.txt" enter')
    pause(2)
    centre = (0x00, 0x80, 0x00, 0x80)
    report(4, 1, *centre, 1, 0x01, 0)                   # up and A
    report(4, 1, *centre, 0, 0, 0)
    report(4, 1, *centre, 0, 0x02, 0)                   # B: back
    report(4, 1, *centre, 0, 0, 0)
    pause(1)
    check("gamepad in an app", b.run("cat /data/b.txt"), has("up", "ok", "gamepad 0x11"))
    b.run("rm /data/b.txt")
    b.run("keys send start")
    b.run("bt forget 2")
    check("a forgotten device", b.run("bt"), lambda t: "Souris" not in t and "Manette" in t)


def test_drawing(b):
    red, green, blue, white, black = (255, 0, 0), (0, 255, 0), (0, 0, 255), (255, 255, 255), (0, 0, 0)
    b.run("keys send start ok")     # Home > Terminal
    pause(1.5)
    before = b.screen()
    b.run('keys send "drawing > /data/s.txt" enter')
    pause(3)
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
    pause(2)
    s = b.screen()
    check("the interface comes back", [s(x, y) for x in range(60, 320) for y in (5, 228)] == [before(x, y) for x in range(60, 320) for y in (5, 228)], True)
    width = re.search(r"text (\d+) (\d+)", b.run("cat /data/s.txt"))
    check("width of a text", width and width[1] == width[2] and int(width[1]) > 80, True)

    b.run('keys send "snake > /data/s.txt" enter')
    pause(6)                        # runs into the right wall
    b.run("keys send back")
    pause(1.5)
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
    check("started from the web: the answer comes before the restart", b.http("/api/run", b'{"path":"/sd/bin/hello.bin"}')[0], 200)
    b.expect(r"Hello from hello, on ESP32 emulator", 40)
    b.boot()


def first_boot(b):
    b.make_flash(BUILD / "qemu/os")
    b.make_sd()
    b.start()
    match, _ = b.expect(r"password '([a-z2-9]{12})'", 40)
    b.boot()
    return match[1]


def part_system(b, workdir):
    password = first_boot(b)
    check("the first password works on the web", b.http("/", password=password)[0], 200)
    check("passwd refuses a short password", b.run("passwd short"), has("usage"))
    b.run(f"passwd {PASSWORD}")
    test_files(b)
    test_screen(b)
    test_navigation(b)
    test_built_in(b)
    test_editor(b)
    test_editor_files(b)
    test_drawing(b)
    test_gpio_screen(b)


def part_web(b, workdir):
    first_boot(b)
    b.run(f"passwd {PASSWORD}")
    test_bluetooth(b)
    test_web(b)
    test_web_files(b)
    test_web_apps(b)
    test_gpio(b)
    test_network_name_and_time(b)
    test_elf(b)
    test_store(b, workdir)
    test_update(b, workdir)
    test_standalone(b)
    print(b.run("info"))
    b.run("theme light blue")
    b.stop()
    b.start(sd=False)
    b.boot()
    check("boots without an SD card", b.run("ls /"), lambda t: "sd" not in t)
    check("the settings survive a restart", (b.run("passwd"), b.run("wifi status"), b.run("theme")),
          lambda t: PASSWORD in t[0] and "Maison" in t[1] and "light #4C8DF5" in t[2])
    check("Bluetooth devices too", b.run("bt"), has("keyboard  not connected  Clavier de test", "gamepad"))
    check("the name and the time settings too", (b.run("hostname"), b.run("ntp"), mdns_announces(b, "salon-2")), lambda t: "salon-2" in t[0] and t[1:] == ("off", True))


def part_displays(b, workdir):
    b.make_sd()
    for size in ("small", "large"):
        print(f"-- {size} display")
        other = Board(workdir)
        other.flash = Path(workdir) / "other.bin"
        other.make_flash(BUILD / f"qemu_{size}/os")
        other.start()
        try:
            other.boot()
            test_navigation(other)
            test_built_in(other)
            test_editor(other)
            test_gpio_screen(other)
            if size == "large":
                test_touch(other)
                test_portrait(other)
        finally:
            other.stop()

    print("-- huge display")
    huge = Board(workdir)
    huge.flash = Path(workdir) / "huge.bin"
    huge.make_flash(BUILD / "qemu_huge/os")
    huge.size = (1024, 600)
    huge.start()
    try:
        huge.boot()
        test_huge(huge)
    finally:
        huge.stop()

    if (BUILD / "qemu/os-fr").exists():     # EOS_LANG=fr tools/build.sh os qemu: not built by the CI
        print("-- French")
        french = Board(workdir)
        french.flash = Path(workdir) / "french.bin"
        french.make_flash(BUILD / "qemu/os-fr")
        french.start()
        try:
            french.expect(r"password '([a-z2-9]{12})'", 40)
            french.boot()
            french.run(f"passwd {PASSWORD}")
            check("the web page has its French dictionary", french.http("/"),
                  lambda r: r[0] == 200 and '"@lang": "fr"' in r[1] and "Chercher les réseaux" in r[1] and "/*EOS_LANG*/" not in r[1])
            test_navigation(french)
        finally:
            french.stop()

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


PARTS = {"system": part_system, "web": part_web, "displays": part_displays}


def run_part(name):
    print(f"-- {name}")
    with tempfile.TemporaryDirectory() as workdir:
        b = Board(workdir)
        try:
            PARTS[name](b, workdir)
        except AssertionError as e:
            print(f"FAIL  {e}")
            check.failed += 1
        finally:
            b.stop()


def run_parallel():
    """Each part in its own process. Their output comes part by part, to stay readable."""
    with tempfile.TemporaryDirectory() as logs:
        running = {}
        for name in PARTS:
            with open(Path(logs) / name, "wb") as log:
                running[name] = subprocess.Popen([sys.executable, __file__, name], stdout=log, stderr=subprocess.STDOUT)
        failed = [name for name, process in running.items() if process.wait()]
        for name in PARTS:
            print((Path(logs) / name).read_text(errors="replace"))
    print(f"Failed: {', '.join(failed)}" if failed else "All parts passed")
    return 1 if failed else 0


def main():
    names = sys.argv[1:] or list(PARTS)
    if names == ["parallel"]:
        return run_parallel()
    if unknown := set(names) - set(PARTS):
        sys.exit(f"Unknown part: {', '.join(unknown)}")
    for name in names:
        run_part(name)
    print(f"\n{check.failed} failed" if check.failed else "\nAll passed")
    return 1 if check.failed else 0


if __name__ == "__main__":
    sys.exit(main())
