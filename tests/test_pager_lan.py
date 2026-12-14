"""Exercise the web/serial boundary on loopback with an in-memory fake peer."""
import http.client
import ipaddress
import json
from unittest.mock import Mock
from urllib.parse import urlencode
import pytest
import pager_lan
import pager_usb


def test_private_frames_and_crc():
    name = "树" * 6
    frame = pager_usb.packet(b"LP2R10001"+name.encode().hex().upper().encode())
    decoder = pager_usb.Frames(False)
    assert not list(decoder.feed(frame[:25]))
    assert list(decoder.feed(frame[25:])) == [frame]
    assert not pager_usb.valid(frame, True)
    assert not pager_usb.valid(frame[:-4]+b"*xx\n",False)
    assert not pager_usb.valid(pager_usb.packet(b"LP2W"+b"41.0000001"),False)


def test_home_access_and_writes(monkeypatch):
    # Bind only to loopback. No real phone numbers, Wi-Fi or USB ports.
    displays, logs, people = [], [], []
    current = 0
    def peer(body):
        nonlocal current
        if body.startswith(b'LP2W'):
            name, phone = body[4:].split(b'.')
            people.append((name,phone[-4:]))
            current = current or 1
        elif body.startswith(b'LP2C'):
            current = int(body[4:5])
        elif body.startswith(b'LP2R'):
            name,tail = people[int(body[4:5])-1]
            link.feed(body+tail+name)
            return
        else:
            assert body==b'LP2Q'
        link.feed(b'LP2B%d%d'%(len(people),current)+b''.join(t for _,t in people).ljust(32,b'0'))
        if body.startswith(b'LP2W'):
            link.feed(b'LP2W+')
    link=pager_lan.HomeLink(displays.append, peer, logs.append)
    link.start(ipaddress.IPv4Interface("127.0.0.1/32"))
    s=link.server
    assert s and len(displays[0])<=36
    key=displays[0].split(b"#")[1].decode()
    def call(path, fields=None, headers=None):
        conn=http.client.HTTPConnection(*s.server_address,timeout=2)
        try:
            h={"X-Pager-Key":key}
            if fields is not None:
                h.update({"Content-Type":"application/x-www-form-urlencoded","Origin":"http://"+s.host})
            h.update(headers or {})
            conn.request("GET" if fields is None else "POST",path,
                         body=None if fields is None else urlencode(fields),headers=h)
            res=conn.getresponse()
            assert res.getheader("Cache-Control")=="no-store"
            payload=res.read()
            return res.status, json.loads(payload) if path!="/" else payload
        finally:
            conn.close()
    try:
        assert call('/')[0]==200 and key.encode() not in call('/')[1]
        for bad in ({"X-Pager-Key":""},{"X-Pager-Key":"wrong"},{"Origin":"https://example.invalid"},{"Host":"example.invalid"}):
            assert call('/api/state', headers=bad)[0]==403
        assert call('/api/add',fields={})[0]==403
        ret, state=call('/api/state')
        assert ret==200 and state['current']==0
        for slot in (1,2):
            ret, data=call('/api/add',dict(token=state['token'],name='测试'+str(slot),phone='000000'+str(slot)))
            assert ret==200 and len(data['contacts'])==slot and data['current']==1
            assert '000000' not in str(data['contacts'])
        assert call('/api/select',dict(token=state['token'],id='2'))[1]['current']==2
        assert key not in str(logs) and '测试' not in str(logs) and '000000' not in str(logs)
        s.deadline=0
        assert call('/api/state')[0]==403
        link.tick(True)
        assert link.server is None and displays[-1]==b'LP2L0'
        with pytest.raises(OSError):call('/api/state')
    finally:
        link.stop()


def test_offline_no_port(monkeypatch):
    monkeypatch.setattr(pager_lan,'home_address',Mock(side_effect=ValueError()))
    logs=[]
    link=pager_lan.HomeLink(Mock(),Mock(),logs.append)
    link.start()
    assert link.server is None and len(logs)==1


def test_home_uses_wired_book_only(monkeypatch):
    from test_pager_usb import Fake, frame
    left = Fake(frame(b'LP2Q'),frame(b'LP2A'),frame(b'LP2X'))
    right = Fake(frame(b'LP2S0000000'),frame(b'LP2R1000141'),frame(b'LP2W+'))
    home=Mock()
    monkeypatch.setattr(pager_lan,'HomeLink',lambda *_: home)
    monkeypatch.setattr(pager_usb.select,"select",lambda readers,*_: (readers,[],[]))
    with pytest.raises(OSError):pager_usb.relay(left,right,lambda _:None,home=True)
    assert right.out == [frame(b'LP2Q')]
    assert left.out == [frame(b'LP2S0000000')]
    home.start.assert_called_once()
    assert home.stop.called


def test_double_click_to_safari_and_exit(monkeypatch):
    """Two USB endpoints, the real relay and a loopback HTTP client. No device access."""
    import socket
    import threading
    from urllib.parse import urlsplit
    class End:
        def __init__(self, stream):
            self.fileno, self.read, self.write = stream.fileno, stream.recv, stream.send

    monkeypatch.setattr(pager_lan,'home_address',lambda: ipaddress.IPv4Interface('127.0.0.1/32'))
    left,stm=socket.socketpair()
    right,xiao=socket.socketpair()
    stm.settimeout(2)
    xiao.settimeout(2)
    shut=threading.Event()
    logs=[]
    def notify(message):
        logs.append(message)
        if message.startswith("已关闭家庭"):shut.set()
    def run():
        try:
            pager_usb.relay(End(left),End(right),notify,home=True)
        except OSError:
            return
    worker=threading.Thread(target=run,daemon=True)
    worker.start()
    try:
        xiao.sendall(pager_usb.packet(b'LP2S0000000'))
        assert stm.recv(100)==pager_usb.packet(b'LP2S0000000')
        stm.sendall(pager_usb.packet(b'LP2A'))
        msg=stm.recv(100)
        assert msg.startswith(b'@LP2L') and msg.endswith(b'\n')
        url=urlsplit(msg[5:-4].decode())
        assert len(msg)<=41 and url.fragment
        http_client=http.client.HTTPConnection(url.hostname,url.port,timeout=3)
        http_client.request('GET','/api/state',headers={'X-Pager-Key':url.fragment})
        assert xiao.recv(100)==pager_usb.packet(b'LP2Q')
        xiao.sendall(pager_usb.packet(b'LP2B'+b'0'*34))
        response=http_client.getresponse()
        assert response.status==200 and json.loads(response.read())['contacts']==[]
        http_client.close()
        stm.sendall(pager_usb.packet(b'LP2X'))
        assert shut.wait(2)
        assert url.fragment not in str(logs)
    finally:
        stm.close()
        xiao.close()
        worker.join(1)
        left.close()
        right.close()
    assert not worker.is_alive()
