#pragma once
#include "morse_store.h"
#include "controls.h"
#include "sms.h"
namespace pager {
struct BlueButton {
  bool raw=false,down=false;
  uint32_t at=0;
  bool tick(uint32_t t,bool b){
    if(raw!=b){raw=b;at=t;}
    if(t-at>=35)down=raw;
    return down;
  }
};
struct Morse {
  enum Phase { Off, Input, Review, Sending, Notice };
  enum Mode { Code, Letters, Beat };
  Phase phase=Off;
  Mode mode=Code;
  bool button=false,held=false,armed=false,shown=false;
  uint32_t changed=0,pressed=0,released=0,blueAt=0;
  uint8_t slot=0,pattern=1,n=0,count=0,length=0;
  char tail[5]={},marks[13]={},plain[17]={};
  uint8_t body[100]={};
  const uint8_t *picture=nullptr;
  const char *phone=nullptr,*notice=nullptr;
  bool active()const{return phase!=Off;}
  void enter(uint32_t now,Mode m,const OfflineBook &book,const notes::Store &store){
    *this=Morse();phase=Input;mode=m;changed=now;slot=book.current;
    if(slot){
      memcpy(tail,book.tails[slot-1],5);
      phone=store.number(slot,tail);
    }
  }
  void message(uint32_t t,const char *s){notice=s;phase=Notice;changed=t;armed=false;}
  void append(uint16_t c){body[length*2]=c>>8;body[length*2+1]=uint8_t(c);++length;}
  bool letter(){
    static constexpr const char *map[]={
      ".-","-...","-.-.","-..",".","..-.","--.","....","..",".---","-.-",".-..","--",
      "-.","---",".--.","--.-",".-.","...","-","..-","...-",".--","-..-","-.--","--..",
      "-----",".----","..---","...--","....-",".....","-....","--...","---..","----."
    };
    for(unsigned i=0;i<36;++i)if(!strcmp(marks,map[i]) && count<16){
      plain[count++]=char(i<26?'A'+i:'0'+i-26);
      n=0;marks[0]=0;pattern=1;
      return true;
    }
    return false;
  }
  void review(uint32_t t,const notes::Store &store){
    if(mode==Code){
      auto p=store.records[pattern];
      if(!p){message(t,"NO CODE");return;}
      length=p[1];memcpy(body,p+2,2*length);picture=p+34;
    } else if(mode==Letters){
      for(unsigned i=0;i<count;i++)append(plain[i]);
    } else {
      for(auto c:u"想你了 ")if(c)append(c);
      for(unsigned i=0;i<n;i++)append(marks[i]=='.'?0xb7:marks[i]=='-'?0x2014:32);
    }
    phase=Review;shown=false;armed=false;changed=t;
  }
  // A hold cannot cross the preview boundary. No serial command can invoke submit.
  template<class Port> void tick(uint32_t t,bool b,bool pad,bool allowed,const OfflineBook &book,
                                  const notes::Store &store,Sms &sms,Port &port){
    const bool push=b&&!button,up=!b&&button;
    button=b;
    if(push){blueAt=t;armed=phase==Review&&shown&&!pad&&phone&&length;}
    if(phase==Off){
      if(up && t-blueAt<900 && allowed && !pad)enter(t,Code,book,store);
      return;
    }
    if(phase==Sending){
      if(!sms.sending())message(t,sms.state==Sms::Accepted?"SUBMITTED":sms.state==Sms::Unknown?"UNKNOWN":"FAILED");
      return;
    }
    if(phase==Notice){if(up||t-changed>=3600)phase=Off;return;}
    if(book.current!=slot || (slot&&(memcmp(book.tails[slot-1],tail,4)||phone!=store.number(slot,tail)))){
      message(t,"TO CHANGED");return;
    }
    if(t-changed>=30000){phase=Off;return;}
    if(phase==Review){
      if(up||pad){phase=Off;armed=false;return;}
      if(b&&armed&&t-blueAt>=2000){
        armed=false;
        if(sms.submit(port,t,phone,body,length))phase=Sending;
        else message(t,"CHECK MODEM");
      }
      return;
    }
    if(up){
      if(n||count||held||pad||mode==Beat||t-blueAt>=900)phase=Off;
      else enter(t,Mode(mode+1),book,store);
      return;
    }
    if(b)return;
    if(!held && (n||count)){
      auto gap=t-released;
      if(mode==Letters&&n&&gap>=750&&!letter()){message(t,"BAD LETTER");return;}
      if(gap>=(mode==Letters?2400u:mode==Beat?1800u:1100u)){
        review(t,store);return;
      }
    }
    if(held==pad)return;
    held=pad;changed=t;
    if(held){pressed=t;return;}
    if(t-pressed<45)return;
    if(t-pressed>4500){message(t,"TRY AGAIN");return;}
    if(mode==Beat&&n&&t-released>=550&&n<12)marks[n++]=' ';
    if(n>=(mode==Beat?12:5)||count>=16){message(t,"TOO LONG");return;}
    bool dash=t-pressed>=400;
    marks[n++]=dash?'-':'.';marks[n]=0;
    if(mode!=Beat)pattern=2*pattern+dash;
    released=t;
  }
  void draw(Interface &s,uint32_t t)const{
    memset(s.data,0,sizeof s.data);
    s.text(0,1,mode==Code?"CODE":mode==Letters?"ABC":"BEAT",2);
    if(slot){
      char dest[]={char('0'+slot),' ',tail[0],tail[1],tail[2],tail[3],0};
      s.text(80,1,dest,2);
    }else s.text(72,1,"NO USER",2);
    if(phase==Notice || phase==Sending){
      s.text(8,29,phase==Sending?"SENDING":notice,2);return;
    }
    if(phase==Review&&picture)memcpy(s.data+256,picture,512);
    if(mode==Letters&&count)s.text(0,phase==Review?25:16,plain,2);
    if(phase==Input||mode==Beat){
      int y=mode==Letters?36:28;
      if(!n&&!held&&!count)s.text(8,26,"TAP THE PAD",2);
      for(unsigned i=0;i<n+unsigned(held)&&i<12;i++){
        char c=i<n?marks[i]:(t-pressed>=400?'-':'.');
        if(c!=' ')s.fill(4+i*10,y,c=='-'?8:3,4);
      }
      if(mode==Beat&&phase==Review)s.text(4,40,"SMS   THINKING OF YOU");
    }
    if(phase==Input)s.text(1,53,n||held||count?"B1 CANCEL":mode==Code?"B1 NEXT ABC":mode==Letters?"B1 NEXT BEAT":"B1 EXIT",2);
    else {
      s.text(1,51,phone?"B1 2S SEND SMS":"PREVIEW ONLY",2);
      if(armed)s.fill(0,62,int((t-blueAt)*128/2000),2);
    }
  }
};
}
