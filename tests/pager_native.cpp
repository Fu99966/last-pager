#include "../firmware/pager/scenes.h"
#include <cassert>
#include <cstdio>
#include <cstdlib>
#include <set>
using namespace pager;
static_assert(sizeof(Canvas)==1024,"page size");
static bool lit(const Canvas &c, int x, int y) {
  return (c.data[x+128*(y>>3)]>>(y&7))&1;
}
static unsigned area(const Canvas &c,int top,int bottom) {
  unsigned n=0;
  for(int y=top;y<bottom;++y) for(int x=0;x<128;++x) n+=lit(c,x,y);
  return n;
}
int main(int argc,char **argv) {
  Canvas c;
  if (argc==3) { // Emit the exact page buffer for inspection.
    c.draw(Scene(atoi(argv[1])),unsigned(atoi(argv[2])));
    return fwrite(c.data, 1, sizeof c.data, stdout)==1024?0:1;
  }
  if (argc==2) { // Feed serial captures via stdin, separate full frames from deltas.
    unsigned n=0, id,s,t,hash,full,lost;
    while (scanf(" LP1 3C %u %u %u %x %u %u",&id,&s,&t,&hash,&full,&lost)==6) {
      assert(s<=PULSE && lost==0);
      c.draw(Scene(s),t);
      assert(hash==c.signature());
      ++n;
    }
    assert(n>0 && feof(stdin));
    printf("Matched %u hardware frame signatures\n",n);
    return 0;
  }
  Show show;
  for (uint32_t t=0;t<=60000;++t) {
    show.tick(t,false);
    assert(show.scene==(t%20000<7000 ? SKY : t%20000<14000 ? NOTE : PULSE));
  }
  show.since=0xffffff00;
  show.tick(80,true); assert(show.scene==NOTE);
  show.tick(2000,true); assert(show.scene==NOTE);
  show.tick(2400,false); show.tick(2450,true); assert(show.scene==PULSE);
  c.draw(NOTE,0);
  unsigned fixed=c.signature();
  for (int r=0;r<2;++r) for(int g=0;g<7;++g) {
    int pixels=0;
    for (int y=0;y<16;++y) for(int x=0;x<16;++x) {
      bool on=lit(c,8+g*16+x,24+21*r+y);
      assert(on==bool(kMessage[r][g][y]&(0x8000u>>x)));
      pixels+=on;
    }
    assert(pixels>=15);
  }
  std::set<unsigned> skies,hearts;
  for (int t=0;t<7000;t+=55) {
    c.draw(SKY,t); assert(area(c,0,36)>100); skies.insert(c.signature());
    c.draw(NOTE,t); assert(fixed==c.signature());
    c.draw(PULSE,t); assert(area(c,41,64)>125); hearts.insert(c.signature());
  }
  assert(skies.size()>30 && hearts.size()>30);
  c.draw(PULSE,140); auto peak=area(c,0,40);
  c.draw(PULSE,450); auto next=area(c,0,40);
  c.draw(PULSE,800); auto rest=area(c,0,40);
  assert(peak>next && next>rest);
  printf("OK sky=%zu note=14 pulse=%zu area=%u,%u,%u\n",skies.size(),hearts.size(),peak,next,rest);
}
