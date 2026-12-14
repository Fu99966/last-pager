#pragma once
#include "link_wire.h"

namespace pager {
// Shared frame layout: SSD1306 page order, 64 independent 16-byte chunks.
struct Voice {
  // The board drives one OLED. Keep its staging buffer in zero-filled RAM
  // instead of embedding 1 KiB of zeros in the initialized Controls object.
#if defined(STM32F413xx)
  inline static
#endif
  uint8_t frame[1024]={};
  uint8_t id=0;
  uint32_t mask[2]={},last=0;
  bool enabled=false;
  bool ready(uint32_t now) const {return enabled && now-last<3500;}
  bool full() const {return (mask[0]&mask[1])==UINT32_MAX;}
  void clear() {
    mask[0]=mask[1]=0;
    memset(frame,0,sizeof frame);
  }
  template<class Port> void send(Port &out,char op) const {
    char cmd[]="LP2V000";
    cmd[4]=op;cmd[5]=lastpager::hexDigit(id>>4);cmd[6]=lastpager::hexDigit(id);
    lastpager::emit(out,cmd);
  }
  static int hex(char c) {
    if(c>='0' && c<='9')return c-'0';
    return c>='A' && c<='F'?c-'A'+10:-1;
  }
  static unsigned pair(const char *s) {
    return (unsigned(hex(s[0]))<<4)|unsigned(hex(s[1]));
  }
  void block(const char *s) {
    unsigned n=pair(s);
    if(n>=64)return;
    uint8_t data[16];
    for(int k=0;k<16;++k) {
      unsigned v=pair(s+2+2*k);
      if(v>255)return;
      data[k]=v;
    }
    memcpy(frame+16*n,data,16);
    mask[n/32]|=1UL<<(n%32);
  }
};
}
