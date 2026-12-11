int main(void){
 size_t n=(size_t)ZS_BYTES;const size_t guard=4096;
 unsigned char *all=(unsigned char*)malloc(n+guard*2);assert(all);mapped=all+guard;
 memset(all,0xa5,n+guard*2);memset(iso_font,0xff,sizeof(iso_font));
 fbcon_probe();assert(maps==1&&registered==1&&fbcon_height==288&&fbcon_rows==0);
 driver->init();assert(fbcon_rows==9&&fbcon_cols==67);
 assert(driver->transmit_ready()&&!driver->receive_ready()&&!driver->receive_data());
 for(unsigned i=0;i<6000;i++)assert(sweet_fbcon_strip_putchar((uint8_t)(i%71==0?'\n':(i%89==0?'\r':'X'))));
 for(size_t i=0;i<guard;i++)assert(all[i]==0xa5);
 for(size_t i=guard+(size_t)288*4320;i<n+guard*2;i++)assert(all[i]==0xa5);
 /* Original full mapping validation refuses cropped or shifted nodes. */
 cfg_h=288;fbcon_probe();assert(maps==1&&registered==1);
 cfg_h=352;cfg_reg[0]++;fbcon_probe();assert(maps==1&&registered==1);cfg_reg[0]--;
 cfg_reg[1]--;fbcon_probe();assert(maps==1&&registered==1);cfg_reg[1]++;
 /* Legacy assets-off profiles retain all original eleven text rows. */
 cfg_assets=0;fbcon_probe();assert(maps==2&&registered==2&&fbcon_height==352);
 driver->init();assert(fbcon_rows==11);assert(((uint32_t*)mapped)[(size_t)351*1080]==FBCON_BG);
 for(size_t i=n+guard;i<n+guard*2;i++)assert(all[i]==0xa5);
 free(all);puts("PASS: actual pe_serial console probe/full mapping/6000 flood writes/HUD reservation/legacy rows");return 0;
}
