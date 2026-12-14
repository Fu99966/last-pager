"""USB relay. Voice and temporary home Wi-Fi are separate opt-in services."""
from __future__ import annotations

import argparse
from contextlib import closing, nullcontext
import re
import select
import threading
import time

import serial
from serial.tools import list_ports

STM_IDS = {(0x0483, 0x374B)}
XIAO_IDS = {(0x303A, 0x1001), (0x2886, 0x0056), (0x2886, 0x8056)}
REQUEST = re.compile(rb"LP2(?:K[0-9A-F]{10}[+-]|[QAX]|N[0-8]|C[1-8][0-9]{4}|V[AZK][0-9A-F]{2})")
RESPONSE = re.compile(rb"LP2(?:B[0-8]{2}[0-9]{32}|S[0-8]{2}[0-9]{4}(?:[02]|1[A-Z0-9]{14})|D(?:[AIHPE]|F[0-9]{1,5}))")
PRIVATE = re.compile(rb"LP2(?:T(?:0|[1-8][0-9]{4}[0-9A-F]{4}\+?[0-9]{7,15})|R(?:0|[1-8][0-9]{4}(?:[0-9A-F]{2}){1,24})|W[+-])")
PROGRESS = {
    b"A": "手机正在加入，等待分配地址。",
    b"I": "热点已为手机分配地址。",
    b"H": "已收到手机对联系人网页的访问请求。",
    b"P": "手机网页已请求联系人列表。",
    b"E": "热点初始化失败，请检查 XIAO。",
}


def crc8(payload: bytes) -> int:
    """Same polynomial and initial value as firmware/common/link_wire.h."""
    crc = 0
    for value in payload:
        crc ^= value
        for _ in range(8):
            crc = ((crc << 1) ^ (7 if crc & 0x80 else 0)) & 0xFF
    return crc


def valid(line: bytes, from_stm: bool) -> bool:
    if not (line.startswith(b"@LP2") and line.endswith(b"\n") and line[-4:-3] == b"*"):
        return False
    msg = line[1:-4]
    if not ((REQUEST if from_stm else RESPONSE).fullmatch(msg)
            or (not from_stm and PRIVATE.fullmatch(msg))):
        return False
    if msg.startswith((b"LP2S", b"LP2B")):
        if msg[5] > msg[4] or (msg[4] == 48) != (msg[5] == 48):
            return False
    return line[-3:-1] == b"%02X" % crc8(msg)


class Frames:
    """Retain at most one short partial line. Drop long or malformed lines whole."""
    def __init__(self, from_stm: bool):
        self.from_stm = from_stm
        self.pending = bytearray()
        self.skip = False

    def feed(self, chunk: bytes):
        for c in chunk:
            if c == 10:
                if not self.skip:
                    line = bytes(self.pending) + b"\n"
                    if valid(line, self.from_stm):
                        yield line
                self.pending.clear()
                self.skip = False
            elif not self.skip:
                if len(self.pending) >= (42 if self.from_stm else 61):
                    self.pending.clear()
                    self.skip = True
                else:
                    self.pending.append(c)


def choose(ports, allowed, requested):
    # An explicit path only narrows the allow-list, never bypasses it.
    eligible = {p.device for p in ports if (p.vid, p.pid) in allowed
                and (requested is None or p.device == requested)}
    return next(iter(eligible)) if len(eligible) == 1 else None


class QuietPort(serial.Serial):
    # On macOS pyserial's open() normally asserts both lines. These are CDC
    # data ports, not programming ports. Never send line-control ioctls.
    def _update_dtr_state(self):
        pass

    def _update_rts_state(self):
        pass


def connect(path):
    handle = QuietPort(port=None, baudrate=115200, timeout=0, write_timeout=.3,
                       exclusive=True, rtscts=False, dsrdtr=False)
    handle.dtr = handle.rts = False
    handle.port = path
    handle.open()
    return handle


def packet(body):
    return b"@%s*%02X\n" % (body, crc8(body))


def relay(stm, xiao, announce, home=False, voice=None):
    lock = threading.Lock()
    def write(target, line):
        with lock:
            if target.write(line) != len(line):
                raise OSError("Partial write")
    lan = None
    if home and xiao is not None:
        from pager_lan import HomeLink
        lan = HomeLink(lambda body: write(stm, packet(body)),
                       lambda body: write(xiao, packet(body)), announce)
    speech = None
    if voice:
        from pager_voice import Speech
        speech = Speech(*voice, lambda body: write(stm,packet(body)), announce)
    try:
        _pump(stm, xiao, announce, write, lan, speech)
    finally:
        if speech:
            speech.close()
        if lan:
            lan.stop(clear=False)


def _pump(stm, xiao, announce, write, lan, speech):
    readers = {stm: (Frames(True), xiao)}
    if xiao is not None:
        readers[xiao] = (Frames(False), stm)
    seen = {}
    opened = time.monotonic()
    previous = None
    was_linked = None
    prior_count = None
    while True:
        ready, _, errors = select.select(list(readers), [], list(readers), .12)
        if errors:
            raise OSError("USB disconnected")
        for source in ready:
            chunk = source.read(512)
            if not chunk:
                raise OSError("USB EOF")
            if source is stm and speech and b'LP2 3C ' in chunk and b' 14 ' in chunk:
                if re.search(rb'LP2 3C [0-9]+ 14 [01] [0-9]+\r?\n',chunk):
                    announce("OLED 已应答预览画面。")
            parser, target = readers[source]
            for line in parser.feed(chunk):
                seen[source] = time.monotonic()
                body = line[1:-4]
                if source is stm:
                    if body.startswith(b"LP2K"):
                        if lan:
                            lan.feed(body)
                        continue
                    if speech:
                        speech.receive(body)
                    # Never forward the speech protocol to the contacts board.
                    if body.startswith(b"LP2V") or target is None:
                        continue
                if source is xiao:
                    if lan:
                        lan.feed(body)
                    if PRIVATE.fullmatch(body):
                        continue
                elif lan and body in (b"LP2A", b"LP2X"):
                    if body == b"LP2X":
                        lan.stop()
                    elif xiao in seen and time.monotonic() - seen[xiao] < 3.8:
                        lan.start()
                    else:
                        announce("等待 XIAO 的 USB 应答，双板通信正常后请再双击。")
                    continue
                if line.startswith(b"@LP2D"):
                    # Local status only. Never forward diagnostics to the other board.
                    phase = line[5:-4]
                    if phase[:1] == b"F":
                        announce(f"手机断开连接，Wi-Fi 原因码 {int(phase[1:])}。")
                    else:
                        announce(PROGRESS[phase])
                    continue
                write(target, line)
                if line.startswith(b"@LP2A"):
                    announce("已转交双击配对请求。")
                elif line.startswith(b"@LP2N"):
                    announce("已转交三击切换请求。")
                elif line.startswith(b"@LP2B"):
                    if prior_count is not None and line[5] > prior_count:
                        announce("XIAO 已确认新增联系人。")
                    prior_count = line[5]
                elif line.startswith(b"@LP2S"):
                    mode = line[11]
                    if mode != previous:
                        if mode == ord("1"):
                            announce("热点已开启，请用手机扫描小屏上的二维码。")
                        elif mode == ord("2"):
                            announce("可打开设置页。请扫第二个码或访问 http://10.1.1.1/ 。")
                        elif previous is not None:
                            announce("热点已关闭。")
                        previous = mode
        now = time.monotonic()
        if speech:
            speech.tick()
        if xiao is None:
            continue
        linked = len(seen) == 2 and now - min(seen.values()) < 4
        if lan:
            lan.tick(linked)
        if linked and not was_linked:
            announce("双板通信正常。双击压力片开始配对。")
        elif not linked and now - opened >= 4 and was_linked is not False:
            announce("等待双板有效数据，请检查两块板是否都运行 USB 版固件。")
        if linked or now - opened >= 4:
            was_linked = linked


def run(stm_path=None, xiao_path=None, home=False, voice=None):
    last = None

    def announce(message):
        nonlocal last
        if last != message:
            print(message, flush=True)
            last = message

    while True:
        try:
            ports = list_ports.comports()
            stm = choose(ports, STM_IDS, stm_path)
            xiao = choose(ports, XIAO_IDS, xiao_path)
            if not stm or (not xiao and not voice) or stm == xiao:
                announce("等待 STM32 和 XIAO 各一台。若有多台同型号设备，请指定对应串口。")
            else:
                with closing(connect(stm)) as left, (closing(connect(xiao)) if xiao else nullcontext()) as right:
                    announce("两个 USB 串口已就绪，正在确认通信。" if xiao else "仅连接白板，可听写。接入 XIAO 后请重新启动工具以管理联系人。")
                    relay(left, right, announce, home, voice)
        except (serial.SerialException, OSError):
            # Never include the original exception, frame data or device IDs.
            announce("USB 断开或串口被占用，正在自动重试。")
        time.sleep(1)


def main():
    parser = argparse.ArgumentParser(description="BB 机联系人设置 · USB 转接")
    parser.add_argument("--home", action="store_true", help="双击后开启三分钟家庭 Wi-Fi 设置页")
    parser.add_argument("--voice", action="store_true", help="按住压力片时使用 Mac 麦克风离线听写")
    parser.add_argument("--stm", help="STM32 的 /dev/cu.* 串口")
    parser.add_argument("--xiao", help="XIAO 的 /dev/cu.* 串口")
    args = parser.parse_args()
    print("听写时请保持白板连接，管理联系人时再接上 XIAO。按 Control+C 退出。", flush=True)
    if args.home:
        print("请让 iPhone 和 Mac 使用同一可信家庭 Wi-Fi。双击后才开放本机设置页。", flush=True)
    mic = voice = None
    try:
        if args.voice:
            try:
                from pager_voice import Microphone, LocalASR
                model=LocalASR()
                mic=Microphone()
                if mic.authorize():
                    voice=(mic,model)
                    print("本地听写就绪。按住压力片，看到 REC 后说话，松手看小屏。",flush=True)
                else:
                    print("麦克风未获授权。请在系统设置的麦克风权限中允许 PagerMic，再重启。",flush=True)
            except (ImportError, OSError, ValueError, RuntimeError):
                print("本地听写未就绪，请检查麦克风助手和本地模型。联系人设置仍可使用。",flush=True)
        run(args.stm, args.xiao, args.home, voice)
    except KeyboardInterrupt:
        print("\n已关闭转接，USB 串口已释放。")
    finally:
        if mic:
            mic.close()


if __name__ == "__main__":
    main()
