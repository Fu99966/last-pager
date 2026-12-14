#include "../firmware/pager/gesture.h"
#include "../firmware/guardian/pressure.h"
#include <cassert>
#include <cstdio>
#include <vector>

using G = pager::Gesture;
using pager::Gestures;

static void boundaries(uint32_t base) {
  Gestures a;
  auto step = [&](uint32_t t, bool d, G want = G::None) {
    assert(a.tick(base + t, d) == want);
  };
  step(0, true);
  step(799, true);
  step(800, true, G::HoldStart);
  step(1600, true);
  step(1601, false, G::HoldEnd);
  step(2000, false);
  step(2100, true);
  step(2899, false);
  step(3258, false);
  step(3259, true, G::Single); // Exactly 360 ms starts the next group.
  step(3360, false);
  step(3719, true);            // 359 ms stays in this group.
  step(3900, false);
  step(4259, false);
  step(4260, false, G::Double);
  step(4400, true);
  step(5200, false);           // No held sample at threshold, never record.
  step(5700, false);
}

// Exercise the production ADC filter, including its initial 2 s calibration.
struct PadTrace {
  Pressure pad;
  Gestures gestures;
  std::vector<G> events;
  uint32_t now = UINT32_MAX - 2450;

  void run(int ms, bool down) {
    for (int t=0; t<ms; t+=10, now+=10) {
      pad.sample(down ? 3810 : now%6);
      G event = gestures.tick(now, pad.ready && pad.held);
      if (event != G::None) events.push_back(event);
    }
  }
};

int main() {
  boundaries(0);
  boundaries(UINT32_MAX - 230);
  boundaries(UINT32_MAX - 3000);
  for (unsigned count=0; count<=6; ++count) {
    PadTrace p;
    p.run(2100, false);
    assert(p.pad.ready);
    p.run(20, true); // A spurious pressure spike.
    p.run(400, false);
    for (unsigned i=0; i<count; ++i) {
      p.run(170, true);
      p.run(170, false);
      assert(p.events.empty());
    }
    p.run(1000, false);
    if (count >= 1 && count <= 3) {
      const G results[] = {G::None,G::Single,G::Double,G::Triple};
      assert(p.events.size()==1 && p.events.front()==results[count]);
    } else {
      assert(p.events.empty());
    }
    // The first gesture following a cancelled group must work normally.
    p.events.clear();
    p.run(2000, true);
    assert(p.events.size()==1 && p.events.front()==G::HoldStart);
    p.run(1200, false);
    assert(p.events.size()==2 && p.events.back()==G::HoldEnd);
  }
  for (int taps=1; taps<=4; ++taps) {
    PadTrace p;
    p.run(2100, false);
    for (int i=0;i<taps;++i) {
      p.run(160, true);
      p.run(180, false);
    }
    p.run(1900, true);
    p.run(1200, false);
    assert(p.events.empty());
  }
  puts("OK: click groups, holds, cancellation, rollover, ADC traces");
}
