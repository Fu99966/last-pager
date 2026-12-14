#pragma once
#include "link_wire.h"
namespace pager {
// SMS-SUBMIT, no validity period or delivery report. TPDU length excludes SCA.
struct Pdu {
  char hex[321]={};
  unsigned n=0;
  void octet(uint8_t v){
    hex[n++]=lastpager::hexDigit(v>>4);hex[n++]=lastpager::hexDigit(v);
  }
  bool build(const char *number,const uint8_t *ucs,unsigned count) {
    n=0;
    if(!number||!count||count>70)return false;
    bool international=*number=='+';
    number+=international;
    unsigned len=strlen(number);
    if(len<7||len>15||strspn(number,"0123456789")!=len)return false;
    octet(0);octet(1);octet(0);octet(len);octet(international?0x91:0x81);
    for(unsigned i=0;i<len;i+=2)
      octet(((i+1<len?number[i+1]-'0':15)<<4)|(number[i]-'0'));
    octet(0);octet(8);octet(count*2);
    for(unsigned i=0;i<2*count;++i)octet(ucs[i]);
    hex[n]=0;
    return true;
  }
};
struct Sms {
  enum State { Idle, Probe, Sim, Network, Check, Mode, Prompt, Result, Accepted, Failed, Unknown };
  State state=Idle;
  Pdu pdu;
  char line[96]={};
  unsigned used=0;
  bool ready=false,registered=false,ref=false,online=false,drop=false;
  uint32_t started=0;
  bool busy()const{return state>=Probe&&state<=Result;}
  bool sending()const{return state>=Check&&state<=Result;}
  template<class Port>void command(Port &port,uint32_t now,State step,const char *cmd){
    started=now;state=step;used=0;drop=false;
    port.print(cmd);port.write('\r');
  }
  template<class Port>void probe(Port &port,uint32_t now){
    if(busy())return;
    ready=registered=online=false;
    command(port,now,Probe,"AT");
  }
  template<class Port>bool submit(Port &port,uint32_t now,const char *phone,const uint8_t *text,unsigned len){
    if(busy()||!pdu.build(phone,text,len))return false;
    ref=false;
    command(port,now,Check,"AT");
    return true;
  }
  void finish(State end){state=end;pdu=Pdu();used=0;}
  template<class Port>void response(Port &port,uint32_t now){
    if(!strcmp(line,"ERROR")||!strncmp(line,"+CMS ERROR",10)||!strncmp(line,"+CME ERROR",10)){
      finish(sending()?Failed:Idle);return;
    }
    if(state==Sim&&!strcmp(line,"+CPIN: READY"))ready=true;
    if(state==Network&&!strncmp(line,"+CEREG:",7)){
      const char *s=strchr(line,',');
      registered=s && (s[1]=='1'||s[1]=='5') && (!s[2]||s[2]==',');
    }
    if(state==Result&&!strncmp(line,"+CMGS: ",7)&&line[7]>='0'&&line[7]<='9')ref=true;
    if(strcmp(line,"OK"))return;
    switch(state){
      case Probe:online=true;command(port,now,Sim,"AT+CPIN?");break;
      case Sim:command(port,now,Network,"AT+CEREG?");break;
      case Network:finish(Idle);break;
      case Check:command(port,now,Mode,"AT+CMGF=0");break;
      case Mode:
        port.print("AT+CMGS=");port.print(pdu.n/2-1);port.write('\r');
        started=now;state=Prompt;break;
      case Result:finish(ref?Accepted:Unknown);break;
      default:break;
    }
  }
  template<class Port>void pump(Port &port,uint32_t now){
    for(int i=0;i<128&&port.available();++i){
      char c=char(port.read());
      if(!busy())continue;
      if(state==Prompt&&c=='>'&&!used&&!drop){
        state=Result;started=now;
        port.print(pdu.hex);port.write(26);continue;
      }
      if(c=='\r'||c=='\n'){
        if(used&&!drop){line[used]=0;response(port,now);}
        used=0;drop=false;
      } else if(used<sizeof(line)-1)line[used++]=c;
      else drop=true;
    }
    if(busy()&&now-started>(state==Result?125000u:state==Prompt?8000u:3000u)){
      if(state==Prompt)port.write(27);
      finish(state==Result?Unknown:sending()?Failed:Idle);
    }
  }
};
}
