"""Synthetic USB frames only. Never access a serial port."""
from queue import Queue
from threading import Thread

import pytest

import pager_book as pb

NAME = "星星"
DIGITS = "0000123"
ENCODED = NAME.encode().hex().upper().encode()


def roster(tails=(), current=0):
    return b"LP2B%d%d" % (len(tails), current) + b"".join(tails).ljust(32, b"0")


def row(i, tail, name=ENCODED):
    return b"LP2R%d" % i + tail + name


def test_empty_and_live_inbox():
    pending = Queue()
    book = pb.UsbBook(pending.put)
    book.feed(roster((b"4567",), 1))  # Old frame from a previous request.
    def peer():
        if pending.get(timeout=1) == b"LP2Q":
            book.feed(b"LP2S0000000")
            book.feed(roster())
    worker = Thread(target=peer)
    worker.start()
    assert book.request("state", {}) == {"contacts": [], "current": 0}
    worker.join()


def test_add_masked_and_select_confirmed(capsys):
    tails = []
    current = 0
    def send(body):
        nonlocal current
        if body == b"LP2Q":
            book.feed(roster(tails, current))
        elif body == b"LP2W" + ENCODED + b".+" + DIGITS.encode():
            book.feed(roster())  # in-flight heartbeat
            tails.append(b"0123")
            current = 1
            book.feed(roster(tails, current))
            book.feed(b"LP2S1101230")
            book.feed(b"LP2W+")
        elif body == b"LP2C20456":
            book.feed(roster(tails, current))  # stale selection
            current = 2
            book.feed(roster(tails, current))
        elif body in (b"LP2R1", b"LP2R2"):
            index = body[4] - 48
            book.feed(row(index, tails[index-1]))
        else:
            raise AssertionError
    book = pb.UsbBook(send)
    state = book.request("add", {"name": NAME, "phone": "+"+DIGITS})
    assert state == {"current": 1, "contacts": [{"id": 1, "name": NAME, "tail": "0123"}]}
    tails.append(b"0456")
    state = book.request("select", {"id": "2"})
    assert state["current"] == 2 and state["contacts"][-1]["tail"] == "0456"
    assert DIGITS not in str(state)
    assert capsys.readouterr() == ("", "")


@pytest.mark.parametrize("fields", [
    {}, {"name": NAME, "phone": "000000０"}, {"name": NAME, "phone": DIGITS+"\n"},
    {"name": "A\x00B", "phone": DIGITS}, {"name": "A\u202e", "phone": DIGITS},
    {"name": "\ud800", "phone": DIGITS}, {"name": "星"*7, "phone": DIGITS},
    {"name": " ", "phone": DIGITS}, {"name": NAME, "phone": None},
])
def test_bad_input_before_usb(fields):
    sent = []
    with pytest.raises(ValueError) as rejected:
        pb.UsbBook(sent.append).request("add", fields)
    assert DIGITS not in str(rejected.value) and not sent


@pytest.mark.parametrize("bad", [
    b"LP2R0", row(2,b"0123"), row(1,b"4321"), row(1,b"0123",b"FF"),
    row(1,b"0123",b"41FF"), row(1,b"0123",b"410042"), row(1,b"0123",b"AB1"),
    row(1,b"0123",b"61"*7),
])
def test_bad_or_mismatched_reply(bad):
    def peer(body):
        book.feed(roster([b"0123"],1) if body == b"LP2Q" else bad)
    book = pb.UsbBook(peer)
    with pytest.raises(ValueError):
        book.request("state", {})


def test_no_success_without_confirmation(monkeypatch):
    monkeypatch.setattr(pb, "_WAIT", .03)
    sent = []
    def peer(body):
        sent.append(body)
        if body == b"LP2Q":
            book.feed(roster([b"0123", b"0456"],1))
        elif body.startswith(b"LP2W"):
            book.feed(b"LP2W-")
        elif body.startswith(b"LP2C"):
            book.feed(b"LP2S2204560")  # incomplete confirmation
    book = pb.UsbBook(peer)
    with pytest.raises(ValueError):
        book.request("add", {"name": NAME, "phone": DIGITS})
    with pytest.raises(ValueError):
        book.request("select", {"id": "3"})
    with pytest.raises(TimeoutError):
        book.request("select", {"id": "2"})
    assert sent.count(b"LP2C20456") == 1


def test_device_error_does_not_leak():
    def peer(body):
        raise OSError(DIGITS)
    with pytest.raises(ValueError) as rejected:
        pb.UsbBook(peer).request("state", {})
    assert DIGITS not in str(rejected.value)
