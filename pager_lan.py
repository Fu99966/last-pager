"""Short, physical-button-initiated sessions on the Mac's home Wi-Fi interface."""
from __future__ import annotations

from http.server import BaseHTTPRequestHandler, ThreadingHTTPServer
import ipaddress
import json
from pathlib import Path
import re
import secrets
import subprocess
import threading
import time
from urllib.parse import parse_qs

from pager_book import UsbBook
from pager_morse import DEFAULTS, Setup


def page():
    source = Path(__file__).with_name("firmware").joinpath("pager_link/ui.h").read_text()
    html = source.split('R"PAGE(', 1)[1].split(')PAGE"', 1)[0]
    folder=Path(__file__).parent/'firmware/pager'
    form=(folder/'morse_settings.html').read_text()
    defaults='\n'.join(k.replace('.', '·').replace('-', '—')+'　'+v for k,v in DEFAULTS.items())
    html=html.replace('<footer>',form.replace('@@DEFAULTS@@',defaults)+'<footer>')
    html=html.replace('function controls(){','function controls(){\n  updateCodes();')
    html=html.replace("el('retry').onclick", (folder/'morse_settings.js').read_text()+"\nel('retry').onclick")
    return (html.replace("'use strict';", """'use strict';
const access=location.hash.slice(1);
if(access)history.replaceState(null,'','/');
""").replace("signal:controller.signal,body", "signal:controller.signal,headers:{'X-Pager-Key':access},body")
            .replace("请保持连接 BB 机热点，正在重试。", "请与 Mac 连接同一 Wi-Fi。入口过期后请双击压力片重新扫码。")
            .replace("仅保存在 BB 机上，添加或切换不会发短信。", "仅限可信家庭 Wi-Fi。联系人保存在设备上，添加和切换不会发短信。设置页 3 分钟后关闭。")
            .replace("refresh();setInterval(refresh,4000);", """
if (/^[a-zA-Z0-9_-]{4,10}$/.test(access)) {
  refresh();setInterval(refresh,4000);
} else {
  form.hidden=true;
  feedback('status','未配对');
  feedback('hint','请双击压力片，用手机相机扫描 BB 机小屏上的二维码。');
}
"""))


HOME = tuple(ipaddress.ip_network(n) for n in ("10.0.0.0/8", "172.16.0.0/12", "192.168.0.0/16"))


def home_address():
    def read(*args):
        return subprocess.check_output(args, timeout=1, stderr=subprocess.DEVNULL, text=True).strip()
    ports = read("/usr/sbin/networksetup", "-listallhardwareports")
    dev = re.search(r"Wi-Fi\s*\n[^\n]*?\b(en\d+)\b", ports)
    if not dev:
        raise ValueError("Wi-Fi not found")
    addr = read("/usr/sbin/ipconfig", "getifaddr", dev[1])
    mask = read("/usr/sbin/ipconfig", "getoption", dev[1], "subnet_mask")
    interface = ipaddress.IPv4Interface(f"{addr}/{mask}")
    if not any(interface.network.subnet_of(n) for n in HOME):
        raise ValueError("not a private Wi-Fi network")
    return interface


class LocalServer(ThreadingHTTPServer):
    daemon_threads = True

    def verify_request(self, request, address):
        return ipaddress.ip_address(address[0]) in self.local.network

    def handle_error(self, request, client_address):
        # Do not log raw HTTP input, identifiers or credentials.
        pass


class Handler(BaseHTTPRequestHandler):
    server_version = "BB"
    sys_version = ""
    timeout = 3

    def log_message(self, *args):
        pass

    def reply(self, code, obj):
        is_page = isinstance(obj, str)
        data = (obj if is_page else json.dumps(obj, ensure_ascii=False)).encode()
        self.send_response(code)
        self.send_header("Content-Type", ("text/html" if is_page else "application/json") + ";charset=utf-8")
        self.send_header("Content-Length", str(len(data)))
        self.send_header("Cache-Control", "no-store")
        self.send_header("Referrer-Policy", "no-referrer")
        self.send_header("X-Frame-Options", "DENY")
        self.send_header("X-Content-Type-Options", "nosniff")
        self.send_header("Connection", "close")
        self.end_headers()
        self.wfile.write(data)

    def do_GET(self):
        self.handle_page(False)

    def do_POST(self):
        self.handle_page(True)

    def handle_page(self, post):
        s = self.server
        def reject():
            self.reply(403, {"error":"请重新扫码。"})
        if (self.headers.get("Host") != s.host or
                self.headers.get("Origin", "http://" + s.host) != "http://" + s.host or
                time.monotonic() >= s.deadline or self.headers.get("Transfer-Encoding")):
            return reject()
        if not post and self.path == "/":
            return self.reply(200, s.html)
        if self.path not in (("/api/add", "/api/select", "/api/bind", "/api/phrase") if post else ("/api/state",)):
            return self.reply(404, {})
        key = self.headers.get("X-Pager-Key","")
        with s.guard:
            if (s.failures >= 8 or s.peer not in (None, self.client_address[0])
                    or not key.isascii() or not secrets.compare_digest(key, s.key)):
                if key and s.peer is None:
                    s.failures += 1
                return reject()
            s.peer = self.client_address[0]
        fields = {}
        if post:
            try:
                count = int(self.headers.get("Content-Length", "0"))
                if not 0 < count <= 512 or self.headers.get_content_type() != "application/x-www-form-urlencoded":
                    return reject()
                form = parse_qs(self.rfile.read(count).decode("ascii"), max_num_fields=4,
                                strict_parsing=True, errors="strict")
                if any(len(v)!=1 for v in form.values()):
                    return reject()
                fields = {k: v[0] for k,v in form.items()}
                if fields.pop("token", "") != s.csrf:
                    return reject()
            except ValueError:
                return reject()
        with s.transaction:
            if time.monotonic() >= s.deadline:
                return reject()
            try:
                action = self.path[5:]
                if action in ("bind","phrase"):
                    state = s.book.request("state", {})
                    s.setup.apply(action, fields, state)
                    return self.reply(200, {"saved":True})
                state = s.book.request(action, fields)
            except ValueError as exc:
                return self.reply(409, {"error":str(exc)})
            except (OSError, TimeoutError):
                return self.reply(503, {"error":"未收到设备确认，请重连后核对。"})
            if time.monotonic() >= s.deadline:
                return reject()
            if not s.visited:
                s.announce("手机已通过随机码验证，设备已返回联系人列表。")
                s.visited = True
            if self.path == "/api/select":
                s.announce("XIAO 已确认网页切换。")
            self.reply(200, dict(state, linked=True, token=s.csrf))


class HomeLink:
    """The serial event loop owns start/stop. HTTP workers never read ports."""
    def __init__(self, send_to_stm, send_to_xiao, announce):
        self.display = send_to_stm
        self.write = send_to_xiao
        self.announce = announce
        self.server = None
        self.next_code = 0

    def start(self, interface=None):
        if self.server:
            self.stop(clear=False)
        try:
            local = interface or home_address()
            html = page()
        except (OSError, ValueError, subprocess.SubprocessError, IndexError):
            self.announce("未能获取家庭 Wi-Fi 地址，请检查 Mac 的无线局域网连接。")
            return
        for port in (8764, 8766, 8767, 8768):
            try:
                s = LocalServer((str(local.ip), port), Handler)
                break
            except OSError:
                continue
        else:
            self.announce("设置端口不可用，未开放页面。")
            return
        s.local, s.host = local, f"{local.ip}:{port}"
        prefix = f"http://{s.host}#"
        s.key = secrets.token_urlsafe(12)[:min(10,32-len(prefix))]
        s.csrf = secrets.token_urlsafe(24)
        s.deadline = time.monotonic()+180
        s.guard, s.transaction = threading.Lock(), threading.Lock()
        s.peer, s.failures, s.visited = None, 0, False
        s.html, s.announce = html, self.announce
        def send(body):
            if self.server is not s or time.monotonic() >= s.deadline:
                raise TimeoutError()
            self.write(body)
        def configure(body):
            if self.server is not s or time.monotonic()>=s.deadline:
                raise TimeoutError()
            self.display(body)
        s.setup = Setup(configure,send)
        s.book = UsbBook(send)
        self.server = s
        self.next_code = 0
        threading.Thread(target=s.serve_forever, args=(.06,), daemon=True).start()
        self.announce("家庭 Wi-Fi 设置页已开启，请用同一 Wi-Fi 的手机扫小屏二维码。3 分钟后关闭。")
        self.tick(True)

    def tick(self, linked):
        s = self.server
        if not s:
            return
        now = time.monotonic()
        if not linked or now >= s.deadline or s.failures >= 8:
            self.stop()
        elif now >= self.next_code:
            self.display(b"LP2L" + f"http://{s.host}#{s.key}".encode("ascii"))
            self.next_code = now + .9

    def feed(self, body):
        s = self.server
        if s:
            s.book.feed(body)
            s.setup.feed(body)

    def stop(self, clear=True):
        s, self.server = self.server, None
        if s:
            s.deadline = 0
            s.shutdown()
            s.server_close()
            self.announce("已关闭家庭 Wi-Fi 设置页，原码已失效。")
            if clear:
                self.display(b"LP2L0")
