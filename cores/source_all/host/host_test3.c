#include <stdio.h>
#include <stdlib.h>
#include "../ui/jlxl_ui.h"
#include "../ui/jlxl_core.h"
static uint16_t px[480*320]; static jx_fb fb={px,480,320,480};
static void dump(const char*n){FILE*f=fopen(n,"wb");fprintf(f,"P6\n480 320\n255\n");for(int i=0;i<480*320;i++){unsigned c=px[i];fputc(((c>>11)&31)*255/31,f);fputc(((c>>5)&63)*255/63,f);fputc((c&31)*255/31,f);}fclose(f);}
int main(int c,char**v){
  jl_init(v[1],&fb); jl_res_try(); jl_start();
  jl_first_run(NULL); printf("active=%d\n",jl_wz_active());
  jl_draw(); dump("w1.ppm");
  uint32_t k[]={0x1,0x2,0x8,0x10};
  for(int i=0;i<4;i++) jl_wz_feed(k[i]);
  jl_wz_feed(0x1); jl_draw(); dump("w2.ppm");
  uint32_t k2[]={0x100,0x200,0x400,0x800,0x1000,0x2000,0x20,0x40};
  int r=0; for(int i=0;i<8;i++) r=jl_wz_feed(k2[i]);
  printf("r=%d active=%d\n",r,jl_wz_active());
  return 0;}
