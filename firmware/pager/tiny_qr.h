#pragma once
#include <stdint.h>
#include <string.h>

namespace pager {
// QR 2-L in byte mode, mask 0. Matrix coordinates exclude the white surround.
// No heap, dynamic string, external encoder or network request.
struct TinyQR {
  static constexpr int size = 25;
  bool dark(int x, int y) const {
    return unsigned(x)<size && unsigned(y)<size && ((rows[y]>>x)&1u);
  }

  bool encode(const char *ascii) {
    memset(rows, 0, sizeof rows);
    if (!ascii || !*ascii) return false;
    unsigned n=0;
    while (ascii[n]) {
      if (n>=32 || ascii[n]<' ' || ascii[n]>'~') return false;
      ++n;
    }

    // One block: 34 data bytes and 10 Reed-Solomon parity bytes.
    uint8_t word[44]={};
    word[0]=uint8_t(0x40 | (n>>4));
    word[1]=uint8_t(n<<4);
    for (unsigned i=0; i<n; ++i) {
      word[i+1] |= uint8_t(ascii[i]>>4);
      word[i+2]  = uint8_t(ascii[i]<<4);
    }
    // Last low nibble is the zero terminator, even at capacity.
    for (unsigned i=n+2; i<34; ++i) word[i]=((i-n)&1)?0x11:0xec;
    parity(word);

    target(3,3,3); target(21,3,3); target(3,21,3); target(18,18,2);
    for (int i=8; i<=16; i+=2) { set(6,i); set(i,6); }
    set(8,17);
    // BCH-encoded and whitened format bits for L/0, least significant first.
    for (int i=0; i<15; ++i) if (0x77c4u & (1u<<i)) {
      if (i<8) {
        set(8,i+(i>=6)); set(24-i,8);
      } else {
        set(14-i+(i==8),8); set(8,10+i);
      }
    }
    int bit=0;
    bool up=true;
    for (int right=24; right>0; right-=2) {
      if (right==6) --right; // skip vertical timing pattern
      for (int step=0; step<25; ++step) {
        int y=up?24-step:step;
        for (int x=right; x>=right-1; --x) {
          if (x==6 || y==6 || (x<9 && (y<9 || y>=17)) ||
              (x>=17 && y<9) || (x>=16 && x<=20 && y>=16 && y<=20)) continue;
          // Seven masked zero remainder bits follow the last parity byte.
          bool value=bit<352 && (word[bit/8] & (0x80u>>(bit%8)));
          if (value != (((x+y)&1)==0)) set(x,y);
          ++bit;
        }
      }
      up=!up;
    }
    return bit==359;
  }

 private:
  uint32_t rows[size]={};
  void set(int x,int y) { rows[y]|=uint32_t(1)<<x; }
  void target(int cx,int cy,int r) {
    for (int y=-r; y<=r; ++y) for (int x=-r; x<=r; ++x) {
      if (x==r || y==r || x==-r || y==-r ||
          (x>1-r && x<r-1 && y>1-r && y<r-1)) set(cx+x,cy+y);
    }
  }
  static uint8_t multiply(uint8_t a,uint8_t b) {
    uint8_t result=0;
    while (b) {
      if (b&1) result^=a;
      a=uint8_t((a<<1)^((a&128)?0x11d:0));
      b>>=1;
    }
    return result;
  }
  static void parity(uint8_t *word) {
    // Coefficients below x^10 of product (x + alpha^i), i=0..9, alpha=2.
    static const uint8_t poly[]={216,194,159,111,199,94,95,113,157,193};
    uint8_t *rem=word+34;
    for (unsigned i=0; i<34; ++i) {
      uint8_t lead=word[i]^rem[0];
      for (unsigned k=0; k<10; ++k)
        rem[k]=uint8_t((k==9?0:rem[k+1]) ^ multiply(lead,poly[k]));
    }
  }
};
}
