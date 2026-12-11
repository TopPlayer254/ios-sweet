#include <assert.h>
#include <stdint.h>
#include <stdlib.h>
#include <string.h>
#include <stdio.h>
#include <pexpert/arm64/ziyi_log_strip.h>
#define SECURITY_READ_ONLY_LATE(x) x
#define SERIAL_SWEET_FBCON 1
#define kSuccess 0
typedef int DTEntry;
struct pe_serial_functions {void (*init)(void);unsigned int (*transmit_ready)(void);void (*transmit_data)(uint8_t);unsigned int (*receive_ready)(void);uint8_t (*receive_data)(void);int device;};
unsigned char iso_font[256*16];
static uint32_t cfg_w=1080,cfg_h=352,cfg_s=4320,cfg_rows=11,cfg_assets=1;
static uint64_t cfg_reg[2]={ZS_BASE,ZS_BYTES};
static void *mapped;static unsigned maps,registered;
static struct pe_serial_functions *driver;
static int SecureDTFindEntry(const char *key,const char *value,DTEntry *entry){(void)key;(void)value;*entry=1;return 0;}
static int SecureDTGetProperty(DTEntry entry,const char *key,void const **out,unsigned *size){
 (void)entry;
 if(!strcmp(key,"reg")){*out=cfg_reg;*size=16;return 0;}
 *size=4;
 if(!strcmp(key,"width"))*out=&cfg_w;
 else if(!strcmp(key,"height"))*out=&cfg_h;
 else if(!strcmp(key,"stride"))*out=&cfg_s;
 else return -1;
 return 0;
}
static int PE_parse_boot_argn(const char *key,void *out,int size){
 assert(size==4);*(uint32_t*)out=!strcmp(key,"ziyi_assets")?cfg_assets:cfg_rows;return 1;
}
static void sweet_early_mark(int stage,const char *msg){(void)stage;(void)msg;}
static uintptr_t ml_io_map_wcomb(uint64_t base,uint64_t size){assert(base==ZS_BASE&&size==ZS_BYTES);maps++;return (uintptr_t)mapped;}
static void register_serial_functions(struct pe_serial_functions *p){driver=p;registered++;}
