// XIAO ESP32-S3. No internet uplink, microphone or cloud service.
#include <Arduino.h>
#include <WiFi.h>
#include <DNSServer.h>
#include <WebServer.h>
#include <Preferences.h>
#include <esp_random.h>
#include "ui.h"
#include "book.h"
#include "link_wire.h"
#include "join_state.h"
#include "usb_names.h"
#include <freertos/FreeRTOS.h>
#include <freertos/queue.h>

using namespace lastpager;

Preferences store;
Book book;
UsbReceiver input;
WebServer web(80);
DNSServer dns;
const IPAddress address(10,1,1,1);
Snapshot state;
JoinState joinState;
QueueHandle_t wifiSteps;
String csrf;
uint32_t peerAt=0, openedAt=0, announcedAt=0;
bool heard=false, active=false, storageOK=false;
bool linked() { return heard && millis()-peerAt<4500; }

void announce() {
  state.count='0'+book.count;
  state.selected='0'+book.current;
  memcpy(state.tail,book.tail(book.current),5);
  state.mode=joinState.mode(active,active && WiFi.softAPgetStationNum()>0);
  char msg[26];
  state.encode(msg);
  // Release only the masked book to a connected USB bridge.
  if (linked() && storageOK) {
    char list[39]="LP2B";
    list[4]=state.count; list[5]=state.selected;
    for (int i=0;i<8;++i) memcpy(list+6+i*4,book.tail(i+1),4);
    emit(Serial,list);
    emit(Serial,msg);
  }
  announcedAt=millis();
}
// Callbacks run on the network task. Only the Arduino loop writes USB frames.
// Queue only the phase or the numeric disconnect reason, never a client ID.
void wifiStep(WiFiEvent_t event, WiFiEventInfo_t info) {
  int step;
  switch(event) {
    case ARDUINO_EVENT_WIFI_AP_STACONNECTED: step=-1;break;
    case ARDUINO_EVENT_WIFI_AP_STAIPASSIGNED: step=-2;break;
    case ARDUINO_EVENT_WIFI_AP_STADISCONNECTED: step=info.wifi_ap_stadisconnected.reason;break;
    default:return;
  }
  if(wifiSteps)xQueueSend(wifiSteps,&step,0);
}
void processSteps() {
  int step;
  while(wifiSteps && xQueueReceive(wifiSteps,&step,0)==pdTRUE) {
    if(!active)continue;
    if(step==-1) {joinState.associated();emit(Serial,"LP2DA");}
    else if(step==-2) {joinState.address();emit(Serial,"LP2DI");}
    else {
      joinState.reset();
      char msg[12];
      snprintf(msg,sizeof(msg),"LP2DF%u",unsigned(step));
      emit(Serial,msg);
    }
    announce();
  }
}
bool commitBook(const Book &next) {
  if (!storageOK || !next.valid() ||
      store.putBytes("people",&next,sizeof(next))!=sizeof(next))return false;
  book=next;
  announce();
  return true;
}
void stopPairing() {
  active=false;
  joinState.reset();
  web.stop(); dns.stop();
  WiFi.softAPdisconnect(true); WiFi.mode(WIFI_OFF);
  memset(state.key,0,sizeof state.key);
  csrf="";
  announce();
}
void startPairing() {
  if(active) {openedAt=millis();announce();return;}
  joinState.reset();
  if(!wifiSteps || !WiFi.mode(WIFI_AP)){emit(Serial,"LP2DE");return;}
  strcpy(state.ssid,"BB00");
  uint32_t salt=esp_random();
  state.ssid[2]=hexDigit(salt>>4);
  state.ssid[3]=hexDigit(salt);
  const char *alphabet="ABCDEFGHJKLMNPQRSTUVWXYZ23456789";
  for(unsigned i=0;i<10;++i)state.key[i]=alphabet[esp_random()&31];
  state.key[10]=0;
  csrf="";
  for(int i=0;i<32;++i) csrf+=hexDigit(esp_random());
  if (!WiFi.softAPConfig(address,address,IPAddress(255,255,255,0),IPAddress(10,1,1,2),address) ||
      !WiFi.softAP(state.ssid,state.key,6,0,1,false,WIFI_AUTH_WPA2_PSK,WIFI_CIPHER_TYPE_CCMP) ||
      !WiFi.softAPbandwidth(WIFI_BW_HT20) || WiFi.softAPIP()!=address) {
    emit(Serial,"LP2DE");
    stopPairing();return;
  }
  dns.start(53,"*",address);
  web.begin();
  openedAt=millis(); active=true;
  announce();
}
String escapedName(const char *s) {
  String r;
  while(*s) { if(*s=='"' || *s=='\\') r+='\\'; r+=*s++; }
  return r;
}
void json(int status,const String &body) {
  web.sendHeader("Cache-Control","no-store");
  web.sendHeader("X-Content-Type-Options","nosniff");
  web.send(status,"application/json;charset=utf-8",body);
}
void errorPage(int status,const char *why) {
  json(status,String("{\"error\":\"")+why+"\"}");
}
bool permitted(bool mutation) {
  String host=web.hostHeader();
  if (host!="10.1.1.1" && host!="10.1.1.1:80") {errorPage(400,"请打开设备地址");return false;}
  if (!active || !csrf.length() || (mutation && web.arg("token")!=csrf)) {
    errorPage(403,"连接已过期，请双击重新扫码"); return false;
  }
  if(!storageOK) {errorPage(503,"联系人存储异常");return false;}
  if(mutation && !linked()) {errorPage(409,"小屏连接中断，未保存");return false;}
  return true;
}
void showState() {
  if(!permitted(false))return;
  if(joinState.step!=JoinState::Ready) {
    joinState.ready();
    emit(Serial,"LP2DP");
    announce();
  }
  String out="{\"contacts\":[";
  for(int i=0;i<book.count;++i) {
    if(i)out+=',';
    out+="{\"id\":";out+=String(i+1);
    out+=",\"name\":\"";out+=escapedName(book.entries[i].name);
    out+="\",\"tail\":\"";out+=book.tail(i+1);out+="\"}";
  }
  out+="],\"current\":"; out+=String(book.current);
  out+=",\"token\":\"";out+=csrf;out+="\",\"linked\":";
  out+=(linked()?"true":"false");out+='}';
  json(200,out);
}
void addPerson() {
  if(!permitted(true))return;
  String name=web.arg("name"), phone=web.arg("phone");
  Book next=book;
  if (name.length()!=strlen(name.c_str()) || phone.length()!=strlen(phone.c_str()) ||
      !next.add(name.c_str(),phone.c_str())) {
    errorPage(400,"请检查称呼、号码、重复项和人数上限");return;
  }
  if(!commitBook(next)){errorPage(503,"保存失败，请重试");return;}
  showState();
}
void choosePerson() {
  if(!permitted(true))return;
  String id=web.arg("id");
  Book next=book;
  if(id.length()!=1 || !next.select(id[0]-'0')) {errorPage(400,"联系人不存在");return;}
  if(next.current!=book.current && !commitBook(next)){errorPage(503,"未能切换");return;}
  showState();
}
void portal() {
  if (web.uri()!="/" || (web.hostHeader()!="10.1.1.1" && web.hostHeader()!="10.1.1.1:80")) {
    web.sendHeader("Location","http://10.1.1.1/"); web.send(302,"text/plain","");return;
  }
  if(joinState.step<JoinState::Page) {
    joinState.page();
    emit(Serial,"LP2DH");
    announce();
  }
  web.sendHeader("Cache-Control","no-store"); web.sendHeader("X-Frame-Options","DENY");
  web.send_P(200,"text/html;charset=utf-8",kPage);
}
void onFrame(const char *s) {
  if (s[3]=='R' || s[3]=='W' || s[3]=='T') {
    heard=true;peerAt=millis();
    usbNames(s,storageOK && !active,book,Serial,commitBook);
    return;
  }
  const bool reconnect=strlen(s)==9 && s[3]=='C' && s[4]>='1' && s[4]<='8';
  if (!reconnect && strcmp(s,"LP2Q") && strcmp(s,"LP2A") && strcmp(s,"LP2X") &&
      !(strlen(s)==5 && s[3]=='N' && s[4]>='0' && s[4]<='8'))return;
  heard=true;peerAt=millis();
  if(reconnect) {
    const uint8_t index=s[4]-'0';
    if (index<=book.count && !strcmp(s+5,book.tail(index)) && book.current!=index) {
      Book next=book;
      if(next.select(index) && commitBook(next))return;
    }
  }
  if(s[3]=='A'){startPairing();return;}
  if(s[3]=='X' && active){stopPairing();return;}
  if(s[3]=='N') {
    Book next=book;
    if(next.cycle(s[4]-'0') && next.current!=book.current && commitBook(next))return;
  }
  announce();
}
void setup() {
  Serial.begin(115200);

  WiFi.persistent(false);
  WiFi.mode(WIFI_OFF);
  wifiSteps=xQueueCreate(12,sizeof(int));
  WiFi.onEvent(wifiStep);
  storageOK=store.begin("pagerpeople",false);
  if(storageOK && store.isKey("people")) {
    Book disk;
    storageOK=store.getBytes("people",&disk,sizeof disk)==sizeof disk && disk.valid();
    if(storageOK)book=disk;
  }
  web.on("/", HTTP_GET, portal);
  web.on("/api/state", HTTP_GET, showState);
  web.on("/api/add", HTTP_POST, addPerson);
  web.on("/api/select", HTTP_POST, choosePerson);
  web.onNotFound(portal);
  announce();
}
void loop() {
  processSteps();
  for(int i=0;i<80 && Serial.available();++i)
    if(input.feed(char(Serial.read()))) {
      onFrame(input.line);
      memset(input.line,0,sizeof input.line);
    }
  if(active) {
    if(!linked() || millis()-openedAt>=180000) stopPairing();
    else {dns.processNextRequest();web.handleClient();}
  }
  if(millis()-announcedAt>=1000)announce();
  static uint32_t lastDiag;
  if (millis()-lastDiag>=1800) {
    lastDiag=millis();
    {
      Serial.print("BB2 ");Serial.print(storageOK?1:0);Serial.print(' ');
      Serial.print(linked()?1:0);Serial.print(' ');Serial.println(state.mode);
    }
  }
  delay(2);
}
