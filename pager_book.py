"""USB contact transactions. The serial loop supplies CRC-checked LP2 bodies."""
from __future__ import annotations

import queue
import re
import time

_WAIT = 3.2
_BAD_REPLY = "联系人数据不一致，请刷新后核对。"
_TIMED_OUT = "未收到设备确认，请刷新后核对联系人。"
_NAME = re.compile(r"[^\x00-\x1f\x7f-\x9f\u202a-\u202e\u2066-\u2069\ud800-\udfff]{1,6}")


def _name_ok(name):
    return isinstance(name, str) and _NAME.fullmatch(name) and name == name.strip()


def _prepare(action, fields):
    if not isinstance(fields, dict):
        raise ValueError("请检查请求。")
    if action == "state":
        return
    if action == "select":
        slot = fields.get("id")
        if isinstance(slot, str) and re.fullmatch("[1-8]", slot):
            return int(slot)
        raise ValueError("请选择有效的联系人。")
    if action == "add":
        name, phone = fields.get("name"), fields.get("phone")
        if not _name_ok(name):
            raise ValueError("称呼应为一至六个字，请检查后重试。")
        if not isinstance(phone, str) or not re.fullmatch(r"\+?[0-9]{7,15}", phone):
            raise ValueError("请输入七至十五位数字，开头可带加号。")
        return b"LP2W" + name.encode().hex().upper().encode("ascii") + b"." + phone.encode("ascii")
    raise ValueError("不支持此操作。")


def _roster(body):
    if not re.fullmatch(rb"LP2B[0-8]{2}[0-9]{32}", body):
        raise ValueError(_BAD_REPLY)
    count, current = body[4]-48, body[5]-48
    if (not current) != (not count) or current > count:
        raise ValueError(_BAD_REPLY)
    return tuple(body[i:i+4] for i in range(6, 6+4*count, 4)), current


def _read_name(body, slot, tail):
    if (not re.fullmatch(rb"LP2R[1-8][0-9]{4}(?:[0-9A-F]{2}){1,24}", body)
            or body[4]-48 != slot or body[5:9] != tail):
        raise ValueError(_BAD_REPLY)
    try:
        name = bytes.fromhex(body[9:].decode("ascii")).decode("utf-8")
    except UnicodeError:
        raise ValueError(_BAD_REPLY) from None
    if not _name_ok(name):
        raise ValueError(_BAD_REPLY)
    return name


class UsbBook:
    """One HTTP worker at a time. Retain no contacts between requests."""

    def __init__(self, send):
        self._send = send
        self._pending = None

    def feed(self, body: bytes):
        inbox = self._pending
        if inbox is not None and body.startswith((b"LP2B", b"LP2R", b"LP2W")):
            try:
                inbox.put_nowait(body)
            except queue.Full:
                pass  # Never block the device loop. Missing confirmations time out.

    def request(self, action: str, fields: dict[str, str]):
        deadline = time.monotonic() + _WAIT
        arg = _prepare(action, fields)
        inbox = queue.Queue(maxsize=64)
        self._pending = inbox
        current = 0
        tails = None

        def send(body):
            if time.monotonic() >= deadline:
                raise TimeoutError(_TIMED_OUT)
            try:
                self._send(body)
            except TimeoutError:
                raise TimeoutError(_TIMED_OUT) from None
            except Exception:
                raise ValueError("设置板连接中断，请重新连接。") from None

        def wait(prefix, selected=None):
            nonlocal current, tails
            while True:
                left = deadline - time.monotonic()
                if left <= 0:
                    raise TimeoutError(_TIMED_OUT)
                try:
                    body = inbox.get(timeout=left)
                except queue.Empty:
                    raise TimeoutError(_TIMED_OUT) from None
                if body.startswith(b"LP2B"):
                    fresh, current = _roster(body)
                    if prefix != b"LP2W" and tails is not None and tails != fresh:
                        raise ValueError(_BAD_REPLY)
                    tails = fresh
                if body.startswith(prefix) and (selected is None or current == selected):
                    return body

        try:
            send(b"LP2Q")
            wait(b"LP2B")
            if action == "add":
                if len(tails) >= 8:
                    raise ValueError("已存满八位联系人。")
                old, tails = tails, None
                send(arg)
                if wait(b"LP2W") != b"LP2W+":
                    raise ValueError("未保存，请检查重复号码和联系人上限。")
                tails = None
                send(b"LP2Q")
                wait(b"LP2B")
                if tails != old + (arg[-4:],):
                    raise ValueError(_BAD_REPLY)
            elif action == "select":
                if arg > len(tails):
                    raise ValueError("联系人不存在，请刷新后重试。")
                send(b"LP2C" + bytes([48+arg]) + tails[arg-1])
                wait(b"LP2B", arg)

            contacts = []
            for slot, tail in enumerate(tails, 1):
                send(b"LP2R" + bytes([48+slot]))
                name = _read_name(wait(b"LP2R"), slot, tail)
                contacts.append(dict(id=slot, name=name, tail=tail.decode("ascii")))
            if action == "select" and current != arg:
                raise ValueError("当前联系人已变化，请刷新后核对。")
            if action == "add" and contacts[-1]["name"] != fields["name"]:
                raise ValueError(_BAD_REPLY)
            return {"contacts": contacts, "current": current}
        finally:
            self._pending = None
