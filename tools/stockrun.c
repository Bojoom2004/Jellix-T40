/* mipsrun — интерпретатор MIPS32r2 (без FPU) для запуска ядер Jellix (.so, статический ELF) на ПК.
 * Запуск: mipsrun core.so rom frames [out.ppm|-] [key=value ...]   (env: AUDIO_OUT=файл.raw, TOPN=число, MAXINS=предел)
 * Считает инструкции (по функциям из .symtab), хэш кадров (как в host_prof.c), пишет звук.            */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <stdint.h>
typedef uint32_t u32; typedef int32_t s32; typedef uint64_t u64; typedef int64_t s64; typedef uint8_t u8; typedef uint16_t u16;
static u8 *pg[1 << 20];
static inline u8 *PG(u32 a) { u8 *p = pg[a >> 12]; if (!p) p = pg[a >> 12] = calloc(1, 4096); return p + (a & 4095); }
static inline u32 rd32(u32 a) { if (a & 3) { fprintf(stderr, "невыровненный lw %08x\n", a); exit(3); } return *(u32 *)PG(a); }
static inline void wr32(u32 a, u32 v) { if (a & 3) { fprintf(stderr, "невыровненный sw %08x\n", a); exit(3); } *(u32 *)PG(a) = v; }
static inline u16 rd16(u32 a) { if (a & 1) { fprintf(stderr, "невыровненный lh %08x\n", a); exit(3); } return *(u16 *)PG(a); }
static inline void wr16(u32 a, u16 v) { if (a & 1) { fprintf(stderr, "невыровненный sh %08x\n", a); exit(3); } *(u16 *)PG(a) = v; }
static inline u8 rd8(u32 a) { return *PG(a); }
static inline void wr8(u32 a, u8 v) { *PG(a) = v; }
static void wrmem(u32 a, const void *s, size_t n) { const u8 *b = s; while (n--) wr8(a++, *b++); }
static void rdmem(void *d, u32 a, size_t n) { u8 *b = d; while (n--) *b++ = rd8(a++); }
static int g_hot; static u32 *pch; static u32 R[32], HI, LO, PC, NPC; static u64 ICNT, WCNT;
#define TRAP_BASE 0xFFFF0000u
/* профиль */
typedef struct { u32 addr, size; char name[64]; } Fn;
static Fn *fns; static int nfn; static u32 img_lo, img_hi; static u16 *fidx; static u64 *fprof, *fw;
static char *strpool;
static u32 sym_addr(const char *name) { return 0; }
static u32 *symaddr_tab; static char **symname_tab; static int nsym_all;
static u32 find_sym(const char *n) { for (int i = 0; i < nsym_all; i++) if (!strcmp(symname_tab[i], n)) return symaddr_tab[i]; return 0; }
static int load_elf(const char *path) {
    FILE *f = fopen(path, "rb"); if (!f) return -1; fseek(f, 0, SEEK_END); long sz = ftell(f); fseek(f, 0, SEEK_SET); u8 *d = malloc(sz); if (fread(d, 1, sz, f) != (size_t)sz) return -1; fclose(f);
    if (memcmp(d, "\x7f""ELF", 4) || d[4] != 1 || d[5] != 1) return -2;
    u32 phoff = *(u32 *)(d + 28), shoff = *(u32 *)(d + 32); u16 phnum = *(u16 *)(d + 44), shnum = *(u16 *)(d + 48), shent = *(u16 *)(d + 46);
    img_lo = 0xffffffff; img_hi = 0;
    for (int i = 0; i < phnum; i++) { u8 *p = d + phoff + i * 32; if (*(u32 *)p != 1) continue; u32 off = *(u32 *)(p + 4), va = *(u32 *)(p + 8), fs = *(u32 *)(p + 16), ms = *(u32 *)(p + 20); wrmem(va, d + off, fs); for (u32 k = fs; k < ms; k++) wr8(va + k, 0); if (va < img_lo) img_lo = va; if (va + ms > img_hi) img_hi = va + ms; }
    /* symtab */
    for (int i = 0; i < shnum; i++) { u8 *s = d + shoff + i * shent; if (*(u32 *)(s + 4) != 2) continue; u32 off = *(u32 *)(s + 16), size = *(u32 *)(s + 20), link = *(u32 *)(s + 24), ent = *(u32 *)(s + 36); u8 *ss = d + shoff + link * shent; u32 stro = *(u32 *)(ss + 16);
        int n = size / ent; symaddr_tab = malloc(n * 4); symname_tab = malloc(n * sizeof(char *)); fns = calloc(n, sizeof(Fn)); nsym_all = 0; nfn = 0;
        for (int k = 0; k < n; k++) { u8 *e = d + off + k * ent; u32 nm = *(u32 *)e, val = *(u32 *)(e + 4), sz2 = *(u32 *)(e + 8); u8 info = e[12]; const char *name = (char *)d + stro + nm; if (!*name) continue;
            symaddr_tab[nsym_all] = val; symname_tab[nsym_all++] = strdup(name);
            if ((info & 15) == 2 && sz2 > 0 && val >= img_lo && val < img_hi) { fns[nfn].addr = val; fns[nfn].size = sz2; strncpy(fns[nfn].name, name, 63); nfn++; } } }
    u32 words = (img_hi - img_lo) / 4 + 1; fidx = calloc(words, 2); fprof = calloc(nfn + 1, 8); fw = calloc(nfn + 1, 8);
    for (int i = 0; i < nfn; i++) { u32 a = fns[i].addr; for (u32 k = 0; k < fns[i].size / 4 && ((a - img_lo) / 4 + k) < words; k++) fidx[(a - img_lo) / 4 + k] = i + 1; }
    free(d); return 0;
}
/* ---- вызовы хоста ---- */
static void host_trap(u32 id) {
    if (id == 1) { char b[256]; u32 a = R[5], k = 0; while (k < 255 && rd8(a)) b[k++] = rd8(a++); b[k] = 0; fprintf(stderr, "[core log %d] %s\n", (int)R[4], b); }
    else { fprintf(stderr, "неизвестный вызов хоста %u\n", id); exit(4); }
}
static u32 lastj[16]; static int lj; static u64 MAXINS = 0; static int do_syscall(u32 cur);
#define SE16(x) ((s32)(int16_t)(x))
static int run_until_trap(void) {
    for (;;) {
        u32 cur = PC;
        if (cur >= TRAP_BASE) { if (cur == TRAP_BASE + 0xF000) return 0; host_trap((cur - TRAP_BASE) / 16); PC = R[31]; NPC = PC + 4; continue; }
        if (cur < 0x1000) { fprintf(stderr, "прыжок в NULL-область PC=%08x ra=%08x; последние переходы:", cur, R[31]); for (int q = 1; q <= 12; q++) fprintf(stderr, " %08x", lastj[(lj - q) & 15]); fprintf(stderr, "\n"); return -11; }
        if (cur & 3) { fprintf(stderr, "PC не выровнен %08x\n", cur); return -1; }
        u32 ins = rd32(cur); PC = NPC; NPC += 4; ICNT++;
        if (MAXINS && ICNT > MAXINS) { fprintf(stderr, "превышен предел инструкций\n"); return -2; }
        if (cur >= img_lo && cur < img_hi) { fprof[fidx[(cur - img_lo) >> 2]]++; if (g_hot) pch[(cur - img_lo) >> 2]++; }
        u32 op = ins >> 26, rs = (ins >> 21) & 31, rt = (ins >> 16) & 31, rd = (ins >> 11) & 31, sa = (ins >> 6) & 31, fn = ins & 63;
        s32 imm = SE16(ins); u32 uimm = ins & 0xffff;
        u32 tgt = cur + 4 + ((u32)imm << 2); int taken;
#define BR(cond) taken = (cond); if (taken) NPC = tgt;
#define BRL(cond) taken = (cond); if (taken) NPC = tgt; else { PC = cur + 8; NPC = cur + 12; }
        switch (op) {
        case 0:
            switch (fn) {
            case 0: R[rd] = R[rt] << sa; break;
            case 2: if (rs & 1) R[rd] = (R[rt] >> sa) | (R[rt] << ((32 - sa) & 31)); else R[rd] = R[rt] >> sa; break;
            case 3: R[rd] = (u32)((s32)R[rt] >> sa); break;
            case 4: R[rd] = R[rt] << (R[rs] & 31); break;
            case 6: { u32 n = R[rs] & 31; if (sa & 1) R[rd] = (R[rt] >> n) | (R[rt] << ((32 - n) & 31)); else R[rd] = R[rt] >> n; } break;
            case 7: R[rd] = (u32)((s32)R[rt] >> (R[rs] & 31)); break;
            case 8: NPC = R[rs]; lastj[lj++ & 15] = cur; break;
            case 9: { u32 t = R[rs]; R[rd] = cur + 8; NPC = t; lastj[lj++ & 15] = cur; } break;
            case 10: if (R[rt] == 0) R[rd] = R[rs]; break;
            case 11: if (R[rt] != 0) R[rd] = R[rs]; break;
            case 12: { int r_ = do_syscall(cur); if (r_) return r_; PC = R[31]; NPC = PC + 4; } break; case 13: fprintf(stderr, "break pc=%08x\n", cur); return -3;
            case 15: break;
            case 16: R[rd] = HI; break; case 17: HI = R[rs]; break; case 18: R[rd] = LO; break; case 19: LO = R[rs]; break;
            case 24: { s64 p = (s64)(s32)R[rs] * (s64)(s32)R[rt]; LO = (u32)p; HI = (u32)(p >> 32); } break;
            case 25: { u64 p = (u64)R[rs] * (u64)R[rt]; LO = (u32)p; HI = (u32)(p >> 32); } break;
            case 26: if (R[rt]) { LO = (u32)((s32)R[rs] / (s32)R[rt]); HI = (u32)((s32)R[rs] % (s32)R[rt]); } WCNT += 34; break;
            case 27: if (R[rt]) { LO = R[rs] / R[rt]; HI = R[rs] % R[rt]; } WCNT += 34; break;
            case 32: case 33: R[rd] = R[rs] + R[rt]; break;
            case 34: case 35: R[rd] = R[rs] - R[rt]; break;
            case 36: R[rd] = R[rs] & R[rt]; break; case 37: R[rd] = R[rs] | R[rt]; break; case 38: R[rd] = R[rs] ^ R[rt]; break; case 39: R[rd] = ~(R[rs] | R[rt]); break;
            case 42: R[rd] = (s32)R[rs] < (s32)R[rt]; break; case 43: R[rd] = R[rs] < R[rt]; break;
            case 48: if ((s32)R[rs] >= (s32)R[rt]) goto trapins; break; case 49: if (R[rs] >= R[rt]) goto trapins; break;
            case 50: if ((s32)R[rs] < (s32)R[rt]) goto trapins; break; case 51: if (R[rs] < R[rt]) goto trapins; break;
            case 52: if (R[rs] == R[rt]) goto trapins; break; case 54: if (R[rs] != R[rt]) goto trapins; break;
            default: fprintf(stderr, "SPECIAL fn=%u pc=%08x\n", fn, cur); return -4;
            } break;
        case 1:
            switch (rt) {
            case 0: BR((s32)R[rs] < 0); break; case 1: BR((s32)R[rs] >= 0); break;
            case 2: BRL((s32)R[rs] < 0); break; case 3: BRL((s32)R[rs] >= 0); break;
            case 16: { int c = (s32)R[rs] < 0; R[31] = cur + 8; BR(c); } break;
            case 17: { int c = (s32)R[rs] >= 0; R[31] = cur + 8; BR(c); } break;
            case 18: { int c = (s32)R[rs] < 0; R[31] = cur + 8; BRL(c); } break;
            case 19: { int c = (s32)R[rs] >= 0; R[31] = cur + 8; BRL(c); } break;
            case 31: break;
            default: fprintf(stderr, "REGIMM %u pc=%08x\n", rt, cur); return -4; } break;
        case 2: NPC = ((cur + 4) & 0xf0000000u) | ((ins & 0x3ffffff) << 2); break;
        case 3: lastj[lj++ & 15] = cur; R[31] = cur + 8; NPC = ((cur + 4) & 0xf0000000u) | ((ins & 0x3ffffff) << 2); break;
        case 4: BR(R[rs] == R[rt]); break; case 5: BR(R[rs] != R[rt]); break;
        case 6: BR((s32)R[rs] <= 0); break; case 7: BR((s32)R[rs] > 0); break;
        case 8: case 9: R[rt] = R[rs] + imm; break;
        case 10: R[rt] = (s32)R[rs] < imm; break; case 11: R[rt] = R[rs] < (u32)imm; break;
        case 12: R[rt] = R[rs] & uimm; break; case 13: R[rt] = R[rs] | uimm; break; case 14: R[rt] = R[rs] ^ uimm; break;
        case 15: R[rt] = uimm << 16; break;
        case 20: BRL(R[rs] == R[rt]); break; case 21: BRL(R[rs] != R[rt]); break;
        case 22: BRL((s32)R[rs] <= 0); break; case 23: BRL((s32)R[rs] > 0); break;
        case 28:
            switch (fn) {
            case 2: R[rd] = (u32)((s32)R[rs] * (s32)R[rt]); WCNT += 1; break;
            case 0: { s64 a = ((s64)HI << 32) | LO; a += (s64)(s32)R[rs] * (s64)(s32)R[rt]; LO = (u32)a; HI = (u32)(a >> 32); } break;
            case 1: { u64 a = ((u64)HI << 32) | LO; a += (u64)R[rs] * (u64)R[rt]; LO = (u32)a; HI = (u32)(a >> 32); } break;
            case 4: { s64 a = ((s64)HI << 32) | LO; a -= (s64)(s32)R[rs] * (s64)(s32)R[rt]; LO = (u32)a; HI = (u32)(a >> 32); } break;
            case 5: { u64 a = ((u64)HI << 32) | LO; a -= (u64)R[rs] * (u64)R[rt]; LO = (u32)a; HI = (u32)(a >> 32); } break;
            case 32: R[rd] = R[rs] ? __builtin_clz(R[rs]) : 32; break;
            case 33: R[rd] = ~R[rs] ? __builtin_clz(~R[rs]) : 32; break;
            default: fprintf(stderr, "SPECIAL2 fn=%u pc=%08x\n", fn, cur); return -4; } break;
        case 31:
            switch (fn) {
            case 0: { u32 msbd = rd, lsb = sa; u32 m = (msbd >= 31) ? 0xffffffffu : ((1u << (msbd + 1)) - 1); R[rt] = (R[rs] >> lsb) & m; } break;
            case 4: { u32 msb = rd, lsb = sa; u32 sz = msb - lsb + 1; u32 m = (sz >= 32) ? 0xffffffffu : ((1u << sz) - 1); R[rt] = (R[rt] & ~(m << lsb)) | ((R[rs] & m) << lsb); } break;
            case 32: switch (sa) { case 16: R[rd] = (u32)(s32)(int8_t)R[rt]; break; case 24: R[rd] = (u32)(s32)(int16_t)R[rt]; break;
                case 2: R[rd] = ((R[rt] & 0x00ff00ffu) << 8) | ((R[rt] >> 8) & 0x00ff00ffu); break; default: fprintf(stderr, "BSHFL %u pc=%08x\n", sa, cur); return -4; } break;
            case 10: { u32 a = R[rs] + R[rt]; if (sa == 6) R[rd] = rd8(a); else if (sa == 4) R[rd] = rd16(a); else if (sa == 0) R[rd] = rd32(a); else { fprintf(stderr, "LXenc sa=%u pc=%08x\n", sa, cur); return -4; } } break;
            case 59: if (rd == 29) R[rt] = 0; else R[rt] = 0; break;
            default: fprintf(stderr, "SPECIAL3 fn=%u pc=%08x\n", fn, cur); return -4; } break;
        case 32: { u32 a = R[rs] + imm; R[rt] = (u32)(s32)(int8_t)rd8(a); } break;
        case 33: { u32 a = R[rs] + imm; R[rt] = (u32)(s32)(int16_t)rd16(a); } break;
        case 34: { u32 a = R[rs] + imm, k = a & 3, w = rd32(a & ~3u); u32 sh = 8 * (3 - k); R[rt] = (R[rt] & ((sh ? (1u << sh) : 0) - 1u)) | (w << sh); if (sh == 0) R[rt] = w; } break;
        case 35: R[rt] = rd32(R[rs] + imm); break;
        case 36: R[rt] = rd8(R[rs] + imm); break;
        case 37: R[rt] = rd16(R[rs] + imm); break;
        case 38: { u32 a = R[rs] + imm, k = a & 3, w = rd32(a & ~3u); u32 sh = 8 * k; if (k == 0) R[rt] = w; else R[rt] = (R[rt] & ~(0xffffffffu >> sh)) | (w >> sh); } break;
        case 40: wr8(R[rs] + imm, (u8)R[rt]); break;
        case 41: wr16(R[rs] + imm, (u16)R[rt]); break;
        case 42: { u32 a = R[rs] + imm, k = a & 3, b = a & ~3u; for (u32 i = 0; i <= k; i++) wr8(b + i, (u8)(R[rt] >> (8 * (3 - k + i)))); } break;
        case 43: wr32(R[rs] + imm, R[rt]); break;
        case 46: { u32 a = R[rs] + imm, k = a & 3, b = a & ~3u; for (u32 i = k; i < 4; i++) wr8(b + i, (u8)(R[rt] >> (8 * (i - k)))); } break;
        case 47: case 51: break;
        case 48: R[rt] = rd32(R[rs] + imm); break;
        case 56: wr32(R[rs] + imm, R[rt]); R[rt] = 1; break;
        case 16: case 17: case 18: case 19: fprintf(stderr, "COP%u (FPU/CP0) pc=%08x ins=%08x\n", op - 16, cur, ins); return -5;
        default: fprintf(stderr, "опкод %u pc=%08x ins=%08x\n", op, cur, ins); return -4;
        }
        R[0] = 0; continue;
trapins: fprintf(stderr, "trap-инструкция pc=%08x\n", cur); return -6;
    }
}

static u32 STACK_TOP = 0x7fff0000u;
static double g_cpi = 1.5; static u64 g_slept; static u64 g_frame, g_tcalls; static u64 g_audbytes, g_audcalls; static u32 g_table; static u32 g_brk = 0x30000000u; static u64 g_syscalls[64][256]; static char g_rompath[512]; static u32 g_timer;
static FILE *fh[64]; static u32 nfh = 3;
static u64 SYSLOG = 0; static u64 g_frames, g_vsync_ins, g_last_ins; static u32 g_thr_entry[8], g_thr_arg[8]; static int g_nthr;
static const char *amap(const char *n) { return n; }
static void rdstr(char *b, u32 a, int max) { int k = 0; while (k < max - 1 && rd8(a)) b[k++] = rd8(a++); b[k] = 0; }
static u32 hostfile(const char *path, const char *mode) {
    const char *p = path; char alt[600];
    if (strstr(path, ".sfc") || strstr(path, ".smc") || strstr(path, ".gen") || strstr(path, ".md") || strstr(path, ".gba") || strstr(path, ".zip") || strstr(path, ".bin") || strstr(path, ".nes")) { if (g_rompath[0]) p = g_rompath; }
    FILE *f = fopen(p, mode); if (!f) { snprintf(alt, sizeof alt, "%s", path); f = fopen(alt, mode); }
    if (!f) { if (SYSLOG) fprintf(stderr, "[fopen %s %s -> fail]\n", path, mode); return 0; }
    if (SYSLOG) fprintf(stderr, "[fopen %s %s -> ok]\n", path, mode);
    fh[nfh] = f; return 0x70000000u + 0x100 * nfh++;
}
static FILE *getfh(u32 h) { u32 i = (h - 0x70000000u) / 0x100; return (i >= 3 && i < nfh) ? fh[i] : NULL; }
static int do_syscall(u32 cur) {
    u32 v = R[3], api = v >> 16, idx = v & 0xffff; char b[512];
    if (api < 64 && idx < 256) g_syscalls[api][idx]++;
    u32 a0 = R[4], a1 = R[5], a2 = R[6], a3 = R[7]; u32 ret = 0;
    switch (api * 1000 + idx) {
    case 1040: g_table = a1; if (SYSLOG) fprintf(stderr, "[api_install(%u, %08x)]\n", a0, a1); break;
    case 1041: break;
    case 1050: rdstr(b, a0, 512); if (SYSLOG) fprintf(stderr, "[printf] %s\n", b); break;
    case 1114: ret = g_brk; g_brk += (a0 + 63) & ~63u; if (SYSLOG) fprintf(stderr, "[sys_mem_allocate %u flag=%u -> %08x]\n", a0, a1, ret); break;
    case 1108: { char p[256]; rdstr(p, a0, 256); fprintf(stderr, "[dlopen %s flags=%u]\n", p, a1); ret = 0x7100; } break;
    case 1109: break;
    case 1115: break;
    case 1126: { g_tcalls++; u64 us = g_frame * 16667ULL + g_tcalls * 40ULL; if (a0) { wr32(a0, (u32)(us / 1000000)); wr32(a0 + 4, (u32)(us % 1000000)); } } break;
    case 2092: g_timer += 1; ret = (u32)(ICNT / 450); break;
    case 6020: { char p[512], m[16]; rdstr(p, a0, 512); rdstr(m, a1, 16); ret = hostfile(p, m); } break;
    case 6021: { FILE *f = getfh(a0); if (f) fclose(f); } break;
    case 6023: { FILE *f = getfh(a0); ret = f ? feof(f) : 1; } break;
    case 6025: { FILE *f = getfh(a3); if (!f) break; u32 n = a1 * a2; u8 *t = malloc(n ? n : 1); size_t r = fread(t, 1, n, f); wrmem(a0, t, r); free(t); ret = a1 ? (u32)(r / a1) : 0; } break;
    case 6026: { FILE *f = getfh(a3); if (!f) break; u32 n = a1 * a2; u8 *t = malloc(n ? n : 1); rdmem(t, a0, n); size_t r = fwrite(t, 1, n, f); free(t); ret = a1 ? (u32)(r / a1) : 0; } break;
    case 6028: break;
    case 6030: { FILE *f = getfh(a2); if (!f) break; char *t = malloc(a1 + 1); if (fgets(t, a1, f)) { wrmem(a0, t, strlen(t) + 1); ret = a0; } free(t); } break;
    case 6031: ret = (u32)((a0 - 0x70000000u) / 0x100); break;
    case 6032: { FILE *f = getfh(a0); if (f) ret = (u32)fseek(f, (s32)a1, a2); } break;
    case 6034: { FILE *f = getfh(a0); if (f) ret = (u32)ftell(f); } break;
    case 6036: case 6005: break;
    case 7036: ret = 0x6FFFF000u; break;
    case 7093: case 7099: ret = 1; break;
    case 7096: if (g_nthr < 8) { g_thr_entry[g_nthr] = a2; g_thr_arg[g_nthr++] = a3; } fprintf(stderr, "[pthread_create entry=%08x arg=%08x]\n", a2, a3); break;
    case 7100: break;
    case 7112: case 7113: case 7114: case 7116: case 7120: case 7122: case 7124: break;
    case 7130: fprintf(stderr, "[exit(%d)]\n", (int)a0); return -9;
    case 7132: g_slept += a0; break;
    case 7145: ret = 255; break;
    case 21004: { char p[64]; rdstr(p, a0, 64); fprintf(stderr, "[audiout_open '%s' a1=%08x a2=%08x]\n", p, a1, a2); ret = 0x7200; } break;
    case 21005: fprintf(stderr, "[audiout_cmd h=%08x cmd=%u a2=%08x a3=%08x]\n", a0, a1, a2, a3); break;
    case 21006: g_audbytes += a2; g_audcalls++; if (SYSLOG && g_audcalls < 5) fprintf(stderr, "[audiout_data h=%08x buf=%08x n=%u]\n", a0, a1, a2); ret = a2; break;
    case 21007: break;
    case 22016: fprintf(stderr, "[22:16 a0=%08x a1=%08x a2=%08x a3=%08x]\n", a0, a1, a2, a3); break;
    default: fprintf(stderr, "[НЕИЗВЕСТНЫЙ syscall api=%u idx=%u pc=%08x a0=%08x a1=%08x]\n", api, idx, cur, a0, a1); return -8;
    }
    R[2] = ret; return 0;
}
static u32 call_guest(u32 addr, u32 a0, u32 a1, u32 a2, u32 a3) {
    R[4] = a0; R[5] = a1; R[6] = a2; R[7] = a3; R[29] = STACK_TOP - 64; R[31] = TRAP_BASE + 0xF000; PC = addr; NPC = addr + 4;
    int rc = run_until_trap(); if (rc) { fprintf(stderr, "прерывание (%d) в вызове %08x, PC=%08x\n", rc, addr, PC); return (u32)-1; } return R[2];
}
int main(int argc, char **argv) {
    if (argc < 3) { puts("stockrun lib.so rom [maxins]"); return 1; }
    if (getenv("SYSLOG")) SYSLOG = 1; if (getenv("CPI")) g_cpi = atof(getenv("CPI"));
    strncpy(g_rompath, argv[2], 511); MAXINS = argc > 3 ? strtoull(argv[3], 0, 10) : 200000000ULL;
    if (load_elf(argv[1])) { puts("не ELF"); return 1; }
    /* .ctors: 0x..000 в образе: ищем ffffffff перед списком по заголовкам секций */
    FILE *f = fopen(argv[1], "rb"); fseek(f, 0, SEEK_END); long sz = ftell(f); fseek(f, 0, SEEK_SET); u8 *d = malloc(sz); fread(d, 1, sz, f); fclose(f);
    u32 shoff = *(u32 *)(d + 32); u16 shnum = *(u16 *)(d + 48), shent = *(u16 *)(d + 46), shstr = *(u16 *)(d + 50); u32 stro = *(u32 *)(d + shoff + shstr * shent + 16);
    for (int i = 0; i < shnum; i++) { u8 *s = d + shoff + i * shent; const char *nm = (char *)d + stro + *(u32 *)s; if (!strcmp(nm, ".ctors")) { u32 va = *(u32 *)(s + 12), n = *(u32 *)(s + 20) / 4;
        for (u32 k = 0; k < n; k++) { u32 fnp = rd32(va + 4 * k); if (fnp && fnp != 0xffffffffu) { fprintf(stderr, "ctor %08x\n", fnp); call_guest(fnp, 0, 0, 0, 0); } } } }
    fprintf(stderr, "таблица API: %08x\n", g_table);
    if (!g_table) return 1;
    for (int i = 0; i < 6; i++) fprintf(stderr, "  [%d]=%08x\n", i, rd32(g_table + 4 * i));
    { u32 pp = 0x6F000000u; wrmem(pp, argv[2], strlen(argv[2]) + 1); u32 ctl = rd32(g_table + 8);
      u32 c0 = call_guest(ctl, 0, 0, 0, 0); fprintf(stderr, "control(0)=%d\n", (int)c0);
      u32 c2 = call_guest(ctl, 2, pp, 0, 0); fprintf(stderr, "control(2,path)=%d\n", (int)c2); }
    if (getenv("CMDS")) { char *c = strdup(getenv("CMDS")); for (char *t = strtok(c, ","); t; t = strtok(NULL, ",")) { u32 ctl = rd32(g_table + 8); u32 r = call_guest(ctl, atoi(t), 0x6F001000u, 0, 0); fprintf(stderr, "control(%s)=%d\n", t, (int)r); } }
    if (getenv("HOTPC")) pch = calloc((img_hi - img_lo) / 4 + 1, 4);
    int nfr = getenv("FRAMES") ? atoi(getenv("FRAMES")) : 10; u64 tot = 0, first = 0; MAXINS = 0;
    for (int fr = 0; fr < nfr; fr++) { g_hot = (pch && fr > 0); g_frame = fr; g_tcalls = 0; u64 i0 = ICNT; u32 r = call_guest(rd32(g_table), 0, 0, 0, 0); u64 di = ICNT - i0; if (fr == 0) first = di; else tot += di; if (getenv("PERFR")) fprintf(stderr, "frame %d: ret=%d ins=%llu\n", fr, (int)r, (unsigned long long)di); }
    printf("первый кадр %llu инстр.; в среднем (без первого) %.0f инстр./кадр за %d кадров; audiout_data: %llu вызовов, %llu байт\n", (unsigned long long)first, nfr > 1 ? (double)tot / (nfr - 1) : 0.0, nfr, (unsigned long long)g_audcalls, (unsigned long long)g_audbytes);
    if (getenv("HOTPC")) { /* агрегат по функциям: начало = ближайший выше addiu sp,sp,-N */
        u32 nw = (img_hi - img_lo) / 4; u64 *agg = calloc(nw, 8);
        for (u32 i = 0; i < nw; i++) if (pch[i]) { u32 j = i; while (j > 0) { u32 w = rd32(img_lo + 4 * j); if ((w >> 16) == 0x27bd && (w & 0x8000)) break; j--; } agg[j] += pch[i]; }
        u64 allp = 0; for (u32 i = 0; i < nw; i++) allp += agg[i];
        for (int t = 0; t < atoi(getenv("HOTPC")); t++) { u32 b = 0; for (u32 i = 1; i < nw; i++) if (agg[i] > agg[b]) b = i; if (!agg[b]) break; printf("FN %08x %6.2f%% %llu\n", img_lo + 4 * b, 100.0 * agg[b] / allp, (unsigned long long)agg[b]); agg[b] = 0; } }
    if (getenv("HOTRAW")) { u32 nw = (img_hi - img_lo) / 4; for (int t = 0; t < atoi(getenv("HOTRAW")); t++) { u32 b = 0; for (u32 i = 1; i < nw; i++) if (pch[i] > pch[b]) b = i; if (!pch[b]) break; printf("PC %08x %u\n", img_lo + 4 * b, pch[b]); pch[b] = 0; } }
    for (int a = 0; a < 64; a++) for (int k = 0; k < 256; k++) if (g_syscalls[a][k]) printf("syscall %d:%d x%llu\n", a, k, (unsigned long long)g_syscalls[a][k]);
    return 0;
}
