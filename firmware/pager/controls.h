#pragma once
#include "scenes.h"
#include "gesture.h"
#include "status_hanzi.h"
#include "tiny_qr.h"
#include "link_wire.h"
#include "voice.h"

namespace pager {
enum Screen : uint8_t { Normal, Joining, WifiCode, PageCode, Person, NotReady, Disconnected, Empty, LanCode,
                        MicStart, Recording, Transcribing, Preview, Retry };
// The USB bridge only supplies short numeric LAN URLs with a fragment token.
// Disallow ambiguous hosts, credentials, redirects, query strings and extra paths.
inline bool localPage(const char *url) {
  if(strlen(url)>32 || strncmp(url,"http://",7))return false;
  const char *p=url+7;
  unsigned first=0;
  for(unsigned i=0;i<5;++i) {
    unsigned n=0;
    const char *start=p;
    while(*p>='0' && *p<='9') {
      n=n*10+unsigned(*p++-'0');
      if(n>(i==4?65535u:255u))return false;
    }
    if(start==p || (p-start>1 && *start=='0'))return false;
    if(i==0)first=n;
    if(i==1 && !(first==10 || (first==192 && n==168) ||
        (first==172 && n>=16 && n<=31)))return false;
    if(i<4 && *p++!=(i==3?':':'.'))return false;
    if(i==4 && !n)return false;
  }
  if(*p=='/')++p;
  if(*p++!='#')return false;
  const char *key=p;
  for(;*p;++p)if(!((*p>='A'&&*p<='Z')||(*p>='a'&&*p<='z')||
                       (*p>='0'&&*p<='9')||*p=='-'||*p=='_'))return false;
  return p-key>=4 && p-key<=10;
}
struct Controls {
  lastpager::Snapshot remote;
  Voice voice;
  char lan[33]={};
  Screen screen=Normal;
  Scene scene=SKY;
  bool manual=false,dirty=true,known=false,awaiting=false;
  uint32_t opened=0,since=0,seen=0;
  bool linked(uint32_t t) const {return known && t-seen<3800;}
  void enter(Screen page,uint32_t now) {
    if(screen>=MicStart && page!=Preview)voice.clear();
    if(screen==LanCode && page!=LanCode)memset(lan,0,sizeof lan);
    screen=page; opened=now; dirty=true;
    if(page==Normal)since=now;
  }
  bool pairing() const {return screen==Joining||screen==WifiCode||screen==PageCode||screen==LanCode;}
  bool capturing() const {return screen==MicStart || screen==Recording;}
  template<class Port> void voiceFrame(const char *s,uint32_t t,Port &usb) {
    if(!strcmp(s,"LP2VY")) {voice.enabled=true;voice.last=t;return;}
    unsigned len=strlen(s);
    if(!voice.ready(t)||len<7||Voice::pair(s+5)!=voice.id)return;
    if(screen==Transcribing && len==41 && s[4]=='I')voice.block(s+7);
    if(len!=7)return;
    if(s[4]=='H' && screen==MicStart)enter(Recording,opened);
    if(s[4]=='E' && screen>=MicStart && screen<=Transcribing)enter(Retry,t);
    if(s[4]=='F' && (screen==Transcribing || screen==Preview) && voice.full()) {
      if(screen!=Preview)enter(Preview,t);
      voice.send(usb,'K');
    }
  }
  template<class Port> void voiceTick(uint32_t t,Port &usb) {
    if(!voice.ready(t))voice.enabled=false;
    if(screen>=MicStart && screen<=Preview &&
         (!voice.enabled || (screen!=Preview && t-opened>=12000))) {
      if(capturing())voice.send(usb,'Z');
      enter(Retry,t);
    }
  }
  void receive(const char *line,uint32_t now) {
    if(!strncmp(line,"LP2L",4) || !strcmp(line,"LP2X")) {
      if(!pairing() || awaiting)return;
      if(line[3]=='X' || !strcmp(line+4,"0")) {enter(Normal,now);return;}
      if(!localPage(line+4))return;
      if(screen==LanCode && !strcmp(line+4,lan)) {opened=now;return;}
      strcpy(lan,line+4);
      enter(LanCode,now);
      return;
    }
    lastpager::Snapshot next;
    if(!next.decode(line))return;
    bool changed=known && (next.selected!=remote.selected || next.count!=remote.count);
    bool newCode=strcmp(next.key,remote.key)!=0;
    remote=next; known=true;seen=now;
    if (screen==NotReady || screen>=MicStart)return;
    if (awaiting || changed) {
      awaiting=false;
      enter(remote.count=='0'?Empty:Person,now);
    } else if (pairing() && screen!=LanCode) {
      if(remote.mode=='1' && (screen!=WifiCode||newCode))enter(WifiCode,now);
      if(remote.mode=='2' && screen!=PageCode)enter(PageCode,now);
      if(remote.mode=='0' && screen!=Joining)enter(Normal,now);
    }
  }
  template<class Port> void handle(Gesture g,uint32_t t,Port &port) {
    if(g==Gesture::None)return;
    awaiting=false;
    switch(g) {
      case Gesture::Single:
        if(screen==Normal) { scene=Scene((scene+1)%3); manual=true; }
        else if(pairing())lastpager::emit(port,"LP2X");
        enter(Normal,t);break;
      case Gesture::Double:
        enter(Joining,t);lastpager::emit(port,"LP2A");break;
      case Gesture::Triple: {
        if(!linked(t)) {enter(Disconnected,t);break;}
        if(remote.count=='0') {enter(Empty,t);break;}
        if(remote.count=='1') {enter(Person,t);break;}
        char msg[]="LP2N0";msg[4]=remote.selected;
        awaiting=true;enter(Joining,t);lastpager::emit(port,msg);break;
      }
      case Gesture::HoldStart:
        if(!voice.ready(t)) {enter(NotReady,t);break;}
        if(!++voice.id)++voice.id;
        enter(MicStart,t); voice.send(port,'A');break;
      case Gesture::HoldEnd:
        if(capturing()) {
          voice.send(port,'Z');
          enter(screen==Recording?Transcribing:Retry,t);
        } else if(screen==NotReady)opened=t;
        break;
      default: break;
    }
  }
  void tick(uint32_t t,bool held) {
    uint32_t age=t-opened;
    if (known && !linked(t)) {
      known=false; remote=lastpager::Snapshot();
      if(pairing()||screen==Person)enter(Disconnected,t);
      return;
    }
    if(screen==Normal) {
      if (!manual && t-since>=(scene==PULSE?6000u:7000u)) {
        scene=Scene((scene+1)%3);enter(Normal,t);
      }
    } else if((screen==Joining && age>=3000) || (screen==LanCode && age>=3800)) {
      awaiting=false;enter(Disconnected,t);
    } else if(screen>=MicStart && screen<Preview) {
      return;
    } else if(!pairing() && age>=(screen==Preview?26000u:3500u) && !held) {
      enter(Normal,t);
    }
  }
};
struct Interface : Canvas {
  void fill(int x,int y,int w,int h) {
    for(int j=0;j<h;++j)for(int i=0;i<w;++i)dot(x+i,y+j);
  }
  // Original 3x5 glyphs, one low three-bit row per hex digit.
  void text(int x, int y, const char *s, int k = 1) {
    static const uint32_t digits[] = {
      0x75557,0x26227,0x71747,0x71717,0x55711,0x74717,0x74757,0x71122,0x75757,0x75717
    };
    static const uint32_t alpha[] = {
      0x25755,0x65656,0x34443,0x65556,0x74647,0x74644,0x34553,0x55755,
      0x72227,0x11152,0x55655,0x44447,0x57755,0x57555,0x25552,0x65644,
      0x25573,0x65655,0x34216,0x72222,0x55557,0x55552,0x55775,0x55255,
      0x55222,0x71247
    };
    while (*s && x < 128) {
      char c = *s++;
      uint32_t bits = c >= '0' && c <= '9' ? digits[c-'0'] :
                      c >= 'A' && c <= 'Z' ? alpha[c-'A'] : c == '.' ? 2U : 0U;
      for (int j = 0; j < 5; ++j)
        for (int i = 0; i < 3; ++i)
          if (bits & (1UL << (18-4*j-i))) fill(x+i*k,y+j*k,k,k);
      x += 4*k;
    }
  }
  void phrase(int index,int y) {
    for(int g=0;g<5;++g)for(int j=0;j<16;++j)for(int x=0;x<16;++x)
      if(kStatus[index][g][j]&(0x8000u>>x))dot(24+16*g+x,y+j);
  }
  void drawPage(const Controls &ui,uint32_t t) {
    if(ui.screen==Normal){draw(ui.scene,t-ui.since);return;}
    if(ui.screen==Preview){memcpy(data,ui.voice.frame,1024);return;}
    memset(data,0,sizeof data);
    const auto &r=ui.remote;
    if(ui.screen==WifiCode || ui.screen==PageCode || ui.screen==LanCode) {
      const bool wifi=ui.screen==WifiCode;
      const bool lan=ui.screen==LanCode;
      TinyQR qr;
      char payload[33]="WIFI:T:WPA;S:";
      if(wifi) {strcat(payload,r.ssid);strcat(payload,";P:");strcat(payload,r.key);strcat(payload,";;");}
      if(!qr.encode(lan?ui.lan:wifi?payload:"http://10.1.1.1"))return;
      fill(0,0,66,64);
      for(int y=0;y<25;++y) for(int x=0;x<25;++x)
        if(qr.dark(x,y))for(int j=0;j<2;++j)for(int i=0;i<2;++i)dot(8+x*2+i,7+y*2+j,false);
      if(lan) {
        text(82,7,"SCAN",2);line(73,22,123,22);
        text(82,31,"SAME",2);text(82,47,"WIFI",2);
        return;
      }
      text(76,6,wifi?"1 WIFI":"2 OPEN",2);
      line(73,22,123,22);
      if(wifi) {text(83,30,r.ssid,2);text(73,50,r.key);}
      else {text(77,31,"WEB",2);text(78,50,"10.1.1.1");}
      return;
    }
    if(ui.screen==Recording) {
      fill(40,7,9,9);text(59,7,"REC",2);text(35,34,"SPEAK",3);
    } else if(ui.screen==Retry) {
      text(29,25,"TRY AGAIN",2);
    } else if(ui.screen==MicStart || ui.screen==Transcribing) {
      text(41,23,"WAIT",3);
    } else if(ui.screen==Person) {
      phrase(4,5);
      char pos[]={r.selected,' ',r.count,0};
      text(8,36,pos,2);line(17,46,21,35);
      text(51,29,r.tail,4);
      for(int i=0;i<3;++i)dot(41+i*3,47);
    } else if(ui.screen==NotReady) {
      phrase(0,10);phrase(1,37);
    } else if(ui.screen==Empty) {
      phrase(2,10);phrase(3,37);
    } else {
      text(52,12,"USB",2);
      text(32,39,ui.screen==Joining?"WAIT ...":"NO LINK",2);
    }
  }
};
}
