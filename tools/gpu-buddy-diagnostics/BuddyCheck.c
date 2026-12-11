/* SPDX-License-Identifier: MIT */
#include "BuddyCheck.h"
static uint32_t crc32(const uint8_t*p,size_t n){
 uint32_t c=~0u;for(size_t i=0;i<n;i++){c^=p[i];for(unsigned j=0;j<8;j++)c=(c>>1)^(0xedb88320u&(0u-(c&1)));}return ~c;
}
int gpb_check(const uint8_t*p,size_t n,struct gpb_receipt*r){
 if(!p||!r||n!=256+64*64*4+256)return 0;
 *r=(struct gpb_receipt){0,0,0,UINT32_MAX,0,0,0};
 for(unsigned i=0;i<256;i++){
  unsigned at[2]={i,256+16384+i};
  for(unsigned j=0;j<2;j++)if(p[at[j]]!=0xa5){r->first_bad_byte=at[j];r->observed=p[at[j]];r->expected=0xa5;return 0;}
 }
 for(unsigned y=0;y<64;y++)for(unsigned x=0;x<64;x++){
  int inside=y>=16&&y<48&&(int)(4*x)>=31+2*(int)y&&(int)(4*x)<=221-2*(int)y;
  const uint8_t tri[4]={255,0,255,255},bg[4]={8,16,32,255};const uint8_t*want=inside?tri:bg;
  for(unsigned k=0;k<4;k++){
   unsigned at=256+(y*64+x)*4+k;
   if(p[at]!=want[k]){r->first_bad_byte=at;r->observed=p[at];r->expected=want[k];return 0;}
  }
  if(inside)++r->triangle_pixels;else ++r->background_pixels;
 }
 r->pixel_crc32=crc32(p+256,16384);
 r->passed=r->triangle_pixels==512&&r->background_pixels==3584;return (int)r->passed;
}
