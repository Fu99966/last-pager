"""Only synthetic audio, mocked GPIO, simulated ports and synthetic text."""
import base64
from pathlib import Path
import threading
import time
import wave

import pytest

from pager_usb import packet, valid, relay
from pager_voice import Speech, LocalASR, blocks, DATA


class FakeMic:
    def __init__(self):
        self.calls = []
    def command(self, cmd, *_):
        self.calls.append(cmd)
        if cmd == b'START':
            return b'REC'
        if cmd == b'STOP':
            return b'PCM '+base64.b64encode(b'x'*10000)
        return b'CANCELLED'


class Model:
    def bitmap(self, samples):
        assert samples == b'x'*10000
        return bytes(range(256))*4


def test_only_valid_stm_voice_requests_and_never_forward(monkeypatch):
    from test_pager_usb import Fake, frame
    good = [b'LP2VA01',b'LP2VZ01',b'LP2VK01']
    for msg in good:
        assert valid(packet(msg),True)
        assert not valid(packet(msg),False)
    for msg in (b'LP2VAxx',b'LP2VY',b'LP2VA000',b'LP2VH01',b'LP2VA1'):
        assert not valid(packet(msg),True)
    left = Fake(b''.join(map(frame,good)))
    right = Fake(frame(b'LP2S0000000'))
    monkeypatch.setattr('pager_usb.select.select',lambda readers,*_: (readers,[],[]))
    with pytest.raises(OSError):
        relay(left,right,lambda _:None)
    assert right.out==[]


def test_session_ack_and_masking():
    out,logs=[],[]
    ready=threading.Event()
    def send(body):
        out.append(body)
        if body==b'LP2VH0A':ready.set()
        if body==b'LP2VF0A':speech.receive(b'LP2VK0A')
    mic=FakeMic()
    speech=Speech(mic,Model(),send,logs.append)
    speech.receive(b'LP2VA01')  # no heartbeat
    assert not mic.calls
    speech.receive(b'LP2Q')
    speech.tick()
    assert out==[b'LP2VY']
    speech.receive(b'LP2VA00')
    assert not mic.calls
    speech.receive(b'LP2VA0A')
    assert ready.wait(1)
    speech.receive(b'LP2VZ0B')  # stale release
    assert mic.calls==[b'START']
    speech.receive(b'LP2VZ0A')
    speech.worker.join(2)
    assert mic.calls==[b'START',b'STOP']
    assert out[2:]==list(blocks(b'0A',bytes(range(256))*4))
    assert all(len(m)==41 for m in out[2:-1])
    assert speech.ack.is_set()
    assert '00010203' not in ''.join(logs)
    speech.close()


def test_disconnect_stops_capture():
    mic=FakeMic()
    started=threading.Event()
    def send(body):
        if body==b'LP2VH01':started.set()
    speech=Speech(mic,Model(),send,lambda _:None)
    speech.receive(b'LP2Q')
    speech.tick()
    speech.receive(b'LP2VA01')
    assert started.wait(1)
    speech.seen=time.monotonic()-5
    speech.tick()
    speech.close()
    assert mic.calls==[b'START',b'CANCEL']


@pytest.mark.skipif(not (DATA/'synthetic.wav').exists(),reason='local synthetic test voice fixture')
def test_local_offline_model_and_render():
    pytest.importorskip("sherpa_onnx")
    from pager_text import render
    with wave.open(str(DATA/'synthetic.wav'),'rb') as f:
        assert f.getframerate()==16000 and f.getnchannels()==1 and f.getsampwidth()==2
        pcm=f.readframes(f.getnframes())
    model=LocalASR()
    assert not model.transcribe(bytes(32000))
    assert not model.transcribe(b'')
    expected='今天晚上我回家吃饭'
    assert model.transcribe(pcm)==expected
    assert model.bitmap(pcm)==render(expected)
