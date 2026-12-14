#define PAGER_BOOK_SIM
#include "mirror.h"
#include <cassert>
#include <cstdio>
#include <string>

using namespace pager;

struct Port {
  std::string bytes;
  void write(char c) { bytes += c; }
  void print(const char *s) { bytes += s; }
  void expect(const char *body) {
    Port expected;
    lastpager::emit(expected,body);
    assert(bytes == expected.bytes);
    bytes.clear();
  }
};

// An instance lasts one boot. Only the simulated flash survives a restart.
struct Device {
  Mirror mirror;
  Controls ui;
  Port usb;
  Device() { mirror.book.begin(); }
  void roster(const char *prefix, uint32_t t) {
    std::string list = std::string("LP2B") + prefix;
    list.resize(38,'0');
    mirror.accept(ui,list.c_str(),t,usb);
  }
  void status(const char *s, uint32_t t) { mirror.accept(ui,s,t,usb); }
  void triple(uint32_t t) { mirror.action(ui,Gesture::Triple,t,usb); }
};

static void connected() {
  book_storage::image() = book_storage::Image();
  Device d;
  d.triple(1);
  assert(d.ui.screen == Empty && d.usb.bytes.empty());
  d.roster("110001",10);
  d.triple(20);
  assert(d.ui.screen == Person && d.ui.remote.selected == '1');
  assert(!d.mirror.book.pending && d.usb.bytes.empty());
  d.roster("2100010002",100);
  d.status("LP2S2100010",101);
  d.triple(200);
  d.usb.expect("LP2N1");
  assert(d.ui.awaiting && d.mirror.book.current == 1);
  d.roster("2200010002",201);
  d.status("LP2S2200020",202);
  assert(!d.ui.awaiting && d.ui.screen == Person && d.ui.remote.selected == '2');
  assert(d.mirror.saved && !d.mirror.book.pending && Device().mirror.book.current == 2);
}

static void reconnect() {
  book_storage::image() = book_storage::Image();
  Device d;
  d.roster("2100010002",10);
  d.status("LP2S2100010",11);
  assert(d.ui.linked(3810));
  d.ui.tick(3811,false);
  d.triple(3812);
  assert(!d.ui.known && d.ui.screen == Person && d.ui.remote.selected == '2');
  assert(!strcmp(d.ui.remote.tail,"0002") && d.usb.bytes.empty());
  assert(d.mirror.saved && d.mirror.book.pending);

  Device reboot;
  assert(reboot.mirror.book.current == 2 && reboot.mirror.book.pending);
  reboot.roster("2100010002",10);
  reboot.usb.expect("LP2C20002");
  // The previous selection may still be in flight. Never treat it as confirmation.
  reboot.status("LP2S2100010",11);
  reboot.roster("220001000X",12);
  assert(!reboot.ui.known && reboot.mirror.book.pending && reboot.usb.bytes.empty());
  reboot.roster("2200010002",13);
  reboot.status("LP2S2200020",14);
  assert(reboot.ui.linked(14) && reboot.ui.remote.selected == '2');
  assert(reboot.mirror.saved && !reboot.mirror.book.pending && reboot.usb.bytes.empty());
  Device confirmed;
  assert(confirmed.mirror.book.current == 2 && !confirmed.mirror.book.pending);
  confirmed.triple(10);
  assert(confirmed.ui.remote.selected == '1' && !strcmp(confirmed.ui.remote.tail,"0001"));
}

static void replacedRoster() {
  book_storage::image() = book_storage::Image();
  Device d;
  d.roster("2100010002",1);
  d.triple(2);
  assert(d.mirror.book.pending);
  // Even if the selected slot still matches, a changed peer roster wins.
  d.roster("2100030002",3);
  d.status("LP2S2100030",4);
  assert(d.usb.bytes.empty() && !d.mirror.book.pending);
  assert(d.ui.remote.selected == '1' && !strcmp(d.ui.remote.tail,"0003"));
  Device reboot;
  assert(!reboot.mirror.book.pending && reboot.mirror.book.current == 1);
  assert(!strcmp(reboot.mirror.book.tails[0],"0003"));
}

int main() {
  connected();
  reconnect();
  replacedRoster();
  puts("OK: online and offline selections, reboot, reconnect, stale and changed rosters");
}
