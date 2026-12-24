#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "../ui/jlxl_ui.h"
#include "../ui/jlxl_core.h"
static uint16_t px[480*320]; static jx_fb fb={px,480,320,480};
static void dump(const char*n){FILE*f=fopen(n,"wb");fprintf(f,"P6\n480 320\n255\n");for(int i=0;i<480*320;i++){unsigned c=px[i];fputc(((c>>11)&31)*255/31,f);fputc(((c>>5)&63)*255/63,f);fputc((c&31)*255/31,f);}fclose(f);}
static void lg(const char*s){(void)s;} static void hw(int b,int v){(void)b;(void)v;}
static int fails;
#define CHECK(c) do{ if(!(c)){ printf("FAIL line %d: %s\n",__LINE__,#c); fails++; } }while(0)
int main(int argc,char**argv){
  (void)argc;
  jl_set_logger(lg); jl_set_hw(hw); jl_init(argv[1],&fb); jl_res_try(); jl_start();
  jl_set_battery(60,0,3870,0x6a,0); jl_set_cpu(348,20);
  jl_draw(); dump("e1_home.ppm");
  jl_set_battery(80,1,4050,0x70,0); jl_draw(); dump("e1b_charge.ppm");
  /* wizard: tap A assigns, hold A skips */
  jl_wz_start();
  CHECK(jl_wz_key(0x400,0x20000000u,1000)==0);          /* DOWN отложен */
  CHECK(jl_wz_val(0)==0);
  CHECK(jl_wz_key(0x400,0x04000000u,1100)==0);          /* короткий UP -> записано */
  CHECK(jl_wz_val(0)==0x400);
  CHECK(jl_wz_key(0x400,0x20000000u,2000)==0);          /* шаг 1 (DOWN): удержание */
  jl_wz_tick(2600); CHECK(jl_wz_progress()>40 && jl_wz_progress()<60);
  jl_draw(); dump("e2_wiz_hold.ppm");
  CHECK(jl_wz_val(1)==0);
  jl_wz_tick(3250); CHECK(jl_wz_active()); CHECK(jl_wz_progress()==0);
  CHECK(jl_wz_key(0x400,0x04000000u,3400)==0); CHECK(jl_wz_val(1)==0);   /* отпускание после пропуска ничего не пишет */
  CHECK(jl_wz_key(0x20,0x20000000u,3600)==0); CHECK(jl_wz_val(2)==0x20);  /* следующий шаг обычной кнопкой */
  /* RETURN один раз не пропускает */
  jl_wz_key(0x80,0x20000000u,4000); CHECK(jl_wz_val(3)==0); CHECK(jl_wz_active());
  jl_draw(); dump("e3_wiz.ppm");
  jl_draw_wait(3); dump("e4_wait.ppm");
  printf("fails=%d\n",fails); return fails?1:0;}
