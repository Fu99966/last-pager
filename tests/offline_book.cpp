#define PAGER_BOOK_SIM
#include "../firmware/pager/offline_book.h"
#include <cassert>
#include <cstdio>

namespace storage = pager::book_storage;
using pager::OfflineBook;
static auto &flash = storage::image();
static const char *roster = "00010203040506070809101112131415*extra";
static unsigned used() {
  unsigned n=0;
  for (auto word:flash.data) if(word!=UINT32_MAX) ++n;
  return n;
}
static OfflineBook boot() {
  OfflineBook b;
  b.begin();
  return b;
}
static void check(const OfflineBook &b, uint8_t count, uint8_t current, bool pending,
                  const char *digits=roster) {
  assert(b.count==count && b.current==current && b.pending==pending);
  for (int i=0;i<8;++i) {
    assert(!b.tails[i][4]);
    if (i<count) assert(!memcmp(b.tails[i],digits+i*4,4));
    else assert(b.tails[i][0]==0);
  }
}
static void interrupt() {
  flash = storage::Image();
  auto b=boot();
  assert(b.sync(2,1,roster) && b.cycle());
  auto before=flash;
  for (int cut=0;cut<=9;++cut) {
    flash=before;
    flash.writesLeft=cut;
    auto live=boot();
    bool complete=live.sync(8,6,roster);
    assert(complete==(cut==9));
    check(live,8,6,false);
    if (!complete) {
      check(boot(),2,2,true);
      // Even a partly programmed word cannot make a torn group authoritative.
      flash.data[4+cut]=0xffff1234u;
      check(boot(),2,2,true);
      auto resumed=boot();
      flash.writesLeft=-1;
      assert(resumed.sync(8,6,roster));
      assert(flash.data[4+cut]==0xffff1234u);
    }
    check(boot(),8,6,false);
  }
  flash=before;
  flash.writesLeft=0;
  auto pending=boot();
  assert(!pending.sync(2,2,roster)); // cut before the acknowledgement
  check(boot(),2,2,true);
  flash=before;
  auto delta=boot();
  assert(delta.cycle());
  check(boot(),2,1,true);
  const auto commit=flash.data[4];
  for(int bit=0;bit<32;++bit) {
    flash.data[4]=commit^(1u<<bit);
    check(boot(),2,2,true);
  }
  flash=before;
  auto full=boot();
  assert(full.sync(8,2,roster));
  auto intact=flash;
  for (int i=4;i<13;++i) for (int bit=0;bit<32;++bit) {
    flash=intact;
    flash.data[i]^=1u<<bit;
    check(boot(),2,2,true);
  }
}
int main() {
  static_assert(storage::base==0x08007000u && storage::words==1024,"wrong journal");
  auto b=boot();
  check(b,0,0,false);
  assert(!b.cycle());
  assert(b.sync(0,0,nullptr));
  assert(!b.sync(0,1,nullptr) && !b.sync(9,1,roster) && !b.sync(2,0,roster));
  assert(!b.sync(2,3,roster) && !b.sync(1,1,"abc") && !b.sync(1,1,nullptr));
  assert(!b.sync(2,1,"10001") && !used());
  const char exactly[4]={'0','0','0','1'};
  assert(b.sync(1,1,exactly) && b.cycle() && b.sync(1,1,roster));
  assert(used()==2);
  check(boot(),1,1,false);
  assert(!b.sync(2,2,"987611?1"));
  check(b,1,1,false);
  assert(b.sync(8,8,roster) && b.cycle());
  check(boot(),8,1,true);
  assert(b.sync(8,1,roster));
  check(boot(),8,1,false);
  assert(b.sync(2,2,"34567890"));
  check(boot(),2,2,false,"34567890");
  assert(b.sync(0,0,nullptr));
  check(boot(),0,0,false);
  interrupt();
  flash=storage::Image();
  auto large=boot();
  assert(large.sync(8,1,roster));
  for(unsigned i=0;i<507;++i) {
    assert(large.cycle());
    uint8_t sel=(i+1)%8+1;
    check(boot(),8,sel,true);
    assert(large.sync(8,sel,roster));
    check(boot(),8,sel,false);
    assert(large.sync(8,sel,roster));
    assert(used()==9+2*(i+1));
  }
  assert(used()==1023 && large.cycle());
  check(boot(),8,5,true);
  assert(used()==1024 && !large.cycle());
  check(large,8,6,true);
  check(boot(),8,5,true);
  assert(!large.sync(8,6,roster) && !large.sync(8,6,roster));
  check(boot(),8,5,true);
  assert(!storage::program(0,1) && !storage::program(1024,1));
  puts("OK: mirror, restart, interrupted commits, bit flips, 507 round trips, full log");
}
