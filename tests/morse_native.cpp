#include "morse.h"
#include <cassert>
#include <cstdio>
#include <string>
using namespace pager;
struct Port{
  std::string in,out;
  int available(){return int(in.size());}
  char read(){auto c=in[0];in.erase(0,1);return c;}
  void print(const char *s){out+=s;}
  void print(unsigned x){out+=std::to_string(x);}
  void write(char c){out+=c;}
};
int main(){
  memset(notes::memory,255,sizeof notes::memory);
  notes::Store store;
  store.begin();
  OfflineBook book;
  assert(book.sync(2,1,"00010002"));
  Sms sms;
  Port port;
  Morse m;
  uint32_t t=0;
  auto tick=[&](unsigned dt,bool b=false,bool p=false){
    m.tick(t+=dt,b,p,true,book,store,sms,port);
  };
  auto blue=[&](){tick(50,true);tick(120);};
  auto dot=[&](){tick(200,false,true);tick(160);};
  auto dots=[&](){blue();dot();dot();tick(1110);assert(m.phase==Morse::Review);};
  dots();
  assert(!m.phone&&m.length==4&&m.picture);
  Interface panel;
  m.draw(panel,t);
  assert(!memcmp(panel.data+256,m.picture,512));
  assert(m.body[0]==0x62&&m.body[1]==0x11);
  m.shown=true;tick(25,true);tick(2100,true);tick(50);assert(!m.active()&&port.out.empty());
  uint8_t phone[560]={65,7,'0','0','0','0','0','0','1'};
  assert(store.save(phone));store.begin();
  assert(!store.number(1,"1111")&&store.number(1,"0001"));
  dots();tick(10,true);m.shown=true;tick(2100,true);tick(20);
  assert(!m.active()&&port.out.empty());
  dots();m.shown=true;tick(10,true);tick(1999,true);tick(20);
  assert(!m.active()&&port.out.empty());
  dots();m.shown=true;tick(10,true);book.cycle();tick(2100,true);
  assert(m.phase==Morse::Notice&&port.out.empty());tick(4000);book.cycle();
  dots();m.shown=true;tick(30001);assert(!m.active());
  blue();blue();
  assert(m.mode==Morse::Letters);
  for(int j=0;j<4;j++)dot();
  tick(840);dot();dot();tick(2500);
  assert(!strcmp(m.plain,"HI")&&m.length==2);blue();
  blue();blue();blue();dot();dot();tick(550);dot();dot();tick(2000);
  assert(m.phase==Morse::Review&&!strcmp(m.marks,".. .."));blue();
  dots();m.shown=true;tick(40,true);tick(2000,true);tick(2500,true);
  assert(port.out=="AT\r"&&m.phase==Morse::Sending);
  auto rx=[&](const char *in){port.in=in;sms.pump(port,t);};
  rx("OK\r\n");rx("OK\r\n");rx("> ");
  assert(port.out==std::string("AT\rAT+CMGF=0\rAT+CMGS=19\r0001000781000000F1000808621160F34F604E86")+char(26));
  rx("\r\n+CMGS: 2\r\nOK\r\n");tick(100);
  assert(sms.state==Sms::Accepted&&m.phase==Morse::Notice);
  auto log=port.out;
  tick(20000);assert(port.out==log);
  assert(!sms.submit(port,t,"+00-00001",phone,1));
  assert(sms.submit(port,t,"+0000001",phone,1));rx("OK\rOK\r> ");
  sms.pump(port,t+125001);assert(sms.state==Sms::Unknown);
  assert(sms.submit(port,t,"0000001",phone,1));rx("+CMS ERROR: 500\r");
  assert(sms.state==Sms::Failed);
  sms.probe(port,t);rx("OK\r+CPIN: READY\rOK\r+CEREG: 0,1\rOK\r");
  assert(sms.online&&sms.registered&&sms.ready);
  notes::memory[564]=0;store.begin();assert(!store.number(1,"0001"));
  puts("OK Morse gestures, unarmed/timeout/contact changes, HI, beats, PDU, errors, torn flash");
}
