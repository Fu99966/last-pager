"""Push-to-talk only. Local microphone -> offline ASR -> volatile OLED bitmap."""
from __future__ import annotations

import base64
import hashlib
import os
from pathlib import Path
import re
import select
import subprocess
import tempfile
import threading
import time

ROOT = Path(__file__).resolve().parent
APP = ROOT / ".work/PagerMic.app"
DATA = ROOT / ".work/voice-setup"
ASSETS = {
    'model.int8.onnx': '3ef6c19369b912f7caf3cef8e545c5ccd1a33d9d7ec792a46668dc41c4b229ec',
    'tokens.txt': '4b2d964e18b9cf139b473003b6698fb2ed9a2a5ec55b93daa677b28f578897aa',
}


class Microphone:
    """Launch the signed bundle so macOS grants access to its own identity.

    Both endpoints are private FIFOs in a 0700 directory. No audio file or
    TCP service. Keep one helper alive across holds so startup stays fast.
    """
    def __init__(self):
        self.proc = None
        self.rx = self.tx = None
        self.buf = bytearray()
        try:
            with tempfile.TemporaryDirectory(prefix='bb-mic-') as folder:
                a, b = Path(folder)/"cmd", Path(folder)/"reply"
                os.mkfifo(a, 0o600)
                os.mkfifo(b, 0o600)
                self.tx = os.open(a, os.O_RDWR | os.O_NONBLOCK)
                self.rx = os.open(b, os.O_RDWR | os.O_NONBLOCK)
                self.proc = subprocess.Popen(
                    ['/usr/bin/open','-n','-W','-g','--stdin',str(a),
                     '--stdout',str(b),'--stderr','/dev/null',str(APP)],
                    stdin=subprocess.DEVNULL,stdout=subprocess.DEVNULL,stderr=subprocess.DEVNULL)
                if self._read(10) != b'READY':
                    raise OSError('麦克风助手未就绪')
        except BaseException:
            self.close()
            raise

    def _read(self, seconds):
        deadline = time.monotonic() + seconds
        while b'\n' not in self.buf:
            remaining = deadline - time.monotonic()
            if remaining <= 0 or self.proc.poll() is not None:
                raise TimeoutError('麦克风助手无响应')
            if select.select([self.rx],[],[],min(.2,remaining))[0]:
                self.buf.extend(os.read(self.rx,65536))
                if len(self.buf)>600_000:
                    raise ValueError('采音数据过长')
        n = self.buf.index(10)
        line = bytes(self.buf[:n])
        del self.buf[:n+1]
        return line

    def command(self, cmd, timeout=3):
        os.write(self.tx,cmd+b'\n')
        return self._read(timeout)

    def authorize(self, prompt=True):
        answer = self.command(b'CHECK')
        if answer == b'AUTH UNKNOWN' and prompt:
            print("请在 Mac 弹窗中允许 BB 机使用麦克风。授权后仅在长按时采音。",flush=True)
            answer = self.command(b'AUTH',120)
        return answer == b'AUTH OK'

    def close(self):
        for fd in (self.tx,self.rx):
            if fd is not None:
                os.close(fd)
        self.tx=self.rx=None
        self.buf.clear()
        if self.proc and self.proc.poll() is None:
            try:
                self.proc.wait(1)
            except subprocess.TimeoutExpired:
                self.proc.terminate()
        self.proc=None


class LocalASR:
    def __init__(self):
        import sherpa_onnx
        import numpy as np
        from pager_text import render
        for name, digest in ASSETS.items():
            with (DATA/name).open('rb') as f:
                if hashlib.file_digest(f,'sha256').hexdigest() != digest:
                    raise OSError('本地模型校验失败')
        self.np=np
        self.render=render
        self.recognizer=sherpa_onnx.OfflineRecognizer.from_paraformer(
            paraformer=str(DATA/'model.int8.onnx'), tokens=str(DATA/'tokens.txt'),
            num_threads=3, sample_rate=16000, provider="cpu", debug=False)

    def transcribe(self, pcm):
        if not 8000 <= len(pcm) <= 400000 or len(pcm)%2:
            return ''
        np=self.np
        samples=np.frombuffer(pcm,dtype='<i2').astype(np.float32)
        samples -= samples.mean()
        frames = samples[:len(samples)//320*320].reshape(-1,320)
        power = np.sqrt(np.mean(frames*frames,axis=1))
        if np.count_nonzero(power>60) < 6 or power.max()<100:
            return ''
        samples /= max(4096.0, float(np.max(np.abs(samples)))) * 1.08
        # Brief silence on both sides avoids clipping an initial/final syllable.
        stream = self.recognizer.create_stream()
        stream.accept_waveform(16000, np.pad(samples,(1600,3200)))
        self.recognizer.decode_stream(stream)
        return re.sub(r'[\x00-\x1f\x7f]', '', stream.result.text).strip()

    def bitmap(self,pcm):
        text=self.transcribe(pcm)
        return self.render(text) if text else None


def blocks(sid, image):
    if len(image)!=1024:
        raise ValueError('invalid display image')
    for index in range(64):
        yield b'LP2VI'+sid+b'%02X'%index+image[index*16:(index+1)*16].hex().upper().encode()
    yield b'LP2VF'+sid


class Speech:
    """Only a checked request from the white board can start a recording."""
    def __init__(self, mic, model, send, announce):
        self.mic,self.model,self.send,self.say = mic,model,send,announce
        self.session = None
        self.worker = None
        self.next_heartbeat = 0
        self.seen = None
        self.alive = True
        self.ack = threading.Event()
        self.release = threading.Event()
        self.cancel = threading.Event()

    def tick(self):
        now=time.monotonic()
        if self.seen is None or now-self.seen>2.5:
            self.cancel.set()
        elif now>=self.next_heartbeat:
            self.next_heartbeat=now+.85
            self.send(b'LP2VY')

    def receive(self, body):
        if body==b'LP2Q':
            self.seen=time.monotonic()
            return
        if not re.fullmatch(rb'LP2V[AZK][0-9A-F]{2}',body) or body[-2:]==b'00':
            return
        sid=body[-2:]
        if body[4:5]==b'A':
            if not self.alive or self.seen is None or time.monotonic()-self.seen>2.5:
                return
            if self.worker and self.worker.is_alive():
                if sid!=self.session:
                    self.cancel.set()
                    self.send(b'LP2VE'+sid)
                return
            self.session=sid
            self.cancel.clear()
            self.ack.clear()
            self.release.clear()
            self.worker=threading.Thread(target=self._capture,args=(sid,),daemon=True)
            self.worker.start()
        elif sid==self.session:
            if body[4:5]==b'Z':
                self.release.set()
            elif body[4:5]==b'K':
                self.ack.set()

    def _capture(self,sid):
        recording=False
        try:
            if self.cancel.is_set() or self.release.is_set():
                raise ValueError()
            started=time.monotonic()
            recording=True
            if self.mic.command(b'START')!=b'REC':
                raise ValueError()
            if self.cancel.is_set() or self.release.is_set():
                raise ValueError()
            self.send(b'LP2VH'+sid)
            self.say('麦克风已开启。松开压力片即可停止。')
            while not self.release.wait(.02):
                if self.cancel.is_set() or time.monotonic()-started>11.4:
                    raise TimeoutError()
            if self.cancel.is_set():
                raise ValueError()
            answer=self.mic.command(b'STOP')
            recording=False
            if not answer.startswith(b'PCM '):
                raise ValueError()
            self.say('麦克风已关闭，正在本地识别。')
            bitmap=self.model.bitmap(base64.b64decode(answer[4:],validate=True))
            del answer
            if not bitmap:
                raise ValueError()
            for _ in range(3):
                for chunk in blocks(sid,bitmap):
                    if self.cancel.wait(.010):
                        return
                    if self.ack.is_set():
                        break
                    self.send(chunk)
                if self.ack.wait(.46):
                    self.say('小屏已确认收到整页预览。未发送消息。')
                    return
            raise TimeoutError()
        except Exception:
            if not self.cancel.is_set() and self.alive:
                self.say('未能完成听写，请松开后重试。没有发送消息。')
                try:
                    self.send(b'LP2VE'+sid)
                except OSError:
                    pass
        finally:
            if recording:
                try:
                    self.mic.command(b'CANCEL',1)
                except Exception:
                    pass
            self.session=None

    def close(self):
        self.alive=False
        self.cancel.set()
        if self.worker:
            self.worker.join(3.5)
