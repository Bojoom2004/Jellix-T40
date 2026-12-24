/* отладочная трассировка ARM-инструкций gpSP: каждые 256 инструкций пишем хеш (pc, r0..r15, opcode) в массив */
typedef unsigned int u32; typedef unsigned long long u64;
u32 jx_tr_n = 0; u32 jx_tr_cnt = 0; u32 jx_tr_first[256][3]; u32 jx_tr_win[512][19]; u32 jx_tr_h[1 << 20]; static u64 H = 1469598103934665603ULL;
void jx_trace_arm(u32 *r, u32 op) {
    if (jx_tr_n < 256) { jx_tr_first[jx_tr_n][0] = r[15]; jx_tr_first[jx_tr_n][1] = op; jx_tr_first[jx_tr_n][2] = r[0] ^ r[1] ^ r[2] ^ r[3] ^ r[13]; }
    if (jx_tr_n >= 514048u && jx_tr_n < 514560u) { int k; u32 *w = jx_tr_win[jx_tr_n - 514048u]; for (k = 0; k < 18; k++) w[k] = r[k]; w[18] = op; }
    int i; for (i = 0; i < 16; i++) { H ^= r[i]; H *= 1099511628211ULL; } H ^= op; H *= 1099511628211ULL;
    if ((++jx_tr_n & 255) == 0 && jx_tr_cnt < (1 << 20)) jx_tr_h[jx_tr_cnt++] = (u32)(H >> 32) ^ (u32)H;
}
unsigned jx_tk_n; unsigned jx_tk[8192];
