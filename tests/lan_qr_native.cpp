#define PAGER_BOOK_SIM
#include "mirror.h"
#include <cassert>
#include <cstdio>
#include <string>
using namespace pager;
struct Port {
  std::string data;
  void write(char c) {data+=c;}
  void print(const char *s){data+=s;}
  void expect(const char *msg) {
    Port other;lastpager::emit(other,msg);
    assert(other.data==data);data.clear();
  }
};
int main(int argc,char **) {
  const char *url="http://192.168.1.123:8764#Ax_f-23";
  // This host has 13 characters. Shorten it by one to fit QR v2-L.
  assert(!localPage(url));
  url="http://192.168.1.12:8764#Ax_f-23";
  std::string msg=std::string("LP2L")+url;
  assert(strlen(url)==32 && localPage(url));
  assert(localPage("http://172.31.2.1:8764/#VWXY"));
  assert(localPage("http://10.0.0.3:65535#1234567890"));
  const char *bad[]={"","http://","http://10.1.1.1:","https://10.0.0.1:1#test",
    "http://10.1.1.1:65536#tEst","http://10.1.1.1:0#test","http://8.8.8.8:80#test",
    "http://172.32.2.1:80#test","http://172.15.2.1:80#test","http://192.169.2.1:80#test",
    "http://10.1.1.1:80#abc","http://10.1.1.1:80#abcdefghijkl","http://10.1.1.1:80#abc?",
    "http://010.1.1.1:80#abcd","http://10.2.256.1:80#test","http://10.1..1:80#test",
    "http://10.2.3.4:80/user#test","http://10.2.3.4:80?a#test","http://10.2.3.4:80#t@st"};
  for(const auto *s:bad)assert(!localPage(s));
  Controls ui;Mirror mirror;Port p;
  auto rx=[&](const char *line,uint32_t now) {
    Port peer;lastpager::emit(peer,line);
    lastpager::Receiver input;bool seen=false;
    for(char c:peer.data)if(input.feed(c)) {seen=true;mirror.accept(ui,input.line,now,p);}
    assert(seen);
  };
  rx(msg.c_str(),10);assert(ui.screen==Normal && !ui.lan[0]);
  rx("LP2S0000000",20);
  ui.handle(Gesture::Double,30,p);p.expect("LP2A");
  rx("LP2Lhttp://8.8.8.8:80#test",40);assert(ui.screen==Joining);
  rx(msg.c_str(),50);assert(ui.screen==LanCode && !strcmp(ui.lan,url));
  Interface oled;oled.drawPage(ui,55);
  if(argc>1)assert(fwrite(oled.data,1,1024,stdout)==1024);
  ui.dirty=false;
  for(unsigned n=1;n<=6;++n){
    rx("LP2S0000000",n*1000);rx(msg.c_str(),n*1000+5);
    ui.tick(n*1000+10,false);assert(!ui.dirty && ui.screen==LanCode);
  }
  ui.handle(Gesture::Single,6100,p);p.expect("LP2X");
  assert(ui.screen==Normal && !ui.lan[0]);
  rx(msg.c_str(),6110);assert(ui.screen==Normal);
  ui.handle(Gesture::Double,6200,p);p.expect("LP2A");
  rx(msg.c_str(),6240);rx("LP2L0",6300);assert(ui.screen==Normal && !ui.lan[0]);
  ui.handle(Gesture::Double,6400,p);p.expect("LP2A");
  rx(msg.c_str(),6450);rx("LP2S2100010",6500);
  assert(ui.screen==Person && !ui.lan[0]);
  ui.handle(Gesture::Triple,6550,p);p.expect("LP2N1");
  rx(msg.c_str(),6600);assert(ui.screen==Joining && ui.awaiting);
  rx("LP2S2200020",6650);assert(ui.screen==Person);
  ui.handle(Gesture::Double,6700,p);p.expect("LP2A");
  rx(msg.c_str(),6710);rx("LP2S2200020",10000);
  ui.tick(10510,false);assert(ui.screen==Disconnected && !ui.lan[0]);
  ui.handle(Gesture::Double,10600,p);p.expect("LP2A");
  mirror.book.pending=true;rx(msg.c_str(),10610);assert(ui.screen==LanCode);
  rx("LP2X",10620);assert(ui.screen==Normal && !ui.lan[0]);
  if(argc==1)puts("OK: LAN QR gating, validation, refresh, cancellation, timeout and selection");
}
