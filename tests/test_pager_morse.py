import zlib
import pytest
import pager_morse as m
import pager_usb as usb


def test_defaults():
    pytest.importorskip("PIL")
    from pager_text import FONT
    from pathlib import Path
    if not Path(FONT).is_file():
        pytest.skip('Mac glyph asset')
    for key,words in m.DEFAULTS.items():
        data=m.phrase(key,words)
        assert len(data)==560 and data[1]==len(words)
        assert data[2:2+len(words)*2].decode('utf-16-be')==words
        assert any(data[34:546])
    for key,words in [('', '甲'),('......','甲'),('..','A'*17),('..','\u202e')]:
        with pytest.raises(ValueError):
            m.phrase(key,words)


def test_config_only(monkeypatch):
    monkeypatch.setattr(m.time,'sleep',lambda _:None)
    state={'contacts':[{'tail':'0001'}],'current':1}
    data=bytearray()
    queries=[]
    def peer(tag):
        queries.append(tag)
        reply=tag+b'+0000001'
        assert usb.valid(usb.packet(reply),False)
        assert not usb.valid(usb.packet(reply),True)
        setup.feed(reply)
    def display(body):
        assert len(body)<=41 and body.startswith(b'LP2M')
        idx=int(body[6:8],16)
        if idx==255:
            assert zlib.crc32(data)==int(body[8:],16)
            ack=b'LP2K'+body[4:6]+body[8:]+b'+'
            assert usb.valid(usb.packet(ack),True)
            assert not usb.valid(usb.packet(ack),False)
            setup.feed(ack)
        else:
            assert idx==len(data)//16
            data.extend(bytes.fromhex(body[8:].decode()))
    setup=m.Setup(display,peer)
    with pytest.raises(ValueError):
        setup.apply('bind',{'id':'2','tail':'0001'},state)
    assert not queries
    setup.apply('bind',{'id':'1','tail':'0001'},state)
    assert len(queries)==1 and data[:10]==bytes([65,8])+b'+0000001'
    assert len(data)==560 and setup.pending is None


def test_native_wire(tmp_path):
    pytest.importorskip("PIL")
    from pager_text import FONT
    from pathlib import Path
    import subprocess
    import shutil
    if not Path(FONT).is_file() or not shutil.which('clang++'):
        pytest.skip("requires local Mac toolchain")
    exe=tmp_path/'morse_wire'
    subprocess.run(['clang++','-std=c++17','-Ifirmware/pager','-Ifirmware/common',
                    'tests/morse_wire.cpp','-o',str(exe)],check=True)
    with subprocess.Popen([str(exe)],stdin=subprocess.PIPE,stdout=subprocess.PIPE) as p:
        def stm(body):
            p.stdin.write(usb.packet(body))
            if body[6:8]==b'FF':
                p.stdin.flush()
                import select
                assert select.select([p.stdout],[],[],2)[0]
                line=p.stdout.readline()
                assert usb.valid(line,True)
                bridge.feed(line[1:-4])
        bridge=m.Setup(stm,lambda tag: bridge.feed(tag+b'+0000001'))
        bridge.apply('bind',dict(id='1',tail='0001'),dict(current=1,contacts=[dict(tail='0001')]))
        bridge.apply('phrase',dict(code='.-',text='回家啦'),{})
        p.stdin.close()
        assert p.wait(timeout=3)==0
