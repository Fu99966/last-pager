#pragma once
#include <stdint.h>

namespace lastpager {
// One client per hotspot. Association alone does not guarantee a usable address.
struct JoinState {
  enum Step : uint8_t { Waiting, Associated, Addressed, Page, Ready };
  Step step = Waiting;
  void reset() {step=Waiting;}
  void associated() {step=Associated;}
  void address() {if(step==Associated)step=Addressed;}
  void page() {if(step<Page)step=Page;}
  void ready() {step=Ready;}
  char mode(bool active, bool station) const {
    return !active ? '0' : station && step>=Addressed ? '2' : '1';
  }
};
}
