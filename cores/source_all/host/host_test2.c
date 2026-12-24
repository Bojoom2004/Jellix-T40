#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "../ui/jlxl_ui.h"
#include "../ui/jlxl_core.h"
static uint16_t px[480*320]; static jx_fb fb={px,480,320,480};
static void dump(const char*n){FILE*f=fopen(n,"wb");fprintf(f,"P6\n480 320\n255\n");for(int i=0;i<480*320;i++){unsigned c=px[i];fputc(((c>>11)&31)*255/31,f);fputc(((c>>5)&63)*255/63,f);fputc((c&31)*255/31,f);}fclose(f);}
static void lg(const char*s){printf("LOG: %s\n",s);}
static void hw(int b,int v){printf("HW b=%d v=%d\n",b,v);}
static jl_launch L;
static int K(int k){return jl_key(k,&L);}
static void KN(int k,int n){while(n--)K(k);}
static void shot(const char*n){jl_draw();dump(n);}
int main(int argc,char**argv){
  jl_set_logger(lg); jl_set_hw(hw); jl_init(argv[1],&fb); jl_res_try(); jl_start();
  int fr=jl_first_run(&L); printf("firstrun=%d path=%s\n",fr,L.path);
  shot("u01_home.ppm");
  K(JK_UP); shot("u02_panel.ppm"); K(JK_RIGHT);K(JK_RIGHT); K(JK_DOWN); KN(JK_LEFT,3); shot("u03_panel2.ppm"); K(JK_BACK);
  /* приложения */
  K(JK_PGUP); KN(JK_RIGHT,8); K(JK_OK); shot("u04_apps.ppm");
  KN(JK_DOWN,5); K(JK_OK); shot("u05_help.ppm");
  return 0;
}
