#include <assert.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "ZiyiGPUHud.h"
static struct gpd_status good(uint64_t now){
 struct gpd_status s;memset(&s,0,sizeof(s));s.magic=GPD_MAGIC;s.version=GPD_VERSION;s.bytes=128;
 s.flags=GPD_PREPARED|GPD_FACTS|GPD_READY|GPD_PUBLISHED;s.snapshot_ns=now;
 return s;
}
int main(void){
 const uint64_t now=10000000000ull;struct gpd_status s=good(now);
 struct zgh_text a,b,c;
 s.fps_milli=12345;s.copy_us_avg=1234;s.copy_us_max=5678;
 zgh_lines(&s,now,&a,&b,&c);
 assert(strstr(a.s,"FB UPDATE/COPY FPS 12.345 COPY MS AVG 1.234 MAX 5.678"));
 assert(zgh_state(&s,now)==ZGH_IDLE);
 s.fps_milli=s.copy_us_avg=s.copy_us_max=UINT32_MAX;
 zgh_lines(&s,now,&a,&b,&c);assert(strstr(a.s,"FPS ? COPY MS AVG ? MAX ?"));
 s.fps_milli=s.copy_us_avg=s.copy_us_max=0;zgh_lines(&s,now,&a,&b,&c);assert(strstr(a.s,"FPS 0.000"));
 s.ui_completions=1;s.ui_last_completion_ns=now-1;assert(zgh_state(&s,now)==ZGH_ACTIVE);
 s.ui_last_completion_ns=now-2000000000ull;assert(zgh_state(&s,now)==ZGH_ACTIVE);
 s.ui_last_completion_ns--;assert(zgh_state(&s,now)==ZGH_IDLE);
 s.ui_last_completion_ns=now+1;assert(zgh_state(&s,now)==ZGH_IDLE);
 s.ui_last_completion_ns=now;s.ui_completions=0;s.buddy_completions=123;s.buddy_last_completion_ns=now;
 assert(zgh_state(&s,now)==ZGH_IDLE); /* Buddy work cannot activate compositor claim. */
 s.ui_completions=1;s.publication_failure=(7ull<<32)|13;assert(zgh_state(&s,now)==ZGH_FAIL);
 s.publication_failure=0;s.facts_error=13;assert(zgh_state(&s,now)==ZGH_FAIL);
 s.facts_error=0;s.boot_failure=(15ull<<32)|13;assert(zgh_state(&s,now)==ZGH_FAIL);
 s.boot_failure=0;s.snapshot_ns=now+1;assert(zgh_state(&s,now)==ZGH_STALE);
 s.snapshot_ns=now-2000000001ull;assert(zgh_state(&s,now)==ZGH_STALE);
 s.snapshot_ns=0;assert(zgh_state(&s,now)==ZGH_STALE);
 s=good(now);s.flags=GPD_PREPARED;assert(zgh_state(&s,now)==ZGH_INIT);
 s.flags=GPD_READY;assert(zgh_state(&s,now)==ZGH_UNKNOWN);
 s=good(now);s.reserved=1;assert(zgh_state(&s,now)==ZGH_UNKNOWN);
 assert(zgh_state(NULL,now)==ZGH_UNKNOWN);
 struct zgh_clock rate={0,0};assert(zgh_due(&rate,now,500000000));
 assert(!zgh_due(&rate,now+499999999,500000000));assert(zgh_due(&rate,now+500000000,500000000));
 assert(!zgh_due(&rate,1,500000000));assert(!zgh_due(&rate,500000000,500000000));
 assert(zgh_due(&rate,500000001,500000000));
 struct zgh_clock pub={0,0};assert(zgh_due(&pub,now,1000000000));
 assert(!zgh_due(&pub,now+999999999,1000000000));assert(zgh_due(&pub,now+1000000000,1000000000));
 const size_t guard=4096;unsigned char *all=(unsigned char *)malloc(ZGH_BYTES+guard*2);assert(all);
 memset(all,0xa5,ZGH_BYTES+guard*2);uint32_t *pixels=(uint32_t *)(all+guard);
 s=good(now);
 assert(!zgh_paint(pixels,ZGH_BYTES,1079,2400,4320,352,&s,now));
 assert(!zgh_paint(pixels,ZGH_BYTES,1080,2399,4320,352,&s,now));
 assert(!zgh_paint(pixels,ZGH_BYTES,1080,2400,4324,352,&s,now));
 assert(!zgh_paint(pixels,ZGH_BYTES,1080,2400,4320,288,&s,now));
 assert(!zgh_paint(pixels,ZGH_BYTES-1,1080,2400,4320,352,&s,now));
 assert(!zgh_paint((uint32_t *)(all+guard+1),ZGH_BYTES,1080,2400,4320,352,&s,now));
 assert(!zgh_paint(NULL,ZGH_BYTES,1080,2400,4320,352,&s,now));
 for(size_t i=0;i<ZGH_BYTES+guard*2;i++)assert(all[i]==0xa5);
 assert(zgh_paint(pixels,ZGH_BYTES,1080,2400,4320,352,&s,now));
 for(size_t i=0;i<guard+(size_t)ZGH_TOP*ZGH_STRIDE;i++)assert(all[i]==0xa5);
 for(size_t i=guard+ZGH_BYTES;i<guard*2+ZGH_BYTES;i++)assert(all[i]==0xa5);
 assert(pixels[(size_t)ZGH_TOP*ZGH_WIDTH]==0xff101820u);
 assert(pixels[(size_t)ZGH_HEIGHT*ZGH_WIDTH-1]==0xff101820u);
 for(unsigned k=0;k<20;k++){
  memset(&s,0xff,sizeof(s));s=good(now);s.boot_failure=UINT64_MAX;
  s.publication_failure=UINT64_MAX;s.facts_error=UINT32_MAX;
  zgh_lines(&s,now,&a,&b,&c);assert(a.n<90&&b.n<90&&c.n<90);
  assert(zgh_paint(pixels,ZGH_BYTES,1080,2400,4320,352,k%2?&s:NULL,now));
 }
 for(size_t i=0;i<guard+(size_t)ZGH_TOP*ZGH_STRIDE;i++)assert(all[i]==0xa5);
 for(size_t i=guard+ZGH_BYTES;i<guard*2+ZGH_BYTES;i++)assert(all[i]==0xa5);
 free(all);puts("PASS: bounds/geometry/canaries/metrics/fence-qualification/failure/stale/backward-clock/rates");return 0;
}
