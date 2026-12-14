#include "../firmware/pager/tiny_qr.h"
#include <cassert>
#include <cstdio>
#include <cstdint>

static uint32_t matrixHash(const pager::TinyQR &qr) {
  uint32_t hash=2166136261u;
  for(int y=0;y<25;++y) for(int x=0;x<25;++x)
    hash=(hash^uint32_t(qr.dark(x,y)))*16777619u;
  return hash;
}

int main(int argc, char **argv) {
  pager::TinyQR qr;
  if (argc==2) {
    if (!qr.encode(argv[1])) return 1;
    // PGM image at actual display scale for offline decoder checks.
    std::printf("P5\n128 64\n255\n");
    for (int y=0;y<64;++y) for (int x=0;x<128;++x) {
      bool ink=x>=8 && y>=7 && qr.dark((x-8)/2,(y-7)/2);
      std::putchar(x>=66 || ink?0:255);
    }
    return 0;
  }
  assert(!qr.encode(nullptr));
  assert(!qr.encode(""));
  assert(!qr.encode("a\tb"));
  assert(!qr.encode("中文"));
  assert(qr.encode("0123456789abcdef0123456789abcdef"));
  assert(!qr.encode("0123456789abcdef0123456789abcdef0"));
  for(int y=-1;y<=25;++y) for(int x=-1;x<=25;++x) assert(!qr.dark(x,y));
  assert(qr.encode("WIFI:T:WPA;S:BB42;P:aBcDeF12;;"));
  const auto wifi=matrixHash(qr);
  assert(qr.dark(8,17) && qr.dark(18,18) && !qr.dark(17,17));
  assert(!qr.dark(-1,1) && !qr.dark(1,-1) && !qr.dark(25,0) && !qr.dark(0,25));
  assert(qr.encode("http://10.1.1.1"));
  const auto site=matrixHash(qr);
  // Both golden matrices independently decoded from a 128x64 1-bit source.
  assert(wifi==0x0c44c88bu && site==0x376822efu);
  assert(qr.encode("WIFI:T:WPA;S:BB42;P:aBcDeF12;;") && wifi==matrixHash(qr));
  std::printf("Two version 2-L matrices: %08x %08x\n",wifi,site);
}
