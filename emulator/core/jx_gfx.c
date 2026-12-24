#include "jx_gfx.h"

static inline uint16_t rd16(const uint8_t *p){ return (uint16_t)(p[0] | (p[1] << 8)); }

int jx_img_parse(const uint8_t *b, size_t size, jx_img *o){
    if(size<12 || b[0]!='J'||b[1]!='X'||b[2]!='I'||b[3]!='1') return -1;
    int w=rd16(b+4), h=rd16(b+6), fl=b[8];
    if(w<=0||h<=0) return -1;
    size_t need=12+(size_t)w*h*2+((fl&1)?(size_t)w*h:0);
    if(size!=need) return -1;
    o->w=w; o->h=h; o->px=b+12; o->a=(fl&1)?b+12+(size_t)w*h*2:NULL;
    return 0;
}

int jx_font_parse(const uint8_t *b, size_t size, jx_font *f){
    if(size<16 || b[0]!='J'||b[1]!='X'||b[2]!='F'||b[3]!='1') return -1;
    f->line_h=rd16(b+4); f->base=rd16(b+6); f->n=rd16(b+8); f->aw=rd16(b+10); f->ah=rd16(b+12);
    size_t need=16+(size_t)f->n*12+(size_t)f->aw*f->ah;
    if(f->n<=0||size!=need) return -1;
    f->chars=b+16; f->atlas=b+16+(size_t)f->n*12;
    return 0;
}

uint16_t jx_mix565(uint16_t d, uint16_t s, uint8_t a){
    uint32_t dr=(d>>11)&31, dg=(d>>5)&63, db=d&31;
    uint32_t sr=(s>>11)&31, sg=(s>>5)&63, sb=s&31;
    uint32_t ia=255u-a;
    uint32_t tr=sr*a+dr*ia+128u, tg=sg*a+dg*ia+128u, tb=sb*a+db*ia+128u;   /* деление на 255 без div */
    uint32_t r=(tr+(tr>>8))>>8, g=(tg+(tg>>8))>>8, bl=(tb+(tb>>8))>>8;
    return (uint16_t)((r<<11)|(g<<5)|bl);
}

void jx_fill(jx_fb *fb,int x,int y,int w,int h,uint16_t c){
    int x0=x<0?0:x, y0=y<0?0:y, x1=x+w>fb->w?fb->w:x+w, y1=y+h>fb->h?fb->h:y+h;
    if(x0>=x1||y0>=y1) return;
    if((fb->stride&1)||(((size_t)fb->px)&3u)){
        for(int yy=y0;yy<y1;yy++){ uint16_t *r=fb->px+(size_t)yy*fb->stride; for(int xx=x0;xx<x1;xx++) r[xx]=c; }
        return;
    }
    {
        uint32_t c2=((uint32_t)c<<16)|c;
        for(int yy=y0;yy<y1;yy++){
            uint16_t *r=fb->px+(size_t)yy*fb->stride; int xx=x0;
            if(xx&1) r[xx++]=c;
            { int n=(x1-xx)>>1; uint32_t *q=(uint32_t*)(r+xx); for(int i=0;i<n;i++) q[i]=c2; xx+=n*2; }
            if(xx<x1) r[xx]=c;
        }
    }
}

void jx_blit(jx_fb *fb,const jx_img *im,int x,int y){
    int x0=x<0?0:x, y0=y<0?0:y, x1=x+im->w>fb->w?fb->w:x+im->w, y1=y+im->h>fb->h?fb->h:y+im->h;
    for(int yy=y0;yy<y1;yy++){
        uint16_t *d=fb->px+(size_t)yy*fb->stride;
        size_t so=(size_t)(yy-y)*im->w;
        for(int xx=x0;xx<x1;xx++){
            size_t i=so+(size_t)(xx-x);
            uint16_t s=rd16(im->px+2*i);
            if(!im->a) d[xx]=s;
            else { uint8_t a=im->a[i]; if(a==255) d[xx]=s; else if(a) d[xx]=jx_mix565(d[xx],s,a); }
        }
    }
}

static int utf8_next(const char **p){
    const unsigned char *s=(const unsigned char*)*p; int c=s[0];
    if(c==0) return 0;
    if(c<0x80){ *p+=1; return c; }
    if((c&0xE0)==0xC0 && (s[1]&0xC0)==0x80){ *p+=2; return ((c&0x1F)<<6)|(s[1]&0x3F); }
    if((c&0xF0)==0xE0 && (s[1]&0xC0)==0x80 && (s[2]&0xC0)==0x80){ *p+=3; return ((c&0x0F)<<12)|((s[1]&0x3F)<<6)|(s[2]&0x3F); }
    *p+=1; return '?';
}
static const uint8_t *glyph(const jx_font *f,int id){
    int lo=0, hi=f->n-1;
    while(lo<=hi){ int m=(lo+hi)/2; const uint8_t *g=f->chars+m*12; int gid=rd16(g);
        if(gid==id) return g;
        if(gid<id) lo=m+1; else hi=m-1; }
    return NULL;
}
/* Знаки, которых нет в растровом шрифте (дефис, подчёркивание, + = < > [ ] * #): рисуются линиями по размерам
 * прописной «H» этого шрифта, поэтому стоят на той же базовой линии и в том же росте, что и буквы. */
static int norm_cp(int c){
    switch(c){ case 0x2018: case 0x2019: return '\''; case 0x201C: case 0x201D: case 0xAB: case 0xBB: return '"';
        case 0x2013: case 0x2014: case 0x2212: return '-'; case 0x2026: return '.'; case 0xA0: return ' '; }
    return c;
}
static int next_cp(const char **p){ return norm_cp(utf8_next(p)); }
static int is_proc(int c){ return c=='-'||c=='_'||c=='+'||c=='='||c=='<'||c=='>'||c=='['||c==']'||c=='*'||c=='#'; }
static int cap_box(const jx_font *f,int *top,int *h,int *w,int *xa){
    static const jx_font *cf=NULL; static int ctop,chh,cw,cxa,cret;
    if(cf==f){ *top=ctop; *h=chh; *w=cw; *xa=cxa; return cret; }
    {
    const uint8_t *g=glyph(f,'H'); int ret=1;
    if(!g){ *top=0; *h=f->line_h*2/3; *w=f->line_h/2; *xa=*w+2; ret=0; }
    else {
        int gx=rd16(g+2), gy=rd16(g+4), gw=g[6], gh=g[7], yo=(int8_t)g[9], t=-1, b=-1;
        for(int j=0;j<gh;j++){ int solid=0;
            for(int k=0;k<gw;k++) if(f->atlas[(size_t)(gy+j)*f->aw+gx+k]>128){ solid=1; break; }
            if(solid){ if(t<0) t=j; b=j; } }
        if(t<0){ t=0; b=gh-1; }
        *top=yo+t; *h=b-t+1; *w=gw; *xa=g[10];
    }
    cf=f; ctop=*top; chh=*h; cw=*w; cxa=*xa; cret=ret; return ret;
    }
}
static int proc_adv(const jx_font *f){ int t,h,w,xa; cap_box(f,&t,&h,&w,&xa); return xa; }
static void bar_fill(jx_fb *fb,int x,int y,int w,int h,uint16_t c){ jx_fill(fb,x,y,w,h,c); }
static void proc_draw(jx_fb *fb,const jx_font *f,int x,int y,uint16_t col,int c){
    int top,ch,w,xa; cap_box(f,&top,&ch,&w,&xa);
    int t=ch>=12?2:1, x0=x+2, ww=w-3, ct=y+top, mid=ct+ch/2-t/2, i;
    if(ww<3) ww=3;
    switch(c){
    case '-': bar_fill(fb,x0,mid,ww,t,col); break;
    case '_': bar_fill(fb,x+1,ct+ch+1,w-1,t,col); break;
    case '+': case '*': bar_fill(fb,x0,mid,ww,t,col); bar_fill(fb,x0+ww/2-t/2,ct+ch/4,t,ch/2+1,col); break;
    case '=': bar_fill(fb,x0,ct+ch/3-t/2,ww,t,col); bar_fill(fb,x0,ct+(2*ch)/3-t/2,ww,t,col); break;
    case '<': case '>': {
        int half=ch/2, ymid=ct+ch/2; if(half<1) half=1;
        for(i=0;i<=half;i++){
            int dx=i*(ww-1)/half, xx=(c=='<')?x0+dx:x0+ww-1-dx;
            jx_fill(fb,xx,ymid-i,t,1,col);
            jx_fill(fb,xx,ymid+i,t,1,col);
        }
        break; }
    case '[': case ']': { int vx=(c=='[')?x0:x0+ww-t; bar_fill(fb,vx,ct,t,ch,col);
        bar_fill(fb,(c=='[')?x0:x0+ww/2,ct,ww/2+1,t,col); bar_fill(fb,(c=='[')?x0:x0+ww/2,ct+ch-t,ww/2+1,t,col); break; }
    case '#': bar_fill(fb,x0+ww/3-t/2,ct,t,ch,col); bar_fill(fb,x0+(2*ww)/3-t/2,ct,t,ch,col);
        bar_fill(fb,x0,ct+ch/3-t/2,ww,t,col); bar_fill(fb,x0,ct+(2*ch)/3-t/2,ww,t,col); break;
    }
}
static int cp_adv(const jx_font *f,int c){
    const uint8_t *g=glyph(f,c);
    if(g) return g[10];
    if(is_proc(c)) return proc_adv(f);
    return 0;   /* неизвестный знак не рисуем и не занимает места */
}

int jx_text_width(const jx_font *f,const char *s){
    int w=0, c;
    while((c=next_cp(&s))) w+=cp_adv(f,c);
    return w;
}
int jx_text(jx_fb *fb,const jx_font *f,int x,int y,uint16_t col,const char *s){
    int c;
    while((c=next_cp(&s))){
        const uint8_t *g=glyph(f,c);
        if(!g && is_proc(c)){ proc_draw(fb,f,x,y,col,c); x+=proc_adv(f); continue; }
        if(!g) continue;
        int gx=rd16(g+2), gy=rd16(g+4), gw=g[6], gh=g[7], xo=(int8_t)g[8], yo=(int8_t)g[9], xa=g[10];
        for(int j=0;j<gh;j++){
            int py=y+yo+j; if(py<0||py>=fb->h) continue;
            uint16_t *d=fb->px+(size_t)py*fb->stride;
            for(int i=0;i<gw;i++){
                int px=x+xo+i; if(px<0||px>=fb->w) continue;
                uint8_t a=f->atlas[(size_t)(gy+j)*f->aw+gx+i];
                if(a==255) d[px]=col; else if(a) d[px]=jx_mix565(d[px],col,a);
            }
        }
        x+=xa;
    }
    return x;
}

static int in_rr(int px,int py,int w,int h,int r){
    if(px<0||py<0||px>=w||py>=h) return 0;
    if(r<=0) return 1;
    int cx=px<r?r-1-px:(px>=w-r?px-(w-r):-1);       /* расстояние до центра угла по x и y */
    int cy=py<r?r-1-py:(py>=h-r?py-(h-r):-1);
    if(cx<0||cy<0) return 1;
    return cx*cx+cy*cy<=(r-1)*(r-1)+(r-1);          /* для r=3: срезает угловой пиксель и часть соседних */
}
void jx_rrect_old(jx_fb *fb,int x,int y,int w,int h,int r,uint16_t fill,uint16_t border){
    for(int j=0;j<h;j++){
        int py=y+j; if(py<0||py>=fb->h) continue;
        uint16_t *d=fb->px+(size_t)py*fb->stride;
        for(int i=0;i<w;i++){
            int px=x+i; if(px<0||px>=fb->w) continue;
            if(!in_rr(i,j,w,h,r)) continue;
            int inner=(border!=fill)? in_rr(i-1,j-1,w-2,h-2,r>0?r-1:0) : 1;
            d[px]=inner?fill:border;
        }
    }
}
static int rr_cut(int j,int h,int r){
    int dj,need,lim,cut=0;
    if(r<=0) return 0;
    dj=(j<r)?j:(j>=h-r?h-1-j:-1);
    if(dj<0) return 0;
    need=(r-1-dj)*(r-1-dj); lim=(r-1)*(r-1)+(r-1);
    while(cut<r && cut*cut+need<=lim) cut++;
    return r-cut;
}
void jx_rrect(jx_fb *fb,int x,int y,int w,int h,int r,uint16_t fill,uint16_t border){
    int cutA[340], cutB[340], tab;
    if(w<=0||h<=0) return;
    tab=(h<=340 && r>=0 && w>=2*r+2 && h>=2*r+2);
    if(!tab){ jx_rrect_old(fb,x,y,w,h,r,fill,border); return; }
    for(int j=0;j<h;j++) cutA[j]=rr_cut(j,h,r);
    if(border!=fill){ int r2=r>0?r-1:0;
        for(int j=0;j<h;j++){ int ij=j-1; cutB[j]=(ij<0||ij>=h-2)?-1:rr_cut(ij,h-2,r2); } }
    for(int j=0;j<h;j++){
        int py=y+j, oa, ob, has_in, ib, ib2;
        uint16_t *d;
        if(py<0||py>=fb->h) continue;
        d=fb->px+(size_t)py*fb->stride;
        oa=cutA[j]; ob=w-oa; has_in=(border==fill)?0:(cutB[j]>=0);
        ib=has_in?cutB[j]+1:1; ib2=has_in?(w-2)-cutB[j]+1:0;
        if(border==fill){ ib=0; ib2=w; has_in=1; }
        for(int i=oa;i<ob;i++){
            int px=x+i, inner;
            if(px<0||px>=fb->w) continue;
            inner=has_in&&(i>=ib)&&(i<ib2);
            d[px]=inner?fill:border;
        }
    }
}
void jx_blit_scaled(jx_fb *fb,const uint16_t *src,int sw,int sh,int dx,int dy,int dw,int dh){
    static int16_t colT[1024];
    int tab;
    if(!src||sw<=0||sh<=0||dw<=0||dh<=0) return;
    tab=(dw<=1024 && sw<=32767);
    if(tab) for(int i=0;i<dw;i++) colT[i]=(int16_t)((i*sw)/dw);
    for(int j=0;j<dh;j++){
        int py=dy+j; if(py<0||py>=fb->h) continue;
        {
        const uint16_t *row=src+(size_t)((j*sh)/dh)*(size_t)sw;
        uint16_t *d=fb->px+(size_t)py*fb->stride;
        for(int i=0;i<dw;i++){ int px=dx+i; if(px<0||px>=fb->w) continue; d[px]=row[tab?colT[i]:((i*sw)/dw)]; }
        }
    }
}
int jx_text_fit(jx_fb *fb,const jx_font *f,int x,int y,uint16_t c,const char *s,int max_w){
    if(jx_text_width(f,s)<=max_w) return jx_text(fb,f,x,y,c,s);
    char buf[160]; size_t n=0; int w=0, dots=jx_text_width(f,"..");
    const char *p=s;
    while(*p){
        const char *q=p; int cp=next_cp(&q);
        int gw=cp_adv(f,cp);
        if(w+gw+dots>max_w || n+(size_t)(q-p)+3>sizeof buf) break;
        for(const char *t=p;t<q;t++) buf[n++]=*t;
        w+=gw; p=q;
    }
    buf[n++]='.'; buf[n++]='.'; buf[n]=0;
    return jx_text(fb,f,x,y,c,buf);
}
