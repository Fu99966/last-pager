#define PAGER_BOOK_SIM
#include "mirror.h"
#include <cassert>
#include <cstdio>
#include <string>
using namespace pager;

struct Usb {
  std::string bytes;
  void write(char c) {bytes+=c;}
  void print(const char *s){bytes+=s;}
  void check(const char *cmd) {
    Usb ref;
    if(*cmd)lastpager::emit(ref,cmd);
    assert(ref.bytes==bytes); bytes.clear();
  }
};

int main() {
  Controls ui;
  Mirror mirror;
  Usb usb;
  lastpager::Receiver input;
  Interface oled;
  uint32_t t=0;
  auto tick=[&](unsigned ms){
    t+=ms;
    ui.voiceTick(t,usb);
    ui.tick(t,ui.capturing());
  };
  auto action=[&](Gesture g){mirror.action(ui,g,t,usb);};
  auto receive=[&](const std::string& msg,bool corrupt=false) {
    Usb host;
    lastpager::emit(host,msg.c_str());
    if(corrupt)host.bytes[5]^=1;
    bool seen=false;
    for(char c:host.bytes)if(input.feed(c)){
      seen=true; mirror.accept(ui,input.line,t,usb);
    }
    assert(seen!=corrupt);
  };
  auto block=[&](int i) {
    char row[16];snprintf(row,sizeof row,"LP2VI01%02X",i);
    return std::string(row)+std::string(32,lastpager::hexDigit(i));
  };
  action(Gesture::HoldStart);assert(ui.screen==NotReady);usb.check("");
  action(Gesture::HoldEnd);
  receive("LP2VY");
  action(Gesture::HoldStart);assert(ui.screen==MicStart);usb.check("LP2VA01");
  receive("LP2VH02");assert(ui.screen==MicStart);
  receive("LP2VH01");assert(ui.screen==Recording);
  receive("LP2S1100010");receive("LP2S2100010");assert(ui.screen==Recording);
  receive(block(6));assert(ui.voice.mask[0]==0);
  tick(600);action(Gesture::HoldEnd);usb.check("LP2VZ01");assert(ui.screen==Transcribing);
  for(int i=63;i>=0;--i) {
    receive(block(i),i==15);
    tick(8);
  }
  receive(block(0));receive(block(64));receive(block(15).replace(40,1,"G"));
  receive("LP2VF01");assert(ui.screen==Transcribing);usb.check("");
  receive(block(15));assert(ui.screen==Transcribing);
  receive("LP2VF02");assert(ui.screen==Transcribing);
  receive("LP2VF01");assert(ui.screen==Preview);usb.check("LP2VK01");
  receive("LP2VF01");usb.check("LP2VK01");
  oled.drawPage(ui,t);
  for(int i=0;i<1024;++i)assert(oled.data[i]==((i/16)%16)*17);
  for(int i=0;i<25;++i) {receive("LP2VY");tick(1000);assert(ui.screen==Preview);}
  tick(1000);assert(ui.screen==Normal);for(auto b:ui.voice.frame)assert(b==0);
  receive("LP2VY");action(Gesture::HoldStart);usb.check("LP2VA02");
  receive("LP2VH02");tick(3500);usb.check("LP2VZ02");assert(ui.screen==Retry);
  action(Gesture::HoldEnd);usb.check("");
  action(Gesture::HoldStart);assert(ui.screen==NotReady);usb.check("");action(Gesture::HoldEnd);
  receive("LP2VY");action(Gesture::HoldStart);usb.check("LP2VA03");
  receive("LP2VH03");action(Gesture::HoldEnd);usb.check("LP2VZ03");
  receive("LP2VE02");assert(ui.screen==Transcribing);
  receive("LP2VE03");assert(ui.screen==Retry);
  action(Gesture::HoldStart);usb.check("LP2VA04");receive("LP2VH04");
  for(int i=0;i<12;++i){receive("LP2VY");tick(1000);}
  usb.check("LP2VZ04");assert(ui.screen==Retry);action(Gesture::HoldEnd);usb.check("");
  action(Gesture::HoldStart);usb.check("LP2VA05");receive("LP2VH05");action(Gesture::HoldEnd);
  usb.check("LP2VZ05");action(Gesture::Single);assert(ui.screen==Normal);
  receive("LP2VF05");usb.check("");assert(ui.screen==Normal);
  ui.voice.id=255;action(Gesture::HoldStart);usb.check("LP2VA01");
  action(Gesture::HoldEnd);usb.check("LP2VZ01");assert(ui.screen==Retry);
  receive("LP2VH01");assert(ui.screen==Retry);
  puts("OK: voice heartbeat, hold/release, CRC, 64 chunks, retry, preview, cancellation and timeouts");
}
