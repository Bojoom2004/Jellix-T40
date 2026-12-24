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
static u64 MAXINS = 0;
#define SE16(x) ((s32)(int16_t)(x))
static int run_until_trap(void) {
    for (;;) {
        u32 cur = PC;
        if (cur >= TRAP_BASE) { if (cur == TRAP_BASE + 0xF000) return 0; host_trap((cur - TRAP_BASE) / 16); PC = R[31]; NPC = PC + 4; continue; }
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
            case 8: NPC = R[rs]; break;
            case 9: { u32 t = R[rs]; R[rd] = cur + 8; NPC = t; } break;
            case 10: if (R[rt] == 0) R[rd] = R[rs]; break;
            case 11: if (R[rt] != 0) R[rd] = R[rs]; break;
            case 12: case 13: fprintf(stderr, "syscall/break pc=%08x\n", cur); return -3;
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
        case 3: R[31] = cur + 8; NPC = ((cur + 4) & 0xf0000000u) | ((ins & 0x3ffffff) << 2); break;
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
            case 10: { u32 a = R[rs] + R[rt]; if (sa == 6) R[rd] = rd8(a); else if (sa == 4) R[rd] = rd16(a); else if (sa == 0) R[rd] = rd32(a); else { fprintf(stderr, "LX sa=%u pc=%08x\n", sa, cur); return -4; } } break;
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
static u32 call_guest(u32 addr, u32 a0, u32 a1, u32 a2, u32 a3) {
    R[4] = a0; R[5] = a1; R[6] = a2; R[7] = a3; R[29] = STACK_TOP - 64; R[31] = TRAP_BASE + 0xF000; PC = addr; NPC = addr + 4;
    int rc = run_until_trap(); if (rc) { fprintf(stderr, "ошибка выполнения (%d) в вызове %08x\n", rc, addr); exit(5); } return R[2];
}
static u32 put_str(u32 *brk, const char *s) { u32 a = *brk; wrmem(a, s, strlen(s) + 1); *brk += (u32)((strlen(s) + 4) & ~3u); return a; }
int main(int argc, char **argv) {
    if (argc < 4) { puts("mipsrun core.so rom frames [out.ppm|-] [key=value ...]"); return 1; }
    if (getenv("MAXINS")) MAXINS = strtoull(getenv("MAXINS"), 0, 10);
    if (load_elf(argv[1])) { puts("не ELF"); return 1; }
    if (!strcmp(argv[2], "-call")) { u32 fa = find_sym(argv[3]); if (!fa) { puts("нет символа"); return 1; } u32 a1 = argc > 4 ? strtoul(argv[4], 0, 0) : 0, a2 = argc > 5 ? strtoul(argv[5], 0, 0) : 0; u32 r = call_guest(fa, a1, a2, 0, 0); printf("%u\n", r); return 0; }
    FILE *f = fopen(argv[2], "rb"); if (!f) { puts("нет ROM"); return 1; } fseek(f, 0, SEEK_END); long rsz = ftell(f); fseek(f, 0, SEEK_SET); u8 *rom = malloc(rsz); if (fread(rom, 1, rsz, f) != (size_t)rsz) return 1; fclose(f);
    int frames = atoi(argv[3]); const char *ppm = (argc > 4 && strcmp(argv[4], "-")) ? argv[4] : NULL;
    u32 scratch = 0x6F000000u, brk = scratch; u32 getapi = find_sym("jx_core_get_api"), optset = find_sym("jx_core_option_set");
    if (!getapi) { puts("нет jx_core_get_api"); return 1; }
    u32 api = call_guest(getapi, 0, 0, 0, 0);
    u32 f_info = rd32(api + 4), f_init = rd32(api + 8), f_load = rd32(api + 12), f_run = rd32(api + 20), f_video = rd32(api + 24), f_audio = rd32(api + 28);
    u32 info = call_guest(f_info, 0, 0, 0, 0); u32 memneed = rd32(info + 20), arate = rd32(info + 16);
    if (getenv("HOTPC")) pch = calloc((img_hi - img_lo) / 4 + 1, 4);
    fprintf(stderr, "ядро: %08x..%08x, mem_needed=%u, rate=%u, функций в профиле: %d\n", img_lo, img_hi, memneed, arate, nfn);
    u32 env = brk; wr32(env, TRAP_BASE + 16); brk += 16; u32 arena = 0x60000000u;
    if (call_guest(f_init, env, arena, memneed, 0)) { puts("init не удался"); return 1; }
    for (int k = 5; k < argc; k++) { char *e = strchr(argv[k], '='); if (!e || !optset) continue; *e = 0; u32 ka = put_str(&brk, argv[k]), va = put_str(&brk, e + 1); fprintf(stderr, "set %s=%s -> %d\n", argv[k], e + 1, (int)call_guest(optset, ka, va, 0, 0)); }
    u32 romaddr = 0x68000000u; wrmem(romaddr, rom, rsz); u32 pathp = put_str(&brk, argv[2]);
    if (call_guest(f_load, romaddr, (u32)rsz, pathp, 0)) { puts("load не удался"); return 1; }
    u32 outw = brk; brk += 16; u32 abuf = 0x6F100000u; u64 H = 1469598103934665603ULL, rf_ins = 0; uint32_t rnd = 12345; u32 keys = 0; FILE *ao = NULL; if (getenv("AUDIO_OUT")) ao = fopen(getenv("AUDIO_OUT"), "wb");
    u64 apairs = 0;
    for (int i = 0; i < frames; i++) {
        if (getenv("NOKEYS")) keys = 0; else if ((i % 8) == 0) { rnd = rnd * 1103515245u + 12345u; keys = 0; uint32_t r = rnd >> 16;
            if (i < 600) { if (r & 1) keys |= 1u << 12; if (r & 2) keys |= 1u << 4; } else { if (r & 3) keys |= 1u << 3; if (r & 4) keys |= 1u << 5; if (r & 8) keys |= 1u << 4; if ((r & 0x70) == 0) keys |= 1u << 2; if ((r & 0xF00) == 0) keys |= 1u << 12; } }
        u64 i0 = ICNT; g_hot = pch != NULL; call_guest(f_run, keys, 0, 0, 0); g_hot = 0; rf_ins += ICNT - i0;
        for (;;) { u32 nn = call_guest(f_audio, abuf, 4096, 0, 0); if (!nn) break; apairs += nn; if (ao) { u8 *tmp = malloc(nn * 4); rdmem(tmp, abuf, nn * 4); fwrite(tmp, 4, nn, ao); free(tmp); } }
        u32 v = call_guest(f_video, outw, outw + 4, outw + 8, 0); int w = (int)rd32(outw), h = (int)rd32(outw + 4), st = (int)rd32(outw + 8);
        if (v) for (int y = 0; y < h; y++) for (int x = 0; x < w * 2; x++) H = (H ^ rd8(v + (u32)(y * st * 2 + x))) * 1099511628211ULL;
    }
    if (ppm) { u32 v = call_guest(f_video, outw, outw + 4, outw + 8, 0); int w = (int)rd32(outw), h = (int)rd32(outw + 4), st = (int)rd32(outw + 8); FILE *o = fopen(ppm, "wb"); fprintf(o, "P6\n%d %d\n255\n", w, h);
        for (int y = 0; y < h; y++) for (int x = 0; x < w; x++) { u16 p = rd16(v + (u32)((y * st + x) * 2)); fputc((p >> 11) << 3, o); fputc(((p >> 5) & 63) << 2, o); fputc((p & 31) << 3, o); } fclose(o); }
    if (getenv("STATE_OUT")) { u32 ss = call_guest(rd32(api + 32), 0, 0, 0, 0); u32 sb = 0x6E000000u; int r = (int)call_guest(rd32(api + 36), sb, ss, 0, 0); u8 *t = malloc(ss); rdmem(t, sb, ss); FILE *so = fopen(getenv("STATE_OUT"), "wb"); fwrite(t, 1, ss, so); fclose(so); fprintf(stderr, "state %u bytes rc=%d\n", ss, r); }
    if (getenv("TRACE_OUT")) { u32 pc_ = find_sym("jx_tr_cnt"), ph = find_sym("jx_tr_h"); if (pc_ && ph) { u32 n = rd32(pc_); FILE *tf = fopen(getenv("TRACE_OUT"), "wb"); fwrite(&n, 4, 1, tf); for (u32 i = 0; i < n; i++) { u32 v = rd32(ph + 4 * i); fwrite(&v, 4, 1, tf); } fclose(tf); } }
    if (getenv("TRACE_FIRST")) { u32 pf = find_sym("jx_tr_first"); if (pf) { FILE *tf = fopen(getenv("TRACE_FIRST"), "w"); for (int i = 0; i < 256; i++) fprintf(tf, "%d %08x %08x %08x\n", i, rd32(pf + 12 * i), rd32(pf + 12 * i + 4), rd32(pf + 12 * i + 8)); fclose(tf); } }
    if (getenv("TRACE_WIN")) { u32 pf = find_sym("jx_tr_win"); if (pf) { FILE *tf = fopen(getenv("TRACE_WIN"), "w"); for (int i = 0; i < 512; i++) { fprintf(tf, "%d", i); for (int k = 0; k < 19; k++) fprintf(tf, " %08x", rd32(pf + 76 * i + 4 * k)); fprintf(tf, "\n"); } fclose(tf); } }
    if (getenv("TRACE_TK")) { u32 pn = find_sym("jx_tk_n"), pt = find_sym("jx_tk"); if (pn && pt) { u32 n = rd32(pn); FILE *tf = fopen(getenv("TRACE_TK"), "w"); for (u32 i = 0; i < n; i++) fprintf(tf, "%u %08x\n", i, rd32(pt + 4 * i)); fclose(tf); } }
    if (pch) { int top = atoi(getenv("HOTPC")); for (int t = 0; t < top; t++) { u32 bi = 0; for (u32 i = 1; i < (img_hi - img_lo) / 4; i++) if (pch[i] > pch[bi]) bi = i; if (!pch[bi]) break; u32 a = img_lo + bi * 4; const char *fn = "?"; for (int q = 0; q < nfn; q++) if (a >= fns[q].addr && a < fns[q].addr + fns[q].size) fn = fns[q].name; printf("HOT %08x %10u %s\n", a, pch[bi], fn); pch[bi] = 0; } }
    printf("hash %016llx frames %d\n", (unsigned long long)H, frames);
    printf("инструкций в run_frame: %llu всего, %.0f на кадр; аудио-пар %llu\n", (unsigned long long)rf_ins, (double)rf_ins / frames, (unsigned long long)apairs);
    int topn = getenv("TOPN") ? atoi(getenv("TOPN")) : 20; u64 tot = 0; for (int i = 0; i <= nfn; i++) tot += fprof[i];
    for (int t = 0; t < topn; t++) { int b = -1; for (int i = 1; i <= nfn; i++) if (fprof[i] && (b < 0 || fprof[i] > fprof[b])) b = i; if (b < 0) break; printf("%6.2f%% %12llu %s\n", 100.0 * fprof[b] / tot, (unsigned long long)fprof[b], fns[b - 1].name); fprof[b] = 0; }
    return 0;
}
