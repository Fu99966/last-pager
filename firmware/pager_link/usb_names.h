#pragma once
#include "book.h"
#include "link_wire.h"

namespace lastpager {

// Only the USB side receives full additions. The STM32 uses its original,
// shorter receiver and never receives these requests or the name replies.
struct UsbReceiver {
  char line[94 + 3] = {}; // body, '*', two CRC digits
  uint8_t size = 0;
  bool reading = false;
  bool feed(char c) {
    if (c == '@') { size=0; reading=true; return false; }
    if (!reading) return false;
    if (c == '\n') {
      reading=false;
      if (size<7 || line[size-3]!='*' || memcmp(line,"LP2",3)) return false;
      line[size-3]=0;
      uint8_t check=crc8(line);
      return line[size-2]==hexDigit(check>>4) && line[size-1]==hexDigit(check);
    }
    if (size>=sizeof line || c<33 || c>126) { reading=false; return false; }
    line[size++]=c;
    return false;
  }
};

inline int usbNibble(char c) {
  if (c>='0' && c<='9') return c-'0';
  if (c>='A' && c<='F') return c-'A'+10;
  return -1;
}

inline bool usbAdd(Book &next,const char *data) {
  const char *dot=strchr(data,'.');
  if (!dot || dot==data || dot-data>48 || ((dot-data)&1)) return false;
  char name[25]={};
  for (size_t i=0;data<dot;++i,data+=2) {
    int hi=usbNibble(data[0]), lo=usbNibble(data[1]);
    if (hi<0 || lo<0 || (hi==0 && lo==0)) return false;
    name[i]=char(16*hi+lo);
  }
  return next.add(name,dot+1);
}

// Dispatch only complete, CRC-checked USB frames. Only the explicit USB transfer exports the current number.
template<class Port,class Commit>
bool usbNames(const char *msg,bool available,const Book &book,Port &port,Commit commit) {
  if (!strncmp(msg,"LP2T",4)) {
    // Match both slot and tail. Echo the per-request tag only on success.
    if (!available || strlen(msg)!=13 || !book.current || msg[4]!='0'+book.current ||
        memcmp(msg+5,book.tail(book.current),4) || strspn(msg+9,"0123456789ABCDEF")!=4) {
      emit(port,"LP2T0"); return true;
    }
    char reply[30]={};
    memcpy(reply,msg,13);
    strcpy(reply+13,book.entries[book.current-1].phone);
    emit(port,reply);
    memset(reply,0,sizeof reply);
    return true;
  }
  if (!strncmp(msg,"LP2R",4)) {
    if (!available || msg[4]<'1' || msg[4]>'8' || msg[5] || msg[4]-'0'>book.count) {
      emit(port,"LP2R0");
      return true;
    }
    uint8_t id=msg[4]-'0';
    char reply[58]="LP2R";
    reply[4]=msg[4];
    memcpy(reply+5,book.tail(id),4);
    size_t i=9;
    const auto *name=reinterpret_cast<const uint8_t *>(book.entries[id-1].name);
    for (size_t n=0;n<24 && name[n];++n) {
      reply[i++]=hexDigit(name[n]>>4);
      reply[i++]=hexDigit(name[n]);
    }
    reply[i]=0;
    emit(port,reply);
    return true;
  }
  if (!strncmp(msg,"LP2W",4)) {
    Book next=book;
    const bool ok=available && usbAdd(next,msg+4) && commit(next);
    emit(port,ok?"LP2W+":"LP2W-");
    return true;
  }
  return false;
}
}
