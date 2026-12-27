#!/usr/bin/env python3
"""Checks in the ESP32-S3 emulator what apps get from the system there: PSRAM, downloads, images.

Needs qemu-system-xtensa, Pillow, and:
    tests/https/make.sh
    tools/build.sh os qemu_s3
    tools/build.sh elf onx2432g028 tests/download
"""
import io
import json
import ssl
import subprocess
import sys
import tempfile
import threading
import time
from http.server import BaseHTTPRequestHandler, ThreadingHTTPServer
from pathlib import Path

from PIL import Image

from test_qemu import BUILD, PASSWORD, Board, check, has

CERTIFICATES = Path(__file__).resolve().parent / "https"


class S3Board(Board):
    """The same tools, with another chip and no SD card. The apps are sent through the web page."""
    def make_flash(self, build):
        subprocess.run([sys.executable, "-m", "esptool", "--chip", "esp32s3", "merge_bin", "--fill-flash-size", "16MB",
                        "-o", str(self.flash), "@flash_args"], cwd=build, check=True, capture_output=True)

    def arguments(self):
        return ["qemu-system-xtensa", "-nographic", "-machine", "esp32s3", "-m", "8M",
                "-drive", f"file={self.flash},if=mtd,format=raw",
                "-nic", f"user,model=open_eth,hostfwd=tcp:127.0.0.1:{self.web}-:80",
                "-serial", "stdio", "-monitor", f"unix:{self.dir / 'monitor'},server,nowait",
                "-global", "driver=timer.esp32s3.timg,property=wdt_disable,value=true"]

    def start(self):
        import os
        self.log, self.pos = "", 0
        self.process = subprocess.Popen(self.arguments(), stdin=subprocess.PIPE, stdout=subprocess.PIPE, stderr=subprocess.STDOUT)
        os.set_blocking(self.process.stdout.fileno(), False)

    def upload(self, source, path):
        folder = path.rsplit("/", 1)[0]
        self.run(f"mkdir -p {folder}")
        status = self.http(f"/api/file?path={path}&replace=1", Path(source).read_bytes(), method="PUT")[0]
        assert status == 200, f"{path}: {status}"


class Server(ThreadingHTTPServer):
    """What the board downloads. Counts the connections."""
    def __init__(self, files, secure=False):
        super().__init__(("127.0.0.1", 0), Handler)
        self.files = files
        self.connections = 0
        self.requests = []
        if secure:
            context = ssl.SSLContext(ssl.PROTOCOL_TLS_SERVER)
            context.load_cert_chain(CERTIFICATES / "server.pem", CERTIFICATES / "server.key")
            self.socket = context.wrap_socket(self.socket, server_side=True, do_handshake_on_connect=False)
        self.url = f"http{'s' if secure else ''}://10.0.2.2:{self.server_port}"
        threading.Thread(target=self.serve_forever, daemon=True).start()

    def handle_error(self, request, client_address):
        pass        # connections that the board cuts


class Handler(BaseHTTPRequestHandler):
    protocol_version = "HTTP/1.1"

    def setup(self):
        super().setup()
        self.server.connections += 1

    def log_message(self, *args):
        pass

    def do_GET(self):
        self.server.requests.append(self.path)
        if self.path == "/moved":
            self.send_response(302)
            self.send_header("Location", self.server.url + "/text")
            self.send_header("Content-Length", "5")
            self.end_headers()
            self.wfile.write(b"moved")
        elif self.path == "/downgrade":
            self.send_response(302)
            self.send_header("Location", "http://10.0.2.2:1/text")
            self.send_header("Content-Length", "0")
            self.end_headers()
        elif self.path == "/short":
            self.send_response(200)
            self.send_header("Content-Length", "50000")
            self.end_headers()
            self.wfile.write(b"x" * 20000)
            self.close_connection = True
        elif self.path == "/trickle":
            self.send_response(200)
            self.send_header("Content-Length", "1000000")
            self.end_headers()
            for _ in range(100):
                self.wfile.write(b"x" * 10000)
                time.sleep(0.2)
        elif self.path == "/slow":
            time.sleep(5)
            self.answer(b"late")
        elif self.path == "/chunked":
            self.send_response(200)
            self.send_header("Transfer-Encoding", "chunked")
            self.end_headers()
            for part in (b"abc" * 1000, b"def" * 1000):
                self.wfile.write(b"%x\r\n%s\r\n" % (len(part), part))
            self.wfile.write(b"0\r\n\r\n")
        elif self.path.split("?")[0] in self.server.files:
            self.answer(self.server.files[self.path.split("?")[0]])
        else:
            self.answer(b"<html>not here</html>", 404)

    def answer(self, body, status=200):
        self.send_response(status)
        self.send_header("Content-Length", str(len(body)))
        self.end_headers()
        self.wfile.write(body)


def checksum(data):
    value = 0
    for byte in data:
        value = (value * 31 + byte) & 0xFFFFFFFF
    return f"{len(data)} bytes, sum {value:08x}"


def jpeg(size, color, **options):
    out = io.BytesIO()
    Image.new("RGB", size, color).save(out, "JPEG", quality=90, **options)
    return out.getvalue()


def test_downloads(b):
    big = bytes(i * 7 % 256 for i in range(90000))
    files = {"/text": "Dobrý deň".encode(), "/big": big, "/empty": b"", "/too-big": bytes(100001),
             "/red.jpg": jpeg((224, 150), (255, 0, 0)), "/progressive.jpg": jpeg((40, 40), (0, 0, 255), progressive=True),
             "/cut.jpg": jpeg((224, 150), (255, 0, 0))[:700]}
    plain, secure = Server(files), Server(files, secure=True)
    get = lambda server, path, *more: b.run(" ".join(["download", server.url + path, *more]), 60)

    for server in (plain, secure):
        kind = server.url.split(":")[0]
        check(f"{kind}: a text", get(server, "/text"), has("ESP_OK", checksum(files["/text"])))
        check(f"{kind}: a large file", get(server, "/big"), has("ESP_OK", checksum(big)))
        check(f"{kind}: in pieces", get(server, "/chunked"), has("ESP_OK", checksum(b"abc" * 1000 + b"def" * 1000)))
        check(f"{kind}: a redirection", get(server, "/moved"), has("ESP_OK", checksum(files["/text"])))
        check(f"{kind}: an empty file", get(server, "/empty"), has("ESP_OK", "0 bytes"))
        check(f"{kind}: a missing file", get(server, "/nope"), has("ESP_ERR_NOT_FOUND"))
        check(f"{kind}: one connection for all that", server.connections, lambda n: n <= 2)
        check(f"{kind}: a file above the limit", get(server, "/too-big"), has("ESP_ERR_INVALID_SIZE"))
        check(f"{kind}: works after a refusal", get(server, "/text"), has("ESP_OK"))
        start = time.time()
        check(f"{kind}: giving up", get(server, "/slow", "10"), has("ESP_ERR_NOT_FINISHED"))
        check(f"{kind}: giving up is quick", time.time() - start, lambda t: t < 4)
        check(f"{kind}: works after giving up", get(server, "/text"), has("ESP_OK"))
    check("a server that isn't there", b.run("download http://10.0.2.2:1/", 60), has("ESP_FAIL"))
    check("a bad address", b.run("download ftp://10.0.2.2/x"), has("ESP_ERR_INVALID_ARG"))
    check("a certificate for another name is refused", b.run(f"download https://10.0.2.2.nip.invalid:{secure.server_port}/text", 60), has("ESP_FAIL"))

    check("https is not left for http", get(secure, "/downgrade"), has("ESP_FAIL"))

    check("a JPEG image", get(plain, "/red.jpg"), lambda t: "ESP_OK, 224x150" in t and "first f800, last f800" in t)
    check("a progressive JPEG is refused", get(plain, "/progressive.jpg"), has("ESP_ERR_NOT_SUPPORTED"))
    check("a cut JPEG is refused", get(plain, "/cut.jpg"), has("ESP_ERR_INVALID_ARG"))

    free = lambda: json.loads(b.http("/api/info")[1])["ram_free"]
    time.sleep(7)           # the connection and its task end
    before = free()
    for _ in range(5):
        get(secure, "/big")
    time.sleep(7)
    after = free()
    check(f"downloads leak no memory ({before} then {after})", before - after, lambda lost: lost < 300)


def test_wget(b):
    big = bytes(i * 7 % 251 for i in range(700000))       # more than the internal memory
    files = {"/dir/big.bin": big, "/text": "Dobrý deň\n".encode(), "/empty": b"", "/dir/": b"index"}
    plain, secure = Server(files), Server(files, secure=True)
    content = lambda path: b.http(f"/api/file?path={path}", raw=True)[1]

    b.run("mkdir -p /data/w")
    b.run("cd /data/w")
    for server in (plain, secure):
        kind = server.url.split(":")[0]
        check(f"wget {kind}: a file of 700 KB", b.run(f"wget {server.url}/dir/big.bin?a=1", 120), has("big.bin: 700000 bytes"))
        check(f"wget {kind}: its content", content("/data/w/big.bin") == big, True)
        b.run("rm big.bin")
    check("wget: chosen name", (b.run(f"wget -O /data/w/n.txt {plain.url}/text"), b.run("cat n.txt")), lambda t: "/data/w/n.txt: 12 bytes" in t[0] and t[1] == "Dobrý deň")
    check("wget: printed", b.run(f"wget -O - {secure.url}/text"), "Dobrý deň")
    check("wget: into a pipe", b.run(f"wget -O - {plain.url}/text | wc -c"), has("12"))
    check("wget: a folder of the server", b.run(f"wget {plain.url}/dir/"), has("index.html: 5 bytes"))
    check("wget: into a directory", b.run(f"wget -O /data {plain.url}/text"), has("/data/text: 12 bytes"))
    check("wget: without http://", b.run(f"wget {plain.url[7:]}/text"), has("text: 12 bytes"))
    check("wget: an empty file", (b.run(f"wget {plain.url}/empty"), b.run("ls")), lambda t: "empty: 0 bytes" in t[0] and "empty" in t[1])
    check("wget: a missing file leaves the old one", (b.run(f"wget -O n.txt {plain.url}/nope"), b.run("cat n.txt")), lambda t: "no such file" in t[0] and t[1] == "Dobrý deň")
    check("wget: a cut download leaves the old one", (b.run(f"wget -O n.txt {plain.url}/short"), b.run("cat n.txt")), lambda t: "connection lost" in t[0] and t[1] == "Dobrý deň")
    check("wget: no such directory", b.run(f"wget -O /data/none/x {plain.url}/text"), has("cannot write"))
    check("wget: no server", b.run("wget http://10.0.2.2:1/x", 60), has("no answer"))
    check("wget: usage", (b.run("wget"), b.run("wget -x y")), lambda t: all("usage" in line for line in t))

    b.send(f"wget {plain.url}/trickle")
    b.expect(r"\d+ %  \d+ of 976 KB", 20)
    start = time.time()
    b.process.stdin.write(b"\x03")
    b.process.stdin.flush()
    b.expect(r"wget: stopped.*?\$ ", 20)
    check("wget: Ctrl+C stops it", time.time() - start, lambda t: t < 2)
    time.sleep(1.5)
    check("wget: nothing is left of what failed", b.run("ls"), lambda t: ".part" not in t and "trickle" not in t)
    b.run("cd /data")
    b.run("rm -r /data/w /data/text")


def test_orientation(b):
    """Chosen with a finger in the settings: the board restarts"""
    def touch(x, y):
        b.run(f"touch {x} {y}")
        time.sleep(1.5)

    def choose():
        b.run("keys send start next next next ok")      # Home > Settings
        time.sleep(1.5)
        b.run("keys send next next next next ok")       # Orientation
        time.sleep(1.5)

    b.run("echo one > /data/o.txt")
    b.run("edit /data/o.txt")
    time.sleep(1.5)
    b.run("keys send x")
    choose()
    b.run("keys send ok")                               # not before the text is saved: back to the editor
    time.sleep(1.5)
    b.run("keys send back")
    time.sleep(1.5)
    b.run("keys send ok")
    time.sleep(1.5)
    check("orientation: an unsaved text stops it", b.run("cat /data/o.txt"), "xone")
    b.run("rm /data/o.txt")

    check("orientation: landscape at first", b.screen().width, 320)
    choose()
    touch(160, 90)                                      # the one in use
    choose()
    b.send("touch 160 130")                             # Portrait
    b.boot()
    time.sleep(2)
    check("orientation: portrait", (b.run("screen"), b.screen().width), lambda t: "portrait" in t[0] and t[1] == 240)
    choose()
    b.send("touch 120 117")                             # Landscape
    b.boot()
    time.sleep(2)
    check("orientation: landscape again", (b.run("screen"), b.screen().width), lambda t: "landscape" in t[0] and t[1] == 320)


def main():
    with tempfile.TemporaryDirectory() as workdir:
        b = S3Board(workdir)
        b.make_flash(BUILD / "qemu_s3/os")
        try:
            b.start()
            b.boot()
            b.run(f"passwd {PASSWORD}")
            time.sleep(2)
            b.upload(BUILD / "onx2432g028/elf-download/download.app.elf", "/data/bin/download.elf")
            test_downloads(b)
            test_wget(b)
            test_orientation(b)
        finally:
            b.stop()
            Path("/tmp/s3.log").write_text(b.log)
    print(f"\n{check.failed} failed" if check.failed else "\nAll passed")
    sys.exit(check.failed > 0)


if __name__ == "__main__":
    main()
