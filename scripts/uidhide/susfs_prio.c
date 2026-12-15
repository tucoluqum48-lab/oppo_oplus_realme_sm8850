/* susfs_prio.c —— 裸 reboot syscall 调 CMD_SUSFS_SET_PRIORITY_UID_FILTER(0x60030)
 * 与 ksud susfs apply 同一路径（FinaSU supercall，magic2=0xfafafafa）
 * 构建：aarch64-linux-gnu-gcc -nostdlib -static -O2 -fno-stack-protector \
 *        -o susfs_prio stub.S susfs_prio.c
 * stub.S: .global _start; _start: mov x0, sp; bl c_main; mov x0,#0; mov x8,#93; svc #0
 * 用法：susfs_prio "pkg1,pkg2,..."   （清空：susfs_prio ","）
 * 部署：/data/adb/kpm-tool/susfs_prio
 */
typedef long s64;
typedef unsigned long u64;

/* 与内核 struct st_susfs_priority_uid_filter 对齐：char[65535] + pad + int err */
struct payload {
    char text[65535];
    char pad;
    int err;
};

static struct payload P;

static inline long sc4(long n, long a, long b, long c, long d) {
    register long x0 __asm__("x0") = a;
    register long x1 __asm__("x1") = b;
    register long x2 __asm__("x2") = c;
    register long x3 __asm__("x3") = d;
    register long x8 __asm__("x8") = n;
    __asm__ volatile("svc #0" : "+r"(x0)
                     : "r"(x1), "r"(x2), "r"(x3), "r"(x8) : "memory");
    return x0;
}
static void wr(const char *s, long len) { sc4(64, 1, (long)s, len, 0); }
static void putnum(long v) {
    char buf[24]; int i = 24;
    if (v < 0) { wr("-", 1); v = -v; }
    if (v == 0) buf[--i] = '0';
    while (v > 0) { buf[--i] = '0' + (v % 10); v /= 10; }
    wr(buf + i, 24 - i);
}

int c_main(u64 *sp)
{
    long argc = (long)sp[0];
    char **argv = (char **)&sp[1];
    if (argc < 2) { wr("usage: susfs_prio <pkg,pkg,... | ,>\n", 36); return 2; }

    /* 拷贝 app_strings；超长则截断到 65534 */
    long n = 0;
    const char *s = argv[1];
    while (s[n] && n < 65534) { P.text[n] = s[n]; n++; }
    P.text[n] = 0;
    P.err = 126;

    /* reboot(0xdeadbeef, 0xfafafafa, 0x60030, &payload) */
    long r = sc4(142, 0xdeadbeefL, 0xfafafafaL, 0x60030L, (long)&P);

    wr("ret=", 4); putnum(r);
    wr(" err=", 5); putnum(P.err);
    wr("\n", 1);
    return P.err;
}
