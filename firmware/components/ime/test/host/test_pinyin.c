/*
 * Host test of the candidate status line (Chinese pinyin and Japanese
 * kana, with the real dictionaries): at every status-bar width, every
 * line the engines produce must fit, since the editor hides a status
 * line wider than the bar -- the candidates then disappeared (issue
 * 125). Run ./run.sh.
 */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "ime.h"
static char doc[4096]; static size_t cur;
static size_t peek(char *b, size_t max){ size_t st=cur; while(st>0 && doc[st-1]!='\n' && cur-st<max) st--; memcpy(b,doc+st,cur-st); return cur-st;}
static bool rep(size_t del,const char*t){ size_t l=strlen(t); memmove(doc+cur-del+l, doc+cur, strlen(doc+cur)+1); memcpy(doc+cur-del,t,l); cur=cur-del+l; return true;}
static const ime_host_t H={peek,rep};
static uint8_t *load(const char *path){ FILE*f=fopen(path,"rb"); if(!f){perror(path); exit(1);} fseek(f,0,SEEK_END); long n=ftell(f); rewind(f); uint8_t*b=malloc((size_t)n); if(fread(b,1,(size_t)n,f)!=(size_t)n) exit(1); fclose(f); return b;}
static int fails, lines;
/* Type keys (' ' = Space, '>' = Right) and check the status line after
 * each one. */
static void run(kb_ime_t k, int cells, const char *keys){
  doc[0]=0; cur=0; ime_commit(); ime_set_status_cells(cells);
  for(const char*p=keys;*p;p++){
    char t[2]={*p,0};
    uint8_t kc = *p==' '?0x2C:0x04;
    bool used = *p=='>' ? ime_handle_key(k,0x4F,0,NULL) : ime_handle_key(k,kc,0,t);
    if(!used && *p!='>') rep(0,t);
    const char *st=ime_status();
    if(!st) continue;
    lines++;
    int w=ime_text_cells(st,strlen(st));
    if(w>cells){ fails++; printf("FAIL %d cells [%s] after '%c': %d [%s]\n",cells,keys,*p,w,st);} }
  ime_commit();
}
int main(int argc, char **argv){
  if(argc<3){ fprintf(stderr,"usage: %s ja.bin zh.bin\n",argv[0]); return 2; }
  ime_init(&H,load(argv[1]),load(argv[2]));
  static const char *zh[]={"changshi","chanshi>>>>>>>>>>>>>>>>","zhongguoren>>>>>>>>>>>","women","xiangxiangxiangxiangxiangxiangxiang","shuang>>>>>>>>>>>>>>>>>>>>>>>>>>>>>>>>>>>>>>>","a","xi'an"};
  static const char *ja[]={"nihongo ","kyouhaiitenkidesune ","toukyou >>>>>>>>>>>>>>","kanji >>>>>>>>>>>>>>"};
  for(int c=30;c<=90;c++){   /* the narrowest status bar: about 36 cells */
    for(size_t i=0;i<sizeof(zh)/sizeof(zh[0]);i++) run(KB_IME_PINYIN,c,zh[i]);
    for(size_t i=0;i<sizeof(ja)/sizeof(ja[0]);i++) run(KB_IME_KANA,c,ja[i]);
  }
  /* The word itself (issue 125: "changshi" could not be typed). */
  run(KB_IME_PINYIN,36,"changshi ");
  if(strcmp(doc,"\xE5\xB0\x9D\xE8\xAF\x95")){ fails++; printf("FAIL changshi -> [%s]\n",doc);} else printf("ok   changshi\n");
  printf("%d status lines, %d failures\n",lines,fails); return fails!=0; }
