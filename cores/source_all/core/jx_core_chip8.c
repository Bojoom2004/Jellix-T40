/* CHIP-8 core for Jellix. All mutable state is caller-owned. */
#include "jx_core.h"
#include "jx.h"
#include <string.h>

#define C8_RAM 4096
#define C8_FB  (64 * 32)
#define C8_STATE_MAGIC 0x43385331u

typedef struct {
    uint32_t magic;
    uint8_t ram[C8_RAM], v[16], sp, delay, sound; uint16_t stack[16];
    uint16_t pc, index, opcode;
    uint16_t fb[C8_FB]; uint8_t keys[16], waiting, wait_reg, halted;
    uint32_t rng, audio_phase; uint16_t audio_remaining, audio_frame_accum;
} c8_state;

static c8_state *g;
static const uint8_t font[80] = {
  0xF0,0x90,0x90,0x90,0xF0,0x20,0x60,0x20,0x20,0x70,
  0xF0,0x10,0xF0,0x80,0xF0,0xF0,0x10,0xF0,0x10,0xF0,
  0x90,0x90,0xF0,0x10,0x10,0xF0,0x80,0xF0,0x10,0xF0,
  0xF0,0x80,0xF0,0x90,0xF0,0xF0,0x10,0x20,0x40,0x40,
  0xF0,0x90,0xF0,0x90,0xF0,0xF0,0x90,0xF0,0x10,0xF0,
  0xF0,0x90,0xF0,0x90,0x90,0xE0,0x90,0xE0,0x90,0xE0,
  0xF0,0x80,0x80,0x80,0xF0,0xE0,0x90,0x90,0x90,0xE0,
  0xF0,0x80,0xF0,0x80,0xF0,0xF0,0x80,0xF0,0x80,0x80
};
static const jx_core_info info_data={"CHIP-8","ch8|chip8",64,32,60,8000,sizeof(c8_state)};
static const jx_core_info *c8_info(void){ return &info_data; }
static uint8_t rnd(void){ g->rng ^= g->rng<<13; g->rng ^= g->rng>>17; g->rng ^= g->rng<<5; return (uint8_t)g->rng; }
static int key_from_buttons(uint16_t b, uint8_t out[16]) {
    static const uint8_t bits[16]={JX_START,JX_UP,JX_RIGHT,JX_A,JX_LEFT,JX_B,JX_X,JX_L1,JX_DOWN,JX_Y,JX_R1,JX_L2,JX_R2,JX_SELECT,JX_VOLUP,JX_VOLDN};
    unsigned i; int any=0;
    for(i=0;i<16;i++){ out[i]=(uint8_t)((b & JX_BIT(bits[i]))!=0); if(out[i]) any=1; }
    return any;
}
static int c8_init(const jx_core_env *env,void *mem,size_t n){
    (void)env; if(!mem || n<sizeof(c8_state)) return -1;
    g=(c8_state*)mem; memset(g,0,sizeof(*g)); g->magic=C8_STATE_MAGIC; g->rng=0x6D2B79F5u; return 0;
}
static int c8_load(const uint8_t *rom,size_t n,const char *path){
    (void)path; if(!g || g->magic!=C8_STATE_MAGIC || !rom || n==0 || n>C8_RAM-0x200) return -1;
    memset(g->ram,0,sizeof(g->ram)); memcpy(g->ram+0x50,font,sizeof(font)); memcpy(g->ram+0x200,rom,n);
    memset(g->v,0,sizeof(g->v)); memset(g->fb,0,sizeof(g->fb)); memset(g->stack,0,sizeof(g->stack));
    g->pc=0x200; g->index=0; g->sp=0; g->delay=0; g->sound=0; g->waiting=0; g->halted=0; memset(g->keys,0,sizeof(g->keys)); g->audio_phase=0; return 0;
}
static void c8_reset(void){
    if(!g || g->magic!=C8_STATE_MAGIC) return;
    g->pc=0x200; g->index=0; g->sp=0; g->delay=0; g->sound=0; g->waiting=0; g->halted=0;
    g->rng=0x6D2B79F5u; g->audio_phase=0; memset(g->keys,0,sizeof(g->keys));
    memset(g->v,0,sizeof(g->v)); memset(g->fb,0,sizeof(g->fb)); memset(g->stack,0,sizeof(g->stack));
}
static void execute(uint16_t op){
    uint8_t x=(uint8_t)((op>>8)&15), y=(uint8_t)((op>>4)&15), kk=(uint8_t)op, n=(uint8_t)(op&15);
    uint16_t a=(uint16_t)(op&0xfff); uint8_t t;
    switch(op&0xF000){
    case 0x0000:
        if(op==0x00E0) memset(g->fb,0,sizeof(g->fb));
        else if(op==0x00EE){ if(g->sp==0){g->halted=1;break;} g->pc=g->stack[--g->sp]; }
        else g->halted=1;
        break;
    case 0x1000: g->pc=a; break;
    case 0x2000: if(g->sp>=16) g->halted=1; else {g->stack[g->sp++]=g->pc;g->pc=a;} break;
    case 0x3000: if(g->v[x]==kk) g->pc=(uint16_t)(g->pc+2); break;
    case 0x4000: if(g->v[x]!=kk) g->pc=(uint16_t)(g->pc+2); break;
    case 0x5000: if(n==0 && g->v[x]==g->v[y]) g->pc=(uint16_t)(g->pc+2); break;
    case 0x6000: g->v[x]=kk; break;
    case 0x7000: g->v[x]=(uint8_t)(g->v[x]+kk); break;
    case 0x8000:
        switch(n){
        case 0:g->v[x]=g->v[y];break; case 1:g->v[x]|=g->v[y];break;
        case 2:g->v[x]&=g->v[y];break; case 3:g->v[x]^=g->v[y];break;
        case 4:t=(uint8_t)(g->v[x]+g->v[y]);g->v[15]=(uint8_t)(t<g->v[x]);g->v[x]=t;break;
        case 5:t=g->v[x];g->v[15]=(uint8_t)(t>=g->v[y]);g->v[x]=(uint8_t)(t-g->v[y]);break;
        case 6:g->v[15]=(uint8_t)(g->v[x]&1);g->v[x]>>=1;break;
        case 7:t=g->v[y];g->v[15]=(uint8_t)(t>=g->v[x]);g->v[x]=(uint8_t)(t-g->v[x]);break;
        case 0xE:g->v[15]=(uint8_t)(g->v[x]>>7);g->v[x]<<=1;break; default:break;
        } break;
    case 0x9000: if(n==0 && g->v[x]!=g->v[y]) g->pc=(uint16_t)(g->pc+2); break;
    case 0xA000: g->index=a; break;
    case 0xB000: g->pc=(uint16_t)(a+g->v[0]); break;
    case 0xC000: g->v[x]=(uint8_t)(rnd()&kk); break;
    case 0xD000:{
        unsigned row,col; uint8_t collision=0; unsigned height=n;
        if(height==0) break;
        for(row=0;row<height;row++){
            uint8_t bits;
            if((uint32_t)g->index+row>=C8_RAM){g->halted=1;break;}
            bits=g->ram[g->index+row];
            for(col=0;col<8;col++) if(bits&(0x80u>>col)){
                unsigned xx=(g->v[x]+col)%64, yy=(g->v[y]+row)%32, pos=yy*64+xx;
                if(g->fb[pos]) collision=1;
                g->fb[pos]=g->fb[pos]?0:0xFFFFu;
            }
        } g->v[15]=collision; break;
    }
    case 0xE000:
        if(kk==0x9E){if(g->v[x]<16 && g->keys[g->v[x]])g->pc=(uint16_t)(g->pc+2);}
        else if(kk==0xA1){if(g->v[x]>=16 || !g->keys[g->v[x]])g->pc=(uint16_t)(g->pc+2);}
        break;
    case 0xF000:
        switch(kk){
        case 0x07:g->v[x]=g->delay;break; case 0x0A:g->waiting=1;g->wait_reg=x;break;
        case 0x15:g->delay=g->v[x];break; case 0x18:g->sound=g->v[x];break;
        case 0x1E:g->index=(uint16_t)(g->index+g->v[x]);break;
        case 0x29:g->index=(uint16_t)(0x50+(g->v[x]&15)*5);break;
        case 0x33:
            if((uint32_t)g->index+2>=C8_RAM)g->halted=1;
            else {g->ram[g->index]=(uint8_t)(g->v[x]/100);g->ram[g->index+1]=(uint8_t)((g->v[x]/10)%10);g->ram[g->index+2]=(uint8_t)(g->v[x]%10);} break;
        case 0x55: if((uint32_t)g->index+x>=C8_RAM)g->halted=1;else for(t=0;t<=x;t++)g->ram[g->index+t]=g->v[t];break;
        case 0x65: if((uint32_t)g->index+x>=C8_RAM)g->halted=1;else for(t=0;t<=x;t++)g->v[t]=g->ram[g->index+t];break;
        default:break;
        } break;
    }
}
static void c8_run(uint16_t buttons){
    unsigned i; if(!g || g->magic!=C8_STATE_MAGIC) return;
    g->audio_frame_accum = (uint16_t)(g->audio_frame_accum + 8000u);
    g->audio_remaining = (uint16_t)(g->audio_frame_accum / 60u);
    g->audio_frame_accum = (uint16_t)(g->audio_frame_accum % 60u);
    if(g->halted) { g->sound = 0; return; }
    key_from_buttons(buttons,g->keys);
    if(g->waiting){ for(i=0;i<16;i++) if(g->keys[i]){g->v[g->wait_reg]=(uint8_t)i;g->waiting=0;break;} }
    for(i=0;i<10 && !g->halted && !g->waiting;i++){
        if(g->pc>=C8_RAM-1){g->halted=1;break;}
        g->opcode=(uint16_t)(((uint16_t)g->ram[g->pc]<<8)|g->ram[g->pc+1]);g->pc=(uint16_t)(g->pc+2);execute(g->opcode);
    }
    if(g->delay) --g->delay;
    if(g->sound) --g->sound;
}
static const uint16_t *c8_video(int *w,int *h,int *stride){
    if(w)*w=64;
    if(h)*h=32;
    if(stride)*stride=64;
    return (g && g->magic==C8_STATE_MAGIC)?g->fb:0;
}
static size_t c8_audio(int16_t *out,size_t cap){
    size_t i,n; if(!g || !out)return 0;
    n = g->audio_remaining; if(n > cap) n = cap;
    for(i=0;i<n;i++){int16_t s=0;if(g->sound){g->audio_phase+=800u;if(g->audio_phase>=8000u)g->audio_phase-=8000u;s=(g->audio_phase<4000u)?5000:-5000;}out[i*2]=s;out[i*2+1]=s;}
    g->audio_remaining = (uint16_t)(g->audio_remaining - n);
    return n;
}
static size_t c8_state_size(void){return g?sizeof(*g):0;}
static int c8_state_save(uint8_t *b,size_t cap){if(!g||!b||cap<sizeof(*g))return -1;memcpy(b,g,sizeof(*g));return 0;}
static int c8_state_load(const uint8_t *b,size_t n){if(!g||!b||n!=sizeof(*g))return -1;if(((const c8_state*)b)->magic!=C8_STATE_MAGIC || ((const c8_state*)b)->pc>=C8_RAM || ((const c8_state*)b)->index>=C8_RAM || ((const c8_state*)b)->sp>16 || ((const c8_state*)b)->wait_reg>=16 || ((const c8_state*)b)->audio_phase>=8000u || ((const c8_state*)b)->audio_remaining>134u || ((const c8_state*)b)->audio_frame_accum>=60u)return -1;memcpy(g,b,sizeof(*g));return 0;}
static void c8_unload(void){g=0;}
static const jx_core_api api={JX_CORE_API_VERSION,c8_info,c8_init,c8_load,c8_reset,c8_run,c8_video,c8_audio,c8_state_size,c8_state_save,c8_state_load,c8_unload};
const jx_core_api *jx_core_get_api(void){return &api;}

/* Actions .so contract: entry point and explicit dynamic export table. */
#ifdef JX_CORE_BUILD_SO
#include <ucos/dlfcn.h>
__attribute__((section(".init"), used)) void _init(void) { }
__attribute__((section(".fini"), used)) void _fini(void) { }
DL_EXPORT_SYMBOL(jx_core_get_api)
#endif
