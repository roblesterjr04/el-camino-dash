#!/usr/bin/env python3
"""The console's web page in a browser without a console: serves web_page.h with the firmware's own console_web.cpp
answering for a simulated car. Firmware uploads are not simulated. Usage: web.py [PORT]   then open http://localhost:8064"""
import http.server
import pathlib
import re
import subprocess
import sys
import tempfile
import urllib.parse

ROOT = pathlib.Path(__file__).resolve().parents[2] / "firmware"
CON, CAN = ROOT / "esp32s3_console", ROOT / "elc_can"
exe = pathlib.Path(tempfile.mkdtemp()) / "web"
subprocess.run(["c++", "-std=c++17", "-O1", f"-I{CON}/src", f"-I{CAN}/include", f"{CON}/test/host/test_console_web.cpp",
                *[f"{CON}/src/{f}.cpp" for f in ("console_web", "console_ui", "ir_remote", "sensor_test")],
                *[f"{CAN}/src/{f}.cpp" for f in ("elc_can_codec", "elc_chan", "elc_chan_msg", "accessory_can")],
                "-o", str(exe)], check=True)
car = subprocess.Popen([str(exe), "--serve"], stdin=subprocess.PIPE, stdout=subprocess.PIPE, text=True)


def ask(line):
    car.stdin.write(line + "\n")
    car.stdin.flush()
    return car.stdout.readline().rstrip("\n")


class Handler(http.server.BaseHTTPRequestHandler):
    def reply(self, body, kind="application/json", code=200):
        self.send_response(code)
        self.send_header("Content-Type", kind)
        self.end_headers()
        self.wfile.write(body.encode())

    def do_GET(self):
        if self.path in ("/diag", "/settings", "/test"):
            self.reply(ask(self.path[1:]))
        elif self.path == "/status":
            self.reply('{"progress":0,"busy":false,"text":"Ready."}')
        else:
            self.reply(re.search(r'R"HTML\((.*)\)HTML"', (CON / "src/web_page.h").read_text(), re.S).group(1), "text/html")

    def do_POST(self):
        body = self.rfile.read(int(self.headers.get("Content-Length", 0)))
        if self.path != "/set":
            return self.reply("Uploads are not simulated", "text/plain", 500)
        q = urllib.parse.parse_qs(body.decode())
        r = ask("set %s %s" % tuple(re.sub(r"\s", "_", q.get(k, ["?"])[0]) for k in ("id", "v")))
        self.reply(r, "text/plain", 200 if r == "ok" else 400)

    def log_message(self, *a):
        pass


port = int(sys.argv[1]) if len(sys.argv) > 1 else 8064
print(f"http://localhost:{port}", flush=True)
http.server.HTTPServer(("127.0.0.1", port), Handler).serve_forever()
