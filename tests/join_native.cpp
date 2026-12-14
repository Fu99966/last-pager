#include "join_state.h"
#include <cassert>
#include <cstdio>

int main(){
  lastpager::JoinState join;
  assert(join.mode(false,false)=='0' && join.mode(true,false)=='1');
  join.associated();
  assert(join.mode(true,true)=='1');
  join.reset();
  join.address();
  assert(join.mode(true,true)=='1');
  join.associated();join.address();
  assert(join.mode(true,true)=='2');
  join.page();join.ready();join.address();
  assert(join.step==lastpager::JoinState::Ready && join.mode(true,true)=='2');
  assert(join.mode(false,true)=='0' && join.mode(true,false)=='1');
  join.reset();join.associated();assert(join.mode(true,true)=='1');
  join.page();assert(join.mode(true,true)=='2');
  join.reset();assert(join.mode(true,true)=='1');
  puts("OK: associate, DHCP, local page, detach and reconnect");
}
