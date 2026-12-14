#pragma once
#include <stdint.h>
#include <string.h>
#include "hanzi.h"

namespace pager {
enum Scene : uint8_t { SKY, NOTE, PULSE };
struct Show {
  Scene scene = SKY;
  uint32_t since = 0;
  bool pressed = false;
  void tick(uint32_t now, bool held) {
    const uint32_t age = now - since;
    if (age >= (scene == PULSE ? 6000u : 7000u) ||
        (held && !pressed && age >= 300)) {
      scene = Scene((scene + 1) % 3);
      since = now;
    }
    pressed = held;
  }
};

// Page order matches the controller RAM. The native test uses the same renderer.
struct Canvas {
  uint8_t data[1024];
  static int magnitude(int x) { return x < 0 ? -x : x; }
  void dot(int x, int y, bool on = true) {
    if (unsigned(x) >= 128 || unsigned(y) >= 64) return;
    uint8_t &b = data[(y >> 3) * 128 + x];
    uint8_t m = uint8_t(1u << (y & 7));
    if (on) b |= m; else b &= uint8_t(~m);
  }
  void line(int x, int y, int X, int Y) {
    int dx = magnitude(X-x), dy = -magnitude(Y-y);
    int sx = x<X ? 1 : -1, sy = y<Y ? 1 : -1, err = dx+dy;
    for (;;) {
      dot(x,y);
      if (x==X && y==Y) return;
      int e = err*2;
      if (e>=dy) { err+=dy; x+=sx; }
      if (e<=dx) { err+=dx; y+=sy; }
    }
  }
  void spark(int x, int y, int radius) {
    line(x-radius,y,x+radius,y);
    line(x,y-radius,x,y+radius);
    if (radius<3) return;
    for (int i=-1;i<=1;i+=2) { dot(x+i,y-1); dot(x+i,y+1); }
    dot(x,y-radius-1); dot(x,y+radius+1);
  }
  void sky(uint32_t ms) {
    // A still sky, with independent phases. The moon and horizon stay anchored.
    static const uint8_t stars[][2] = {
      {4,19},{10,4},{31,8},{19,29},{38,22},{52,4},{61,16},{67,37},
      {81,5},{87,29},{97,17},{106,38},{121,31},{123,8},{7,34},{34,39},
      {2,8},{46,11},{24,21},{90,10},{78,23},{54,36},{114,24},{39,3},
      {126,18},{100,4},{8,25},{31,30},{47,28},{76,12},{92,35},{115,34},
      {14,21},{57,25},{63,6},{83,32},{105,27},{74,42},{36,15},{23,37}
    };
    for (unsigned i=0; i<sizeof(stars)/sizeof(stars[0]); ++i) {
      int p = (ms/105 + i*17) % (23 + i%6);
      if (i>=16 && p<3) continue;
      int size = i<16 ? (p<1 ? 3 : p<3 ? 2 : p<7 ? 1 : 0) : 0;
      spark(stars[i][0],stars[i][1],size);
    }
    for (int y=-9;y<=9;++y)
      for (int x=-9;x<=9;++x)
        if (x*x+y*y<=81 && (x-4)*(x-4)+(y+3)*(y+3)>72) dot(18+x,12+y);
    // A meteor enters from the upper right. A fleck remains where it landed.
    for (int i=0;i<2;++i) {
      int t = int(ms) - (i ? 3910 : 470);
      if (t < 0) continue;
      int end = i ? 71 : 41;
      int p = t<1380 ? t*65/1380 : 65;
      int x = end+65-p, y = p/2+2;
      int tail = t<1380 ? 25 : 25 - (t-1380)/15;
      for (int j=1;j<tail;++j) {
        if (j<11 || (j&1)) dot(x+j,y-j/2);
        if (j<6) dot(x+j,y-j/2+1);
      }
      spark(x,y,t<1380 ? 2 : t<1580 ? 4 : t<1860 ? 2 : 1);
    }
    // Stepped mountain ridges, snow and a lit cabin below the pass.
    static const uint8_t ridge[][2] = {
      {0,43},{9,48},{22,38},{36,51},{46,46},{60,54},{79,44},
      {87,47},{99,36},{113,46},{120,42},{127,45}
    };
    for (unsigned i=1; i<sizeof(ridge)/2; ++i)
      line(ridge[i-1][0],ridge[i-1][1],ridge[i][0],ridge[i][1]);
    line(16,44,21,42); line(21,42,23,44); line(23,44,25,41);
    line(94,42,99,40); line(99,40,101,42); line(101,42,104,40);
    line(0,59,19,56); line(19,56,42,61); line(42,61,71,59);
    line(81,59,107,55); line(107,55,127,58);
    for (int i=0;i<8;++i) {
      const int x = i<4 ? 3+i*9 : 95+(i-4)*9;
      int base = i<4 ? 58 : 56, h = 5 + (i*7)%9;
      for (int j=0; j<h; ++j) {
        int r = (j+1)/3;
        line(x-r, base-h+j,x+r,base-h+j);
      }
    }
    line(68,54,75,48); line(75,48,82,54);
    line(70,54,70,59); line(80,54,80,59); line(70,59,81,59);
    line(78,50,78,47); dot(79,45); dot(78,43);
    for (int j=54;j<=56;++j) line(73,j,76,j);
  }

  void note() {
    // The top line is an envelope, four-digit call number and a local DEMO badge.
    line(6,3,21,3); line(6,13,21,13); line(6,3,6,13); line(21,3,21,13);
    line(6,4,13,9); line(14,9,21,4); line(7,12,11,8); line(16,8,20,12);
    static const uint8_t number[][7] = {
      {14,17,19,21,25,17,14}, {14,17,1,2,4,8,31},
      {31,16,30,1,1,17,14}, {31,1,2,4,8,8,8}
    };
    for (int i=0;i<4;++i) for (int y=0;y<7;++y) for (int x=0;x<5;++x)
      if (number[i][y] & (16>>x)) dot(28+i*7+x,5+y);
    static const uint8_t demo[][7] = {
      {30,17,17,17,17,17,30},{31,16,16,30,16,16,31},
      {17,27,21,21,17,17,17},{14,17,17,17,17,17,14}
    };
    for (int y=2;y<=14;++y) line(89,y,122,y);
    for (int i=0;i<4;++i) for(int y=0;y<7;++y) for(int x=0;x<5;++x)
      if (demo[i][y] & (16>>x)) dot(93+i*7+x,5+y,false);
    line(6,18,121,18);
    for (int r=0;r<2;++r) for (int i=0;i<7;++i)
      for(int y=0;y<16;++y) for(int x=0;x<16;++x)
        if (kMessage[r][i][y] & (0x8000u>>x)) dot(8+i*16+x,24+r*21+y);
  }

  static int wave(int x) {
    int t = x % 60;
    if (t>=5 && t<=11) return -(3-magnitude(t-8));
    if (t>=14 && t<=16) return (t-14)*2;
    if (t>=17 && t<=19) return 4-(t-16)*5;
    if (t>=20 && t<=22) return -11+(t-19)*6;
    if (t>=23 && t<=26) return 2*(26-t);
    if (t>=30 && t<=40) return -(5-magnitude(t-35));
    return 0;
  }

  void pulse(uint32_t ms) {
    // Two beats, the second slightly smaller, then rest. A drawn rhythm only.
    int phase = ms % 1200;
    int a = 160-magnitude(phase-140), b = 130-magnitude(phase-450);
    int kick = a>b ? a : b;
    if (kick<0) kick=0;
    int width = 30 + (kick*12/160);
    int height = width*14/16;
    const uint16_t heart[14] = {
      0x3c3c,0x7e7e,0xffff,0xffff,0xffff,0xffff,0x7ffe,
      0x3ffc,0x1ff8,0x0ff0,0x07e0,0x03c0,0x0180,0x0000
    };
    for (int j=0; j<height;++j) for(int i=0;i<width;++i) {
      int x=i*16/width, y=j*14/height;
      if (!(heart[y] & (0x8000u>>x))) continue;
      if ((x==2 && (y==3||y==4)) || (x==3 && y==2) || (x==4 && y==2)) continue;
      dot(64-width/2+i,21-height/2+j);
    }
    for (int s=-1;s<=1;s+=2) {
      spark(64+s*44,18,1+kick/64);
      spark(64+s*32,6,1);
      dot(64+s*53,30); dot(64+s*23,35);
      if (kick>30) {
        int x=64+s*(23+kick/30);
        line(x,15,x+s*2,19); line(x+s*2,19,x,23);
      }
    }
    // Move the crest past x=64 at the start of the main beat.
    int shift = (phase / 20 + 8);
    int previous = wave(shift);
    for (int x=1;x<128;++x) {
      int w = wave(x+shift);
      line(x-1,53+previous,x,53+w);
      previous = w;
    }
  }
  void draw(Scene s, uint32_t ms) {
    memset(data,0,sizeof(data));
    if (s==SKY) sky(ms);
    else if (s==NOTE) note();
    else pulse(ms);
  }
  uint32_t signature() const {
    uint32_t hash = 2166136261u;
    for (uint8_t byte : data) hash = (hash ^ byte) * 16777619u;
    return hash;
  }
};
}
