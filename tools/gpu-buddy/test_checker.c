/* Synthetic readback fixtures only. This file is not linked into the app. */
#include "BuddyCheck.h"
#include <assert.h>
#include <stdio.h>
#include <string.h>
static double edge(double ax,double ay,double bx,double by,double px,double py){return(bx-ax)*(py-ay)-(by-ay)*(px-ax);}
int main(void){
 uint8_t b[16896];memset(b,0xa5,sizeof(b));unsigned pixels=0;
 for(unsigned y=0;y<64;y++)for(unsigned x=0;x<64;x++){
  double px=x+0.5,py=y+0.5;
  int in=edge(16,16,48,16,px,py)>=0&&edge(48,16,32,48,px,py)>=0&&edge(32,48,16,16,px,py)>=0;
  uint8_t c[4]={8,16,32,255};if(in){c[0]=255;c[1]=0;c[2]=255;++pixels;}
  memcpy(b+256+(y*64+x)*4,c,4);
 }
 assert(pixels==512);struct gpb_receipt r;assert(gpb_check(b,sizeof(b),&r)&&r.passed&&r.triangle_pixels==512&&r.background_pixels==3584);
 assert(!gpb_check(b,sizeof(b)-1,&r)&&!gpb_check(b,sizeof(b)+1,&r)&&!gpb_check(NULL,sizeof(b),&r)&&!gpb_check(b,sizeof(b),NULL));
 unsigned refused=0;
 for(unsigned at=0;at<sizeof(b);at+=37){for(unsigned bit=0;bit<8;bit++){
  b[at]^=(uint8_t)(1u<<bit);assert(!gpb_check(b,sizeof(b),&r)&&!r.passed&&r.first_bad_byte==at);b[at]^=(uint8_t)(1u<<bit);++refused;
 }}
 assert(gpb_check(b,sizeof(b),&r));printf("GPU_BUDDY_CHECKER_HOST_PASS pixels4096 triangle512 background3584 bitRefusals%u syntheticOnly1\n",refused);return 0;
}
