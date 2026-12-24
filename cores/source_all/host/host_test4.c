#include <stdio.h>
#include <stdlib.h>
#include "../ui/jlxl_ui.h"
#include "../ui/jlxl_core.h"
static uint16_t px[480*320]; static jx_fb fb={px,480,320,480};
static void dump(const char*n){FILE*f=fopen(n,"wb");fprintf(f,"P6\n480 320\n255\n");for(int i=0;i<480*320;i++){unsigned c=px[i];fputc(((c>>11)&31)*255/31,f);fputc(((c>>5)&63)*255/63,f);fputc((c&31)*255/31,f);}fclose(f);}
static jl_launch L; static void lg(const char*s){(void)s;} static void hw(int b,int v){(void)b;(void)v;}
static void K(int k){jl_key(k,&L);} static void shot(const char*n){jl_draw();dump(n);}
int main(int argc,char**argv){
  jl_set_logger(lg); jl_set_hw(hw); jl_init(argv[1],&fb); jl_res_try(); jl_start();
  K(JK_DOWN);K(JK_DOWN);K(JK_RIGHT);K(JK_RIGHT); K(JK_OK); shot("d1_set.ppm");
  for(int i=0;i<17;i++) K(JK_DOWN); shot("d2_set_end.ppm");
  K(JK_OK); shot("d3_dev.ppm"); K(JK_BACK);
  K(JK_UP); K(JK_UP); K(JK_UP); K(JK_UP); K(JK_UP); K(JK_UP); K(JK_RIGHT); shot("d4_saver.ppm");
  return 0;}
