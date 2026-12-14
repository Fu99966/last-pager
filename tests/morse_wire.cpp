// Feed the native receiver actual frames emitted by the Python settings page.
#include "morse.h"
#include <cassert>
#include <cstdio>
struct UsbOut {
  void print(const char *s){fputs(s,stdout);}
  void write(char c){putchar(c);if(c=='\n')fflush(stdout);}
};
int main(){
  memset(pager::notes::memory,255,sizeof pager::notes::memory);
  pager::notes::Store store;
  pager::notes::Transfer transfer;
  pager::OfflineBook book;
  assert(book.sync(1,1,"0001"));
  store.begin();
  lastpager::Receiver input;
  UsbOut out;
  for(int c;(c=getchar())!=EOF;){
    if(input.feed(char(c)))transfer.accept(input.line,100,store,book,out);
  }
  store.begin();
  auto phrase=store.records[5];
  assert(phrase&&phrase[1]==3 && phrase[2]==0x56 && phrase[3]==0xde);
  assert(store.number(1,"0001")&&!strcmp(store.number(1,"0001"),"+0000001"));
  assert(store.next==2);
}
