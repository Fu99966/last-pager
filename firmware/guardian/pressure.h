#pragma once
#include <stdint.h>

// Fixed 10 ms sample period. No scale or force is inferred from ADC counts.
struct Pressure {
  uint16_t raw=0, base=0;
  bool ready=false, held=false;
  void sample(uint16_t value) {
    readings[index] = value;
    index = (index+1)%5;
    if (count<5 && ++count<5) return;
    uint16_t v[5];
    for(int i=0;i<5;i++){
      int j=i;
      for (;j>0 && v[j-1]>readings[i];j--) v[j]=v[j-1];
      v[j]=readings[i];
    }
    raw = v[2];
    if (!ready) {
      if(raw>1200 || (n && (raw>low+240 || raw+240<high))){
        n=0; sum=0; low=4095; high=0;
        return;
      }
      if(raw<low)low=raw;
      if(raw>high)high=raw;
      sum+=raw;
      if(++n==200){
        base=sum/200;
        ready=true;
        smooth=base;
      }
      return;
    }
    smooth=(smooth*2+raw+1)/3;
    uint16_t threshold=base+(4095-base)*(held?15:30)/100;
    if((smooth>=threshold)==held) consecutive=0;
    else if(++consecutive>=7){held=!held;consecutive=0;}
  }
 private:
  uint16_t readings[5]={},low=4095,high=0,smooth=0;
  uint8_t index=0, count=0, n=0, consecutive=0;
  uint32_t sum=0;
};

// Offline only. A press starts the exercise; another requires a fresh release.
struct Practice {
  uint8_t mode=0;
  uint32_t left=0,progress=0;
  void tick(uint32_t now,bool ready,bool press){
    if (!ready) {mode=0;lastPress=true;return;}
    if (mode>=6 && now-result>=1800) mode=0;
    if (!mode && press && !lastPress) {
      mode=5; start=last=now; progress=0;
    }
    if (mode==5) {
      const uint32_t elapsed=now-start;
      left=elapsed>=12000?0:12000-elapsed;
      if (press && lastPress && elapsed<=12000) progress+=now-last;
      if (progress>=2000 || !left) {
        mode=progress>=2000?6:7;
        result=now;
      }
    }
    lastPress=press;
    last=now;
  }
 private:
  bool lastPress=true;
  uint32_t start=0,last=0,result=0;
};
