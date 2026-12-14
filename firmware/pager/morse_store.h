#pragma once
#include "offline_book.h"
#include "voice.h"
namespace pager {
namespace notes {
#include "morse_defaults.h"
constexpr unsigned size=560, stride=568, slots=131072/stride;
inline uint32_t crc(const uint8_t *p) {
  uint32_t c=~0u;
  for(unsigned k=0;k<size;k++){
    c^=p[k];
    for(int i=0;i<8;i++) c=(c>>1)^((c&1)?0xedb88320u:0);
  }
  return ~c;
}
#ifdef PAGER_BOOK_SIM
inline uint8_t memory[131072];
inline const uint8_t *base=memory;
#else
inline const uint8_t *base=reinterpret_cast<const uint8_t *>(0x08040000);
#endif
inline bool valid(const uint8_t *p) {
  if(!p[1]||p[1]>16)return false;
  if(p[0]>=2 && p[0]<=63)return true;
  if(p[0]<65||p[0]>72||p[p[1]+2])return false;
  int i=p[2]=='+'?1:0;
  if(p[1]-i<7||p[1]-i>15)return false;
  for(;i<p[1];++i)if(p[2+i]<'0'||p[2+i]>'9')return false;
  return true;
}
struct Store {
  const uint8_t *records[73]={};
  unsigned next=0;
  void begin(){
    next=0;
    memset(records,0,sizeof records);
    for(auto &d:defaults)records[d[0]]=d;
    for(unsigned i=0;i<slots;i++){
      auto p=base+i*stride;
      if(*p==255 && p[size+4]==255)continue;
      next=i+1;
      uint32_t want;
      memcpy(&want,p+size,4);
      if(!memcmp(p+size+4,"BBM1",4)&&valid(p)&&crc(p)==want)records[p[0]]=p;
    }
  }
  const char *number(unsigned slot,const char *tail) const {
    if(!slot||slot>8)return nullptr;
    auto p=records[64+slot];
    if(!p || memcmp(p+2+p[1]-4,tail,4))return nullptr;
    return reinterpret_cast<const char *>(p+2);
  }
  bool save(const uint8_t *p) {
    if(!valid(p))return false;
    if(records[p[0]]&&!memcmp(records[p[0]],p,size))return true;
    if(next>=slots)return false;
    uint32_t buf[stride/4];
    memcpy(buf,p,size);
    buf[size/4]=crc(p);
    memcpy(buf+size/4+1,"BBM1",4);
    unsigned offset=(next++)*stride;
    auto dest=base+offset;
    for(unsigned i=0;i<stride;++i)if(dest[i]!=255)return false;
#ifdef PAGER_BOOK_SIM
    memcpy(memory+offset,buf,stride);
#else
    if(HAL_FLASH_Unlock()!=HAL_OK)return false;
    bool ok=true;
    for(unsigned i=0;i<stride/4 && ok;++i)
      ok=HAL_FLASH_Program(FLASH_TYPEPROGRAM_WORD,uintptr_t(dest)+i*4,buf[i])==HAL_OK;
    HAL_FLASH_Lock();
    if(FLASH->ACR&FLASH_ACR_DCEN){
      __HAL_FLASH_DATA_CACHE_DISABLE();
      __HAL_FLASH_DATA_CACHE_RESET();
      __HAL_FLASH_DATA_CACHE_ENABLE();
    }
    if(!ok)return false;
#endif
    if(memcmp(dest,buf,stride))return false;
    records[p[0]]=dest;
    return true;
  }
};
struct Transfer {
  uint8_t bytes[size]={};
  unsigned tx=0,n=0;
  uint32_t since=0;
  template<class Port> void accept(const char *s,uint32_t now,Store &store,const OfflineBook &book,Port &usb){
    unsigned len=strlen(s);
    if((len!=40&&len!=16)||strspn(s+4,"0123456789ABCDEF")!=len-4)return;
    unsigned id=Voice::pair(s+4),k=Voice::pair(s+6);
    if(k==0){tx=id;n=0;since=now;}
    if(id!=tx || now-since>2500)return;
    if(k==n&&n<35&&len==40){
      for(unsigned j=0;j<16;++j)bytes[k*16+j]=Voice::pair(s+8+2*j);
      ++n;
    } else if(k==255&&len==16){
      uint32_t want=0;
      for(int i=8;i<16;++i)want=want*16+Voice::hex(s[i]);
      bool ok=n==35&&crc(bytes)==want&&valid(bytes);
      if(ok && bytes[0]>64)
        ok=book.current && bytes[0]==64+book.current &&
           !memcmp(bytes+2+bytes[1]-4,book.tails[book.current-1],4);
      ok=ok&&store.save(bytes);
      char response[]="LP2K0000000000-";
      memcpy(response+4,s+4,2);memcpy(response+6,s+8,8);
      if(ok)response[14]='+';
      lastpager::emit(usb,response);
      memset(bytes,0,sizeof bytes);n=0;
    }
  }
};
}
}
