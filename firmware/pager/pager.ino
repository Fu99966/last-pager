// Last Pager: no external server. USB emits only non-sensitive diagnostics.
#include <Arduino.h>
#include "controls.h"
#include "mirror.h"
#include "panel.h"
#include "pressure.h"
#include "morse.h"
#if !defined(STM32F413xx)
#error Select NUCLEO-F413ZH
#endif
static_assert(A1==PC0, "Unexpected pad or UART pins");
pager::Mirror mirror; // ST-LINK USB only. No dedicated wiring to XIAO.
lastpager::Receiver peerInput;
pager::Interface screen;
pager::Controls ui;
pager::Gestures keys;
PagerPanel oled;
Pressure pad;
static_assert(USER_BTN==PC13 && D0==PG9 && D1==PG14,"Unexpected USER or modem pins");
HardwareSerial cell(PG9,PG14);
pager::BlueButton blue;
pager::Morse morse;
pager::Sms sms;
pager::notes::Store notes;
pager::notes::Transfer transfer;
bool waitRelease=false;
uint32_t setupUntil=0,probeAt=0;
bool setupOpen=false,probed=false,reported=false;
pager::Gesture pending;
uint32_t sampleAt,renderAt,lastFull,lastQuery,frameId,lost;
bool connected;
uint8_t previousPage=255;

void samplePad() {
  uint32_t now=millis();
  if(now-sampleAt>=10) {
    sampleAt=now;
    pad.sample(analogRead(PC0));
    if(morse.active()||waitRelease){
      if(!pad.held&&!morse.active())waitRelease=false;
      keys=pager::Gestures();pending=pager::Gesture::None;return;
    }
    const auto g=keys.tick(now,pad.ready && pad.held);
    if(g!=pager::Gesture::None)pending=g;
  }
}
// Drain the UART between 32-byte OLED spans as well as in the idle loop.
void service() {
  samplePad();
  uint32_t now=millis();
  sms.pump(cell,now);
  if(setupOpen&&int32_t(now-setupUntil)>=0)setupOpen=false;
  for(int i=0;i<64 && Serial.available();++i) {
    if(!peerInput.feed(char(Serial.read())))continue;
    const char *line=peerInput.line;
    if(!strncmp(line,"LP2M",4)){
      if(setupOpen&&!morse.active()&&connected)transfer.accept(line,now,notes,mirror.book,Serial);
    }else{
      if(!strcmp(line,"LP2L0"))setupOpen=false;
      mirror.accept(ui,line,now,Serial);
      if(ui.screen==pager::LanCode&&!strncmp(line,"LP2Lhttp",8)&&!setupOpen){
        setupOpen=true;setupUntil=now+180000;
      }
    }
  }
}
void setup() {
  pinMode(PC0,INPUT_ANALOG);
  pinMode(USER_BTN,INPUT_PULLDOWN);
  cell.begin(115200);
  notes.begin();
  analogReadResolution(12);
  oled.begin();
  Serial.begin(115200);
  mirror.book.begin();
  renderAt=millis()+100;
}
void loop() {
  service();
  uint32_t now=millis();
  ui.voiceTick(now,Serial);
  if(!probed && now-probeAt>=(probeAt?30000u:2200u) && !sms.busy()){
    sms.probe(cell,now);probed=true;probeAt=now;
  }
  if(probed && !reported && !sms.busy()){
    Serial.print("MODEM ");Serial.print(sms.online);Serial.print(sms.ready);Serial.print(sms.registered);
    Serial.print(" B1 ");Serial.println(digitalRead(USER_BTN));
    reported=true;
    if(!(sms.online&&sms.ready&&sms.registered)){
      reported=false;probed=false;probeAt=now;
    }
  }
  if(connected && now-lastQuery>=950) {
    lastQuery=now;
    lastpager::emit(Serial,"LP2Q");
  }
  if(!connected) {
    pending=pager::Gesture::None;
    if(int32_t(now-renderAt)<0)return;
    if(!oled.connect()) {
      ++lost;renderAt=now+1100;
      Serial.println("LP2 OFFLINE");return;
    }
    connected=true;
    ui.enter(pager::Normal,now);
    previousPage=255;
  }
  auto before=morse.phase;
  morse.tick(now,blue.tick(now,digitalRead(USER_BTN)),pad.held,
    pad.ready && (ui.screen==pager::Normal||ui.screen==pager::Person) && !ui.awaiting,
    mirror.book,notes,sms,cell);
  if(morse.active()||before!=pager::Morse::Off){
    pending=pager::Gesture::None;keys=pager::Gestures();
    if(before==pager::Morse::Off){
      if(setupOpen)lastpager::emit(Serial,"LP2X");
      setupOpen=false;
    }
    if(!morse.active()){waitRelease=true;ui.enter(pager::Normal,now);}
  }
  if(pending!=pager::Gesture::None) {
    if(pending==pager::Gesture::Single&&ui.pairing())setupOpen=false;
    mirror.action(ui,pending,now,Serial);
    Serial.print("KEY ");Serial.println(int(pending));
    pending=pager::Gesture::None;
  }
  ui.tick(now,pad.ready && pad.held);
  uint8_t page=ui.screen==pager::Normal ? uint8_t(ui.scene) : uint8_t(2+ui.screen);
  if(morse.active())page=30+uint8_t(morse.phase);
  bool change=ui.dirty || page!=previousPage;
  if(!change && int32_t(now-renderAt)<0)return;
  bool full=change || now-lastFull>=950;
  if(morse.active())morse.draw(screen,now);
  else screen.drawPage(ui,now);
  ui.dirty=false;
  if(!oled.write(screen.data,full,service)) {
    if(ui.capturing())ui.voice.send(Serial,'Z');
    ui.enter(pager::Normal,now);
    morse=pager::Morse();waitRelease=true;setupOpen=false;
    connected=false;renderAt=now+500;++lost;
    Serial.println("LP2 NACK");return;
  }
  if(morse.phase==pager::Morse::Review)morse.shown=true;
  renderAt=now+(morse.active()?50:ui.screen==pager::Normal && ui.scene!=pager::NOTE?55:500);
  if(full)lastFull=now;
  previousPage=page;
  // The firmware never echoes Wi-Fi credentials or contact data in diagnostics.
  if(full) {
    Serial.print("LP2 3C ");Serial.print(++frameId);Serial.print(' ');
    Serial.print(page);Serial.print(' ');Serial.print(ui.linked(now)?1:0);
    Serial.print(' ');Serial.println(lost);
  }
}
