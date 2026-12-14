#pragma once
#include <stdint.h>
#include <string.h>

namespace lastpager {
// Printable, bounded frame. Only accept complete frames, even after UART0 boot noise.
inline uint8_t crc8(const char *s) {
  uint8_t crc=0;
  while (*s) {
    crc ^= uint8_t(*s++);
    for(int i=0;i<8;++i) crc=uint8_t((crc<<1)^((crc&128)?7:0));
  }
  return crc;
}
inline char hexDigit(unsigned i) {return "0123456789ABCDEF"[i&15];}
template<class Port> void emit(Port& port,const char* msg) {
  uint8_t check=crc8(msg);
  port.write('@'); port.print(msg); port.write('*');
  port.write(hexDigit(check>>4)); port.write(hexDigit(check)); port.write('\n');
}
struct Receiver {
  char line[44]={};
  uint8_t n=0;
  bool active=false;
  bool feed(char c) {
    if (c=='@') {n=0; active=true; return false;}
    if (!active) return false;
    if(c=='\n') {
      active=false;
      if (n<7 || line[n-3]!='*' || memcmp(line,"LP2",3)!=0) return false;
      line[n-3]=0;
      uint8_t check=crc8(line);
      return hexDigit(check>>4)==line[n-2] && hexDigit(check)==line[n-1];
    }
    if(n>=sizeof line || c<33 || c>126) {active=false;return false;}
    line[n++]=c;
    return false;
  }
};
struct Snapshot {
  char count='0',selected='0',mode='0';
  char tail[5]="0000",ssid[5]="",key[11]="";
  bool decode(const char *s) {
    size_t n=strlen(s);
    if ((n!=11 && n!=25) || memcmp(s,"LP2S",4)) return false;
    if (s[4]<'0'||s[4]>'8'||s[5]<'0'||s[5]>s[4]||((s[4]=='0')!=(s[5]=='0'))) return false;
    for(int i=6;i<10;++i) if (s[i]<'0'||s[i]>'9') return false;
    if(s[10]<'0'||s[10]>'2'||((s[10]=='1')!=(n==25))) return false;
    for(size_t i=11;i<n;++i)
      if(!((s[i]>='A'&&s[i]<='Z')||(s[i]>='0'&&s[i]<='9')))return false;
    count=s[4];selected=s[5];mode=s[10];memcpy(tail,s+6,4);
    memset(ssid,0,sizeof ssid);memset(key,0,sizeof key);
    if(mode=='1') {memcpy(ssid,s+11,4);memcpy(key,s+15,10);}
    return true;
  }
  void encode(char *output) const {
    memcpy(output,"LP2S",4);
    output[4]=count; output[5]=selected;memcpy(output+6,tail,4);output[10]=mode;
    if(mode=='1') {memcpy(output+11,ssid,4);memcpy(output+15,key,10);output[25]=0;}
    else output[11]=0;
  }
};
}
