"""LP2 relay tests use only fake ports. Never enumerate or open real devices."""
from types import SimpleNamespace
from unittest.mock import Mock

import pytest
import pager_usb as usb


def frame(message):
    return b"@%s*%02X\n" % (message, usb.crc8(message))


def ident(device, ids):
    return SimpleNamespace(device=device, vid=ids[0], pid=ids[1])


STM = ident("/dev/cu.stm", (0x0483, 0x374B))
XIAO = ident("/dev/cu.xiao", (0x303A, 0x1001))
QUECTEL = ident("/dev/cu.other", (0x2C7C, 0x0901))


def test_crc_and_direction():
    assert usb.crc8(b"123456789") == 0xF4
    requests = [b"LP2Q", b"LP2A", b"LP2X", b"LP2N0", b"LP2N8", b"LP2C80012"]
    answers = [b"LP2B88" + b"0123" * 8, b"LP2S0000000",
               b"LP2S2101232", b"LP2S1143211BB01ABCDEFGHIJ"]
    for msg in requests + answers:
        assert usb.valid(frame(msg), msg in requests)
        assert not usb.valid(frame(msg), msg not in requests)
    for invalid in [b"LP2Q0", b"LP2Y", b"LP2N9", b"LP2C00012", b"LP2C5ABCD",
                    b"LP2S0100002", b"LP2S2300000", b"LP2S1000000", b"LP2S0000001",
                    b"LP2S0000002BB01ABCDEFGHIJ", b"LP2S0000001BB01ABCDEFGHIj",
                    b"LP2B18" + b"0123" * 7, b"LP2B18" + b"0123" * 8,
                    b"LP2B20" + b"0123" * 8, b"AT", b"LP2Q\r"]:
        assert not usb.valid(frame(invalid), True)
        assert not usb.valid(frame(invalid), False)


def test_chunks_noise_and_resync():
    reader = usb.Frames(False)
    valid = frame(b"LP2B32" + b"0000" * 8)
    invalid = valid[:-3] + b"xx\n"
    flipped = valid.replace(b"B32", b"B31")
    parts = [b"BB2 1 1\r\n", b"bad" + valid, invalid, flipped, b"o"*5000,
             valid, valid[:2], valid[2:22], valid[22:] + valid, b"@LP2"]
    assert [f for p in parts for f in reader.feed(p)] == [valid, valid]
    assert len(reader.pending) < 43


def test_allow_list_for_explicit_and_auto():
    other = ident("/dev/cu.stm2", (0x0483, 0x374B))
    ports = [QUECTEL, STM, other, XIAO]
    assert usb.choose(ports, usb.STM_IDS, None) is None
    assert usb.choose(ports, usb.STM_IDS, STM.device) == STM.device
    for ids in [usb.XIAO_IDS, usb.STM_IDS]:
        assert usb.choose(ports, ids, QUECTEL.device) is None
        assert usb.choose(ports, ids, "/dev/unknown") is None
    for pair in [(0x2886, 0x0056), (0x2886, 0x8056), (0x303A, 0x1001)]:
        assert usb.choose([QUECTEL, ident("xiao", pair)], usb.XIAO_IDS, None) == "xiao"


def test_open_no_control_line_reset(monkeypatch):
    # Replace .open itself; the pyserial object must not touch the OS.
    opened = []

    def fake_open(self):
        opened.append((self.port, self.baudrate, self.dtr, self.rts, self.exclusive))
        self._update_dtr_state()
        self._update_rts_state()

    monkeypatch.setattr(usb.QuietPort, "open", fake_open)
    port = usb.connect("fake")
    assert opened == [("fake", 115200, False, False, True)]
    assert not port.is_open


class Fake:
    def __init__(self, *chunks):
        self.chunks = iter(chunks)
        self.out = []
        self.closed = False

    def read(self, _):
        return next(self.chunks, b"")

    def write(self, data):
        self.out.append(data)
        return len(data)

    def close(self):
        self.closed = True


def test_busy_unplug_reopen_no_sensitive_logging(monkeypatch, capsys):
    monkeypatch.setattr(usb.list_ports, "comports", lambda: [QUECTEL, STM, XIAO])
    wifi = frame(b"LP2S1112341BB99TESTCODE00")
    stm = Fake(frame(b"LP2Q") + b"KEY 2\r\n" + frame(b"LP2A"), b"@LP")
    xiao = Fake(b"BB2 1 1 2\n" + wifi, frame(b"LP2S1112342"))
    stm2, xiao2 = Fake(b"2A*00\n" + frame(b"LP2N1")), Fake(frame(b"LP2S1112340"))
    busy = Fake()
    ports = [busy, usb.serial.SerialException("sensitive"), stm, xiao, stm2, xiao2]
    opening = Mock(side_effect=ports)
    monkeypatch.setattr(usb, "connect", opening)
    monkeypatch.setattr(usb.select, "select", lambda readers, *_: (readers, [], []))
    monkeypatch.setattr(usb.time, "sleep", Mock(side_effect=[None, None, KeyboardInterrupt()]))
    with pytest.raises(KeyboardInterrupt):
        usb.run()
    assert [a.args[0] for a in opening.call_args_list] == [STM.device, XIAO.device]*3
    assert all(p.closed for p in (busy, stm, xiao, stm2, xiao2))
    assert xiao.out == [frame(b"LP2Q"), frame(b"LP2A")]
    assert stm.out == [wifi, frame(b"LP2S1112342")]
    assert xiao2.out == [frame(b"LP2N1")]
    output = capsys.readouterr().out
    assert "双击" in output and "三击" in output and "重试" in output
    for data in ["TESTCODE00", "BB99", "1234", "sensitive", "LP2S"]:
        assert data not in output


def test_partial_write_is_not_repeated(monkeypatch):
    left, right = Fake(frame(b"LP2A")), Fake()
    right.write = Mock(return_value=2)
    monkeypatch.setattr(usb.select, "select", lambda *_: ([left], [], []))
    with pytest.raises(OSError):
        usb.relay(left, right, lambda _: None)
    right.write.assert_called_once_with(frame(b"LP2A"))


def test_join_progress_stays_local(monkeypatch):
    phases = [b"A", b"I", b"H", b"P", b"F15", b"E"]
    valid = b"".join(frame(b"LP2D" + key) for key in phases)
    noise = frame(b"LP2DF15SSID") + frame(b"LP2DPII") + frame(b"LP2DF100000")
    a, b = Fake(), Fake(valid + noise + frame(b"LP2S0000001BB99TESTCODE00"))
    progress = []
    monkeypatch.setattr(usb.select, "select", lambda readers, *_: ([b], [], []))
    with pytest.raises(OSError):
        usb.relay(a, b, progress.append)
    assert a.out == [frame(b"LP2S0000001BB99TESTCODE00")]
    assert len(progress) == 7 and "15" in progress[4]
    assert all("TESTCODE" not in s and "SSID" not in s and "PII" not in s for s in progress)
