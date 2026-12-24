#include <stdio.h>
#include "../ui/jlxl_ui.h"
#include "../ui/jlxl_core.h"
static uint16_t px[480*320]; static jx_fb fb={px,480,320,480};
int main(int c,char**v){ jl_init(v[1],&fb); jl_res_try(); jl_start(); jl_first_run(NULL);
  uint32_t k[]={0x10,0x20,0x100,0x200,0x400,0x800,0x2000,0x1000};
  for(int i=0;i<8;i++) jl_wz_feed(k[i]);
  printf("L1 dup try: %d\n", jl_wz_feed(0x100)); jl_draw();   /* занято LEFT */
  printf("second: %d\n", jl_wz_feed(0x100));                   /* забрали */
  jl_wz_feed(0x2); jl_wz_feed(0x8); jl_wz_feed(0x4); jl_wz_feed(0x40); jl_wz_feed(0x1);
  /* теперь переспросит LEFT */
  int r=jl_wz_feed(0x200); printf("after dup RIGHT? r=%d\n",r);
  r=jl_wz_feed(0x11); printf("final r=%d active=%d\n",r,jl_wz_active());
  for(int i=0;i<jl_wz_n();i++) printf("%s=0x%x ",jl_wz_btn(i),jl_wz_val(i)); puts(""); return 0;}
