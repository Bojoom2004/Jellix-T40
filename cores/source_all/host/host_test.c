#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "../ui/jlxl_ui.h"
#include "../ui/jlxl_core.h"
static uint16_t px[480*320]; static jx_fb fb={px,480,320,480};
static void dump(const char*n){FILE*f=fopen(n,"wb");fprintf(f,"P6\n480 320\n255\n");for(int i=0;i<480*320;i++){unsigned c=px[i];fputc(((c>>11)&31)*255/31,f);fputc(((c>>5)&63)*255/63,f);fputc((c&31)*255/31,f);}fclose(f);}
static void lg(const char*s){printf("LOG: %s\n",s);}
static jl_launch L;
static int K(int k){return jl_key(k,&L);}
static void KN(int k,int n){while(n--)K(k);}
static void shot(const char*n){jl_draw();dump(n);}
int main(int argc,char**argv){
  jl_set_logger(lg); jl_init(argv[1],&fb); jl_res_try(); jl_start(); jl_log_header();
  shot("t01_home.ppm");
  K(JK_PGUP); KN(JK_RIGHT,2); K(JK_OK); KN(JK_DOWN,10); shot("t02_cover.ppm");
  K(JK_MENU); K(JK_DOWN); K(JK_DOWN); K(JK_OK); shot("t03_slots.ppm"); K(JK_RIGHT); K(JK_RIGHT); shot("t03b_slots.ppm"); K(JK_BACK);
  K(JK_FAV); shot("t04_fav.ppm");
  int r=K(JK_OK); printf("launch r=%d path=%s arg=%s\n",r,L.path,L.arg);
  K(JK_BACK); K(JK_PGUP); K(JK_OK); shot("t05_fav_list.ppm"); K(JK_BACK);
  K(JK_RIGHT); K(JK_OK); shot("t06_recent.ppm"); K(JK_BACK);
  /* файлы */
  K(JK_PGUP); KN(JK_RIGHT,7); K(JK_OK); KN(JK_DOWN,3); K(JK_OK); shot("t07_hex.ppm"); K(JK_RIGHT); shot("t07_hex2.ppm"); K(JK_BACK);
  K(JK_DOWN); K(JK_OK); shot("t07_text.ppm"); K(JK_BACK);
  K(JK_UP); K(JK_UP); K(JK_UP); K(JK_UP); K(JK_OK); KN(JK_DOWN,7); K(JK_OK); K(JK_DOWN); K(JK_OK); K(JK_DOWN); K(JK_OK); shot("t07_img.ppm"); K(JK_BACK);
  KN(JK_PGDN,1); shot("t07_lst.ppm");
  K(JK_BACK); K(JK_BACK); K(JK_BACK); K(JK_PGUP);
  /* настройки */
  KN(JK_RIGHT,9); K(JK_OK); shot("t08_settings.ppm");
  KN(JK_DOWN,1); K(JK_RIGHT); shot("t09_theme_midnight.ppm");
  K(JK_RIGHT); K(JK_RIGHT); shot("t09b_theme_rose.ppm"); K(JK_RIGHT); shot("t09c_theme_light.ppm"); K(JK_RIGHT); K(JK_RIGHT); 
  KN(JK_DOWN,9); shot("t10_settings_emu.ppm"); K(JK_OK); shot("t11_emus.ppm");
  KN(JK_DOWN,3); K(JK_PGDN); K(JK_OK); shot("t12_emus_sfc.ppm"); K(JK_BACK);
  KN(JK_DOWN,1); K(JK_OK); shot("t13_backup_toast.ppm");
  K(JK_DOWN); K(JK_OK); shot("t14_restore.ppm"); K(JK_OK); shot("t15_restore_dlg.ppm");
  K(JK_BACK); K(JK_BACK); K(JK_BACK); KN(JK_DOWN,1); K(JK_OK); shot("t16_about.ppm");
  K(JK_BACK); K(JK_BACK);
  return 0;
}
