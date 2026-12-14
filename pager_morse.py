"""Physical setup only. No transmission API. Messages use the same text for UCS2 and OLED."""
import queue
import re
import secrets
import time
import zlib

DEFAULTS = {
    '..':'我想你了', '.-.':'我到家了，放心吧', '--':'今天有点累，想听听你的声音',
    '..-':'记得好好吃饭', '-.-':'抬头看看月亮吧', '.-.-':'我爱你',
    '--..':'今天过得怎么样？', '...-':'不用回复，只是想起你了',
}


def phrase(code, text):
    from pager_text import _font, _pack, Image, ImageDraw
    if not re.fullmatch(r'[.-]{1,5}', code):
        raise ValueError('请用点和划输入 1 至 5 拍。')
    if not re.fullmatch(r'[\u4e00-\u9fffA-Za-z0-9 ，。！？、,.!?]{1,16}', text) or not text.strip():
        raise ValueError('请输入 1 至 16 个常用汉字、字母、数字或标点。')
    key=int('1'+code.replace('.', '0').replace('-', '1'),2)
    canvas=Image.new('L',(128,32))
    font=_font(15)
    for i,c in enumerate(text):
        x=(128-16*min(len(text)-8*(i//8),8))//2+16*(i%8)
        y=(8 if len(text)<=8 else 16*(i//8))
        a,b,r,d=font.getbbox(c)
        ImageDraw.Draw(canvas).text((x+(16-r+a)//2-a,y+(16-d+b)//2-b),c,font=font,fill=255)
    # _pack expects 64 rows
    full=Image.new('L',(128,64))
    full.paste(canvas,(0,0))
    pixels=_pack(full.point(lambda x:255 if x>=104 else 0))[:512]
    return bytes([key,len(text)])+text.encode('utf-16-be').ljust(32,b'\0')+pixels+bytes(14)


class Setup:
    def __init__(self, stm, xiao):
        self.stm,self.xiao=stm,xiao
        self.pending=None

    def feed(self, body):
        q=self.pending
        if q is not None and body.startswith((b'LP2T',b'LP2K')):
            try:
                q.put_nowait(body)
            except queue.Full:
                pass

    def apply(self, action, fields, state):
        q=self.pending=queue.Queue(8)
        deadline=time.monotonic()+2.4
        def receive(prefix):
            while True:
                try:
                    data=q.get(timeout=max(0,deadline-time.monotonic()))
                except queue.Empty:
                    raise TimeoutError() from None
                if data.startswith(prefix):
                    return data[len(prefix):]
        try:
            if action=='bind':
                slot=state['current']
                if not slot or fields.get('id')!=str(slot) or fields.get('tail')!=state['contacts'][slot-1]['tail']:
                    raise ValueError('当前联系人已变化，请重新核对。')
                tag=('LP2T'+str(slot)+fields['tail']+secrets.token_hex(2).upper()).encode()
                self.xiao(tag)
                phone=receive(tag)
                if not re.fullmatch(rb'\+?[0-9]{7,15}',phone) or phone[-4:]!=tag[5:9]:
                    raise ValueError('设备号码核对失败。')
                blob=(bytes([64+slot,len(phone)])+phone).ljust(560,b'\0')
            else:
                blob=phrase(fields.get('code',''),fields.get('text','').strip())
            tx=secrets.token_hex(1).upper().encode()
            for i in range(35):
                self.stm(b'LP2M'+tx+b'%02X'%i+blob[i*16:i*16+16].hex().upper().encode())
                time.sleep(.009)
            digest=b'%08X'%zlib.crc32(blob)
            self.stm(b'LP2M'+tx+b'FF'+digest)
            if receive(b'LP2K'+tx+digest)!=b'+':
                raise ValueError('小屏未保存，请重新扫码并核对当前联系人。')
        finally:
            self.pending=None


if __name__=='__main__':
    print('// Generated with pager_morse.py. Default phrases and 128x32 previews.')
    print('static constexpr unsigned char defaults[][560]={')
    for code,text in DEFAULTS.items():
        print('{'+','.join(map(str,phrase(code,text)))+'}, // '+code+' '+text)
    print('};')
