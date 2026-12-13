/* SPDX-License-Identifier: MIT
 * CPU-only bounded renderer. No allocation, GPU access, locks or properties.
 * Install beside GPUStatus.h in iokit/Kernel; include from arm/ via ../.
 */
#ifndef ZIYI_GPU_HUD_H
#define ZIYI_GPU_HUD_H
#include "GPUStatus.h"
#ifdef KERNEL
extern "C" void ziyi_g42_read(unsigned,char *);
extern "C" unsigned ziyi_g38_progress(unsigned *);
#endif
#define ZGH_WIDTH 1080u
#define ZGH_HEIGHT 2400u
#define ZGH_STRIDE 4320u
#define ZGH_STRIP 352u
#define ZGH_ROWS 64u
#define ZGH_TOP (ZGH_HEIGHT-ZGH_ROWS)
#define ZGH_BYTES ((size_t)ZGH_HEIGHT*ZGH_STRIDE)
struct zgh_clock { uint64_t last; uint32_t started; };
/* Backward clocks reset the rate limiter without allowing a burst. */
static inline int zgh_due(struct zgh_clock *c,uint64_t now,uint64_t interval) {
 if(!c)return 0;
 if(!c->started){c->last=now;c->started=1;return 1;}
 if(now<c->last){c->last=now;return 0;}
 if(now-c->last<interval)return 0;
 c->last=now;return 1;
}
static inline int zgh_geometry(uint32_t w,uint32_t h,uint32_t stride,uint32_t strip) {
 return w==ZGH_WIDTH&&h==ZGH_HEIGHT&&stride==ZGH_STRIDE&&strip==ZGH_STRIP;
}
enum { ZGH_UNKNOWN,ZGH_INIT,ZGH_FAIL,ZGH_IDLE,ZGH_ACTIVE,ZGH_STALE };
static inline int zgh_state(const struct gpd_status *s,uint64_t now) {
 if(!gpd_status_valid(s))return ZGH_UNKNOWN;
 if(s->boot_failure||s->publication_failure||s->facts_error)return ZGH_FAIL;
 if(!s->snapshot_ns||now<s->snapshot_ns||now-s->snapshot_ns>2000000000ull)return ZGH_STALE;
 if(gpd_ui_gpu_active(s,now))return ZGH_ACTIVE;
 return (s->flags&GPD_READY)?ZGH_IDLE:ZGH_INIT;
}
struct zgh_text {char s[90];size_t n;};
static inline void zgh_char(struct zgh_text *t,char c){if(t->n+1<sizeof(t->s)){t->s[t->n++]=c;t->s[t->n]=0;}}
static inline void zgh_word(struct zgh_text *t,const char *s){while(*s&&t->n+1<sizeof(t->s))zgh_char(t,*s++);}
static inline void zgh_uint(struct zgh_text *t,uint32_t v){char b[10];unsigned n=0;do{b[n++]=(char)('0'+v%10);v/=10;}while(v&&n<10);while(n)zgh_char(t,b[--n]);}
static inline void zgh_metric(struct zgh_text *t,uint32_t v){
 if(v==UINT32_MAX){zgh_word(t,"?");return;}
 zgh_uint(t,v/1000);zgh_char(t,'.');
 zgh_char(t,(char)('0'+v/100%10));zgh_char(t,(char)('0'+v/10%10));zgh_char(t,(char)('0'+v%10));
}
static inline void zgh_lines(const struct gpd_status *s,uint64_t now,struct zgh_text *a,struct zgh_text *b,struct zgh_text *c) {
 a->n=b->n=c->n=0;a->s[0]=b->s[0]=c->s[0]=0;
 int valid=gpd_status_valid(s),state=zgh_state(s,now);
 zgh_word(a,"FB UPDATE/COPY FPS ");zgh_metric(a,valid?s->fps_milli:UINT32_MAX);
 zgh_word(a," COPY MS AVG ");zgh_metric(a,valid?s->copy_us_avg:UINT32_MAX);
 zgh_word(a," MAX ");zgh_metric(a,valid?s->copy_us_max:UINT32_MAX);
 zgh_word(b,"GPU ");
 switch(state){case ZGH_ACTIVE:zgh_word(b,"RECENT FENCE");break;
 case ZGH_IDLE:zgh_word(b,"READY IDLE");break;case ZGH_INIT:zgh_word(b,"INIT");break;
 case ZGH_FAIL:zgh_word(b,"FAIL");break;case ZGH_STALE:zgh_word(b,"STATUS STALE");break;
 default:zgh_word(b,"STATUS UNKNOWN");break;}
 if(valid){
  zgh_word(b," S ");zgh_uint(b,(uint32_t)s->ui_submits);
  zgh_word(b," F ");zgh_uint(b,(uint32_t)s->ui_completions);
#ifdef KERNEL
  unsigned failure=0,progress=ziyi_g38_progress(&failure);
  zgh_word(b," P ");zgh_uint(b,progress);zgh_word(b," E ");zgh_uint(b,failure>>16);
  zgh_char(b,'/');zgh_uint(b,failure&65535u);
#endif
 }
 zgh_word(c,"BOOT STAGE ");if(valid)zgh_uint(c,(uint32_t)(s->boot_failure>>32));else zgh_char(c,'?');
 zgh_word(c," ERR ");if(valid)zgh_uint(c,(uint32_t)s->boot_failure);else zgh_char(c,'?');
 zgh_word(c," PUB ");if(valid)zgh_uint(c,(uint32_t)(s->publication_failure>>32));else zgh_char(c,'?');
 zgh_char(c,'/');if(valid)zgh_uint(c,(uint32_t)s->publication_failure);else zgh_char(c,'?');
 zgh_word(c,valid&&(s->flags&GPD_PUBLISHED)?" YES":" WAIT");
 zgh_word(c," FACT ERR ");if(valid)zgh_uint(c,s->facts_error);else zgh_char(c,'?');
#ifdef KERNEL
 if(valid && (state==ZGH_ACTIVE||state==ZGH_IDLE))ziyi_g42_read((unsigned)((now/2000000000ull)%5),c->s);
#endif
}
/* Five columns, seven bits/column; unsupported characters use '?'. */
static inline uint8_t zgh_glyph(char c,unsigned col){
 static const uint8_t font[][5]={
 {0x3e,0x51,0x49,0x45,0x3e},{0,0x42,0x7f,0x40,0},{0x42,0x61,0x51,0x49,0x46},
 {0x21,0x41,0x45,0x4b,0x31},{0x18,0x14,0x12,0x7f,0x10},{0x27,0x45,0x45,0x45,0x39},
 {0x3c,0x4a,0x49,0x49,0x30},{1,0x71,9,5,3},{0x36,0x49,0x49,0x49,0x36},{6,0x49,0x49,0x29,0x1e},
 {0x7e,0x11,0x11,0x11,0x7e},{0x7f,0x49,0x49,0x49,0x36},{0x3e,0x41,0x41,0x41,0x22},
 {0x7f,0x41,0x41,0x22,0x1c},{0x7f,0x49,0x49,0x49,0x41},{0x7f,9,9,9,1},
 {0x3e,0x41,0x49,0x49,0x7a},{0x7f,8,8,8,0x7f},{0,0x41,0x7f,0x41,0},
 {0x20,0x40,0x41,0x3f,1},{0x7f,8,0x14,0x22,0x41},{0x7f,0x40,0x40,0x40,0x40},
 {0x7f,2,0x0c,2,0x7f},{0x7f,4,8,0x10,0x7f},{0x3e,0x41,0x41,0x41,0x3e},
 {0x7f,9,9,9,6},{0x3e,0x41,0x51,0x21,0x5e},{0x7f,9,0x19,0x29,0x46},
 {0x46,0x49,0x49,0x49,0x31},{1,1,0x7f,1,1},{0x3f,0x40,0x40,0x40,0x3f},
 {0x1f,0x20,0x40,0x20,0x1f},{0x3f,0x40,0x38,0x40,0x3f},{0x63,0x14,8,0x14,0x63},
 {7,8,0x70,8,7},{0x61,0x51,0x49,0x45,0x43}};
 if(c>='0'&&c<='9')return font[c-'0'][col];
 if(c>='A'&&c<='Z')return font[10+c-'A'][col];
 if(c==' ')return 0;if(c=='.')return col==2?0x60:0;
 if(c=='/')return (uint8_t)(0x40u>>col);if(c=='-')return 8;
 return col==2?0x59:(col==1?1:(col==3?6:0));
}
static inline void zgh_draw_line(volatile uint32_t *pixels,unsigned line,const char *s,uint32_t fg){
 for(unsigned n=0;s[n]&&n<89;n++)for(unsigned x=0;x<5;x++) {
  uint8_t bits=zgh_glyph(s[n],x);
  for(unsigned y=0;y<7;y++)if(bits&(1u<<y))for(unsigned sy=0;sy<2;sy++)for(unsigned sx=0;sx<2;sx++)
   pixels[(size_t)(ZGH_TOP+6+line*18+y*2+sy)*ZGH_WIDTH+6+n*12+x*2+sx]=fg;
 }
}
static inline int zgh_paint(volatile uint32_t *pixels,size_t bytes,uint32_t w,uint32_t h,uint32_t stride,uint32_t strip,const struct gpd_status *s,uint64_t now){
 if(!pixels||((uintptr_t)pixels&3u)||bytes<ZGH_BYTES||!zgh_geometry(w,h,stride,strip))return 0;
 struct zgh_text a,b,c;zgh_lines(s,now,&a,&b,&c);
 for(size_t i=(size_t)ZGH_TOP*ZGH_WIDTH;i<(size_t)ZGH_HEIGHT*ZGH_WIDTH;i++)pixels[i]=0xff101820u;
 zgh_draw_line(pixels,0,a.s,0xffe0e0e0u);
 zgh_draw_line(pixels,1,b.s,zgh_state(s,now)==ZGH_ACTIVE?0xff40e080u:0xffffcc60u);
 zgh_draw_line(pixels,2,c.s,0xffc0c0c0u);return 1;
}
#endif
