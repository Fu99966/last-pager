#include "controls.h"
#include "book.h"
#include <cassert>
#include <cstdio>
#include <cstdlib>
#include <string>
using namespace pager;
using namespace lastpager;
struct Out {
  std::string data;
  void write(char c) {data+=c;}
  void print(const char *s){data+=s;}
  std::string read() {
    Receiver input;
    for(char v:data)if(input.feed(v)){data.clear();return input.line;}
    return "";
  }
};
int main(int argc,char **argv) {
  Book b;
  assert(b.valid() && !b.cycle(0));
  assert(!b.add("","1000000") && !b.add("七七七七七七七","1000000"));
  assert(!b.add("abc","xyz") && !b.add("a\nb","1000000"));
  assert(b.add("星","0000025") && b.current==1 && b.cycle(1) && b.current==1);
  assert(!b.add("月","0000025") && b.add("月","0000026") && b.current==1);
  assert(b.select(2) && b.current==2 && !b.select(0) && b.valid());
  assert(b.cycle(2) && b.current==1 && !b.cycle(2));
  for(int i=2;i<8;++i)assert(b.add("测试",std::to_string(1000000+i).c_str()));
  assert(!b.add("测试","1000080") && b.count==8 && b.valid());
  b.current=9; assert(!b.valid());

  Controls ui; Out p;
  ui.handle(Gesture::Single,10,p);assert(ui.scene==NOTE);
  ui.tick(10010,false);assert(ui.scene==NOTE);
  ui.handle(Gesture::Double,11000,p);assert(ui.screen==Joining && p.read()=="LP2A");
  ui.tick(14000,false);assert(ui.screen==Disconnected);
  ui.receive("LP2S0000000",14010);ui.handle(Gesture::Triple,14020,p);
  assert(ui.screen==Empty && p.data.empty());
  ui.receive("LP2S1100250",14021);ui.handle(Gesture::Triple,14030,p);
  assert(ui.screen==Person && p.data.empty());
  ui.receive("LP2S2100250",14041);ui.handle(Gesture::Triple,14050,p);
  assert(p.read()=="LP2N1");
  ui.receive("LP2S2200260",14061);
  assert(ui.screen==Person && ui.remote.selected=='2');
  ui.handle(Gesture::Double,14070,p);assert(p.read()=="LP2A");
  Snapshot s;char msg[26];
  assert(s.decode("LP2S2200261BB42ABCDEF1234"));
  s.encode(msg);
  emit(p,msg);p.data[6]^=1;assert(p.read().empty());
  p.data="boot noise @LP2Q*00\n@bad";emit(p,msg);
  std::string good=p.read();assert(good==msg);ui.receive(good.c_str(),14100);assert(ui.screen==WifiCode);
  Interface c;
  for(unsigned i=1;i<=7;++i) {
    if(i==1)assert(ui.screen==WifiCode);
    if(i==2){ui.receive("LP2S2200262",14105);assert(ui.screen==PageCode);}
    if(i==3){ui.receive("LP2S2100252",14106);assert(ui.screen==Person);}
    if(i==4){ui.handle(Gesture::HoldStart,14110,p);assert(ui.screen==NotReady && p.data.empty());}
    if(i==5){ui.handle(Gesture::HoldEnd,14130,p);assert(p.data.empty());ui.enter(Empty,14140);}
    if(i==6)ui.enter(Disconnected,14150);
    if(i==7)ui.enter(Joining,14160);
    c.drawPage(ui,14200);
    if(argc>1 && unsigned(atoi(argv[1]))==i)fwrite(c.data,1,1024,stdout);
  }
  assert(!s.decode("LP2S1200030") && !s.decode("LP2S2200261ABC"));
  ui.tick(19500,false);assert(ui.screen==Disconnected && !ui.known && !ui.remote.key[0]);
  if(argc==1)puts("PASS book, selection, single recipient, wire CRC, QR, preview gating, disconnect");
}
