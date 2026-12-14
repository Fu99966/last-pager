#include "usb_names.h"
#include <cassert>
#include <cstdio>
#include <string>
using namespace lastpager;
struct Port {
  std::string data;
  void write(char c) {data+=c;}
  void print(const char *s) {data+=s;}
};
static std::string frame(const std::string &s) {
  Port p;
  emit(p,s.c_str());
  return p.data;
}

int main() {
  UsbReceiver r;
  Book b;
  Port port;
  bool ok=true, available=true;
  int commits=0;
  auto save=[&](const Book &next) {
    if (!ok || !next.valid()) return false;
    b=next; ++commits;
    emit(port,"LP2B");
    emit(port,"LP2S");
    return true;
  };
  auto rx=[&](const std::string &raw) {
    port.data.clear();
    for (char c:raw) if(r.feed(c)) usbNames(r.line,available,b,port,save);
    return port.data;
  };
  auto query=[&](const std::string &msg,const std::string &reply) {
    assert(rx(frame(msg))==frame(reply));
  };
  const std::string msg="LP2WE6989F.0000123";
  const std::string success=frame("LP2B")+frame("LP2S")+frame("LP2W+");
  query("LP2R1","LP2R0");
  auto broken=frame(msg);
  broken[6]='7';
  assert(rx(broken).empty());
  assert(rx(frame("LP2W41."+std::string(95,'1'))).empty());
  assert(rx(frame("LP2W41.0000123").insert(10,1,char(0))).empty());
  assert(rx(frame("LP2Q")).empty());
  assert(rx("noise@LP2W"+frame(msg))==success);
  assert(b.count==1 && b.current==1 && !strcmp(b.entries[0].name,"星"));
  query("LP2R1","LP2R10123E6989F");
  query("LP2T10123ABCD","LP2T10123ABCD0000123");
  query("LP2T20123ABCD","LP2T0");
  query("LP2T10124ABCD","LP2T0");
  query(msg,"LP2W-");
  for (const char *suffix:{"","0","9","11","1.","2"}) query(std::string("LP2R")+suffix,"LP2R0");
  for (const char *hex:{"","4","a1","G0","410042","00","C0AF","F09F","20","0A",
                        "E280AE","EDA080","F4908080","41414141414141"})
    query(std::string("LP2W")+hex+".0000000","LP2W-");
  for (const char *phone:{"","123","++0000000","0000000.","0000000x","1234567890123456"})
    query(std::string("LP2W41.")+phone,"LP2W-");
  query("LP2W410000000","LP2W-");
  query("LP2W"+std::string(50,'1')+".0000000","LP2W-");
  const std::string emoji="F09F8C99";
  std::string six;
  for(int i=0;i<6;++i)six+=emoji;
  const std::string full="LP2W"+six+".+000000000001234";
  available=false;
  query(full,"LP2W-");query("LP2R1","LP2R0");
  available=true;ok=false;
  query(full,"LP2W-");
  assert(commits==1 && b.count==1);
  ok=true;
  assert(rx(frame(full))==success);
  query("LP2R2","LP2R21234"+six);
  assert(b.current==1 && b.valid() && commits==2);
  for(int i=3;i<=8;++i) assert(rx(frame("LP2W41.000000"+std::to_string(i)))==success);
  query("LP2W41.0000009","LP2W-");
  query("LP2R8","LP2R8000841");
  assert(b.count==8 && commits==8);
  puts("OK: USB-only roster, CRC, UTF-8 and NUL rejection, masked read, full book and commit failure");
}
