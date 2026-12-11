/* Contract fixtures only. No IORegistry, GPU or iOS native execution. */
#include "GPUStatus.h"
#include <assert.h>
#include <stdio.h>
#include <string.h>
int main(void){
 struct gpd_status s;memset(&s,0,sizeof(s));s.magic=GPD_MAGIC;s.version=GPD_VERSION;s.bytes=sizeof(s);
 assert(sizeof(s)==128&&gpd_status_valid(&s)&&!gpd_ui_gpu_active(&s,100));
 s.flags=GPD_PREPARED|GPD_FACTS|GPD_READY|GPD_PUBLISHED;s.ui_completions=1;s.ui_last_completion_ns=100;
 assert(gpd_ui_gpu_active(&s,100)&&gpd_ui_gpu_active(&s,2000000100ull));
 assert(!gpd_ui_gpu_active(&s,99)&&!gpd_ui_gpu_active(&s,2000000101ull));
 s.boot_failure=7;assert(!gpd_ui_gpu_active(&s,100));s.boot_failure=0;
 s.publication_failure=8;assert(!gpd_ui_gpu_active(&s,100));s.publication_failure=0;
 s.facts_error=9;assert(!gpd_ui_gpu_active(&s,100));s.facts_error=0;
 s.flags=GPD_PUBLISHED;assert(!gpd_status_valid(&s));s.flags=GPD_READY;assert(!gpd_status_valid(&s));
 s.flags=64;assert(!gpd_status_valid(&s));s.flags=0;s.reserved=1;assert(!gpd_status_valid(&s));s.reserved=0;
 s.bytes=127;assert(!gpd_status_valid(&s));s.bytes=128;s.version=2;assert(!gpd_status_valid(&s));
 puts("GPU_STATUS_CONTRACT_HOST_PASS bytes128 recentBoundary failureRefusals syntheticOnly1");return 0;
}
