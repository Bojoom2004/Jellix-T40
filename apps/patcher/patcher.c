#include "include_case.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <stdint.h>
#include <errno.h>
#include <fcntl.h>
#include <unistd.h>
#include <dirent.h>
#include <stat.h>
#include <sys/types.h>
#include "act_libs.h"
#include "act_font5x7.h"
#define W 480
#define H 320
#define BUF 65536
#define LIMIT (4u*1024u*1024u)
#define PC 512
#define OLD "/mnt/diska/apps/launcher/launcher.app"
#define NEW "/mnt/card/jellix/launcher.app"
#define MAN "/mnt/diska/apps/manager/manager.app"
#define BD "/mnt/card/bekp"
#define BDISKA "/mnt/card/bekp/diska"
#define BM "/mnt/card/bekp/manager.app.bak"
static char io[BUF]; static unsigned short fb[W*H]; static int win,dc,choice,quit;
static void ui(const char*a,const char*b,const char*c,const char*d){act_canvas v;v.px=fb;v.w=W;v.h=H;memset(fb,0,sizeof fb);act_cv_text(&v,16,24,3,ACT_RGB565(255,255,255),"JELLIX MANAGER PATCHER");act_cv_text(&v,16,90,2,ACT_RGB565(150,230,170),a);act_cv_text(&v,16,132,2,ACT_RGB565(230,230,230),b);act_cv_text(&v,16,172,2,ACT_RGB565(230,230,230),c);act_cv_text(&v,16,245,2,ACT_RGB565(255,220,100),d);if(dc){gui_dc_draw_bitmap_ext(dc,(unsigned char*)fb,0,0,W,H,2);gui_screen_update();}}
static int join(char*o,size_t n,const char*a,const char*b){int k=snprintf(o,n,"%s/%s",a,b);if(k<0||(size_t)k>=n){errno=ENAMETOOLONG;perror("path");return -1;}return 0;}
static int wrall(int f,const void*v,size_t n){const char*p=v;while(n){ssize_t k=write(f,p,n);if(k<0){if(errno==EINTR)continue;return -1;}if(!k){errno=EIO;return -1;}p+=k;n-=k;}return 0;}
static int cpfile(const char*a,const char*b){int x=open(a,O_RDONLY),y=-1,r=-1;ssize_t n;if(x<0){perror(a);return -1;}y=open(b,O_WRONLY|O_CREAT|O_TRUNC,0644);if(y<0){perror(b);goto out;}for(;;){n=read(x,io,sizeof io);if(n<0){if(errno==EINTR)continue;perror(a);goto out;}if(!n)break;if(wrall(y,io,(size_t)n)){perror(b);goto out;}}r=0;out:close(x);if(y>=0&&close(y))r=-1;return r;}
static int cpdir(const char*a,const char*b){DIR*d;struct dirent*e;struct stat st;char x[PC],y[PC];if(mkdir(b,0755)&&errno!=EEXIST){perror(b);return -1;}d=opendir(a);if(!d){perror(a);return -1;}while((e=readdir(d))){if(!strcmp(e->d_name,".")||!strcmp(e->d_name,".."))continue;if(join(x,sizeof x,a,e->d_name)||join(y,sizeof y,b,e->d_name)){closedir(d);return -1;}if(stat(x,&st)){perror(x);closedir(d);return -1;}if(S_ISDIR(st.st_mode)){if(cpdir(x,y)){closedir(d);return -1;}}else if(S_ISREG(st.st_mode)){if(cpfile(x,y)){closedir(d);return -1;}}else{fprintf(stderr,"unsupported file type: %s\n",x);closedir(d);errno=ENOTSUP;return -1;}}closedir(d);return 0;}
static int rm_tree(const char*p){DIR*d=opendir(p);struct dirent*e;struct stat st;char q[PC];if(!d){perror(p);return -1;}while((e=readdir(d))){if(!strcmp(e->d_name,".")||!strcmp(e->d_name,".."))continue;if(join(q,sizeof q,p,e->d_name)){closedir(d);return -1;}if(stat(q,&st)){perror(q);closedir(d);return -1;}if(S_ISDIR(st.st_mode)){if(rm_tree(q)){closedir(d);return -1;}}else if(S_ISREG(st.st_mode)){if(unlink(q)){perror(q);closedir(d);return -1;}}else{closedir(d);errno=ENOTSUP;return -1;}}closedir(d);if(rmdir(p)){perror(p);return -1;}return 0;}
static long findstr(const unsigned char*p,size_t n,const unsigned char*q,size_t m){size_t i;if(n<m)return -1;for(i=0;i<=n-m;i++)if(!memcmp(p+i,q,m))return (long)i;return -1;}
static int patch(void){int f=-1,r=-1;struct stat st;unsigned char*p=0;size_t n,off=0,on=sizeof OLD,nn=sizeof NEW;ssize_t k;long at;f=open(MAN,O_RDONLY);if(f<0){perror(MAN);goto done;}if(fstat(f,&st)||!S_ISREG(st.st_mode)||st.st_size<=0||(unsigned long)st.st_size>LIMIT){errno=EFBIG;perror("manager size");goto done;}n=(size_t)st.st_size;p=malloc(n);if(!p){perror("malloc");goto done;}while(off<n){k=read(f,p+off,n-off);if(k<0){if(errno==EINTR)continue;perror("read");goto done;}if(!k){errno=EIO;goto done;}off+=(size_t)k;}close(f);f=-1;at=findstr(p,n,(const unsigned char*)OLD,on);if(at<0){fprintf(stderr,"target string absent\n");goto done;}if(nn>on){errno=EOVERFLOW;goto done;}memset(p+at,0,on);memcpy(p+at,NEW,nn);f=open(MAN,O_WRONLY|O_TRUNC);if(f<0){perror("patch open");goto done;}if(wrall(f,p,n)){perror("patch write");goto done;}r=0;done:if(f>=0)close(f);free(p);return r;}
static int backup_patch(void){if(mkdir(BD,0755)&&errno!=EEXIST){perror(BD);return -1;}if(cpdir("/mnt/diska",BDISKA)){rm_tree(BD);return -1;}if(cpfile(MAN,BM))return -1;return patch();}
static int restore(void){struct stat st;if(stat(BM,&st)||!S_ISREG(st.st_mode)){fprintf(stderr,"manager backup missing\n");return -1;}return cpfile(BM,MAN);}
static void key_cb(gui_wm_message_t*m){if(m->msgid==WM_MSG_KEY){key_event_t*k=(key_event_t*)m->data.p;if(k&&(k->type==KEY_TYPE_DOWN||k->type==KEY_TYPE_SHORT_UP)){if(k->val==KEY_OK)choice=1;else if(k->val==KEY_RETURN)choice=2;}}else gui_wm_default_callback(m);}
static int sys_cb(msg_apps_t*m){if((int)m->type==MSG_APP_QUIT){msg_reply_t r;memset(&r,0,sizeof r);r.type=MSG_REPLY_SUCCESS;reply_sync_msg(&r);quit=1;exit_msg_loop();}return 0;}
static void waitmsg(void){msg_apps_t m;while(!quit&&get_msg(&m))dispatch_msg(&m);}
int main(int argc,const char**argv){struct stat st;int has;(void)argv;if(!act_lib_init(NULL)){act_lib_deinit();return 1;}applib_init(argc,argv,APP_TYPE_GUI);win=gui_wm_create_window(0,0,W,H,WM_CREATE_SHOW,key_cb,0);if(win){gui_wm_set_focus(win);dc=gui_dc_get((unsigned short)win);}register_sys_dispatcher((sys_msg_proc)sys_cb);has=(stat(BD,&st)==0&&S_ISDIR(st.st_mode));if(!has){ui("BACKING UP /mnt/diska","Copying files, then patching","Do not power off","Please wait");if(!backup_patch())ui("PATCH COMPLETE","Backup saved: /mnt/card/bekp","manager.app patched","Restart manager to test");else ui("PATCH FAILED","Backup may be incomplete","Do not delete /mnt/card/bekp","See diagnostics");waitmsg();}else{ui("RESTORING ORIGINAL","Restoring manager.app","Please wait","");if(restore()){ui("RESTORE FAILED","Backup retained","Check /mnt/card/bekp","");waitmsg();}else{choice=0;ui("MANAGER RESTORED","Delete backup folder?","A = YES     B = NO","Choose with A or B");while(!choice&&!quit){msg_apps_t m;if(!get_msg(&m))break;dispatch_msg(&m);}if(choice==1){if(!rm_tree(BD))ui("RESTORED","Backup deleted","Original manager restored","");else ui("RESTORED","Backup deletion failed","Backup retained","");}else ui("RESTORED","Backup retained","Original manager restored","");waitmsg();}}unregister_sys_dispatcher();if(win)gui_wm_delete_window(win);applib_quit();act_lib_deinit();return 0;}
