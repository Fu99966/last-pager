#pragma once
#include <stdint.h>
#include <string.h>
namespace lastpager {
inline bool validName(const char *s) {
  const uint8_t *p=(const uint8_t*)s;
  uint8_t n=0;
  while(*p) {
    uint32_t v=*p++;
    if(++n>6 || v<32 || v==127) return false;
    if(v<128)continue;
    if(v<194||v>244)return false;
    int len=v<224?1:v<240?2:3;
    v&=0x7f>>(len+1);
    for (int i=0;i<len;++i) {
      if((*p&192)!=128)return false;
      v=(v<<6)|(*p++&63);
    }
    if((len==2 && v<0x800)||(len==3 && v<0x10000)||v>0x10ffff||
       v<160||(v>=0xd800&&v<=0xdfff)||(v>=0x202a&&v<=0x202e)||(v>=0x2066&&v<=0x2069)) return false;
  }
  return n>0 && s[0]!=' ' && p[-1]!=' ';
}
inline bool validPhone(const char *s) {
  if(*s=='+')++s;
  size_t n=strlen(s);
  if(n<7||n>15)return false;
  while (*s) {if(*s<'0'||*s>'9')return false; ++s;}
  return true;
}
struct Entry {char name[25]={}; char phone[17]={};};
struct Book {
  uint8_t version=1,count=0,current=0;
  Entry entries[8];
  bool valid() const {
    if(version!=1 || count>8 || current>count || (!count)!=(!current))return false;
    for (int i=0;i<count;++i) {
      const Entry& e=entries[i];
      if (e.name[24]||e.phone[16]||!validName(e.name)||!validPhone(e.phone)) return false;
    }
    return true;
  }
  bool add(const char *name,const char *phone) {
    if(count>=8 || !validName(name) || !validPhone(phone))return false;
    for(int i=0;i<count;++i)if(!strcmp(entries[i].phone,phone))return false;
    strcpy(entries[count].name,name);strcpy(entries[count].phone,phone);
    ++count; if (!current) current=1;
    return true;
  }
  const char *tail(uint8_t id) const {
    if(!id||id>count)return "0000";
    const char *p=entries[id-1].phone;
    return p+strlen(p)-4;
  }
  bool select(uint8_t id) {
    if (!id||id>count)return false;
    current=id;return true;
  }
  bool cycle(uint8_t from) {
    if (from!=current || !count)return false;
    return select(current%count+1);
  }
};
}
