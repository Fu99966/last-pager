#pragma once
#include "controls.h"
#include "offline_book.h"

namespace pager {
// XIAO is authoritative for contact additions. USB exchanges slot numbers and
// four trailing digits only. Offline selections sync only to a matching roster.
struct Mirror {
  OfflineBook book;
  bool saved=true;
  bool rosterOk(const char *msg) const {
    if(strlen(msg)!=38 || memcmp(msg,"LP2B",4))return false;
    if(msg[4]<'0'||msg[4]>'8'||msg[5]<'0'||msg[5]>msg[4]||
       ((msg[4]=='0')!=(msg[5]=='0')))return false;
    for(int i=6;i<38;++i)if(msg[i]<'0'||msg[i]>'9')return false;
    return true;
  }
  template<class Port> void accept(Controls &ui,const char *msg,uint32_t now,Port &usb) {
    if(!strncmp(msg,"LP2V",4)) {ui.voiceFrame(msg,now,usb);return;}
    if (!rosterOk(msg)) {
      if (!book.pending || !strncmp(msg,"LP2L",4) || !strcmp(msg,"LP2X")) ui.receive(msg,now);
      return;
    }
    uint8_t n=msg[4]-'0', pick=msg[5]-'0';
    const char *tails=msg+6;
    if(book.pending && n==book.count && pick!=book.current && book.current && book.current<=n) {
      bool same=true;
      for(int i=0;i<n;++i)if(memcmp(tails+4*i,book.tails[i],4))same=false;
      if (same) {
        char update[]="LP2C00000";
        update[4]+=book.current;
        memcpy(update+5,book.tails[book.current-1],4);
        lastpager::emit(usb,update);return;
      }
    }
    saved=book.sync(n,pick,tails);
  }
  template<class Port> void action(Controls &ui,Gesture g,uint32_t now,Port &usb) {
    if(g!=Gesture::Triple || ui.linked(now)) {ui.handle(g,now,usb);return;}
    if (!book.count) {ui.enter(Empty,now);return;}
    if(book.count>1)saved=book.cycle();
    ui.known=false;
    ui.remote=lastpager::Snapshot();
    ui.remote.count='0'+book.count;
    ui.remote.selected='0'+book.current;
    memcpy(ui.remote.tail,book.tails[book.current-1],5);
    ui.enter(Person,now);
  }
};
}
