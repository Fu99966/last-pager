"""Optional native-frame check. Run tests/run-pager.sh, then use Pillow and zxing-cpp."""
import subprocess
from pathlib import Path
import zxingcpp
from PIL import Image

def render(case):
    command = [Path(".work/lan_qr_native"),"frame"] if case == 3 else [Path(".work/pager_link_native"),str(case)]
    pixels = subprocess.check_output(command)
    assert len(pixels)==1024
    return Image.frombytes("L", (128,64), bytes(
        255 if pixels[(y//8)*128+x] & (1<<(y%8)) else 0
        for y in range(64) for x in range(128)))

if __name__=="__main__":
    for case, expected in enumerate(("WIFI:T:WPA;S:BB42;P:ABCDEF1234;;","http://10.1.1.1",
                                     "http://192.168.1.12:8764#Ax_f-23"),1):
        code=zxingcpp.read_barcode(render(case))
        assert code is not None and code.text==expected
    print("PASS 3 decoded 128x64 screens including the single home Wi-Fi code")
