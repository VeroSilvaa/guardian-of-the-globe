// A tiny PS2 program of our own: moving squares on a blue screen. It holds nothing of any game. It goes through the same steps as a
// disc (scripts/port.sh: translation to C++, native build, Android build), so the graphics, the pace and the app itself can be tried
// before the real game is there. Built by scripts/android/gotg.sh demo.
typedef unsigned int u32;
typedef unsigned long long u64;

#define REG32(a) (*(volatile u32 *)(a))
#define GS_CSR REG32(0x12001000)

static void gs_write(u32 address, u32 low, u32 high) {  // the GS's own registers take 64 bits at once
    __asm__ volatile(".set push\n.set mips3\n.set noat\ndsll32 $1, %1, 0\ndsrl32 $1, $1, 0\ndsll32 $2, %2, 0\nor $1, $1, $2\nsd $1, 0(%0)\n.set pop"
                     : : "r"(address), "r"(low), "r"(high) : "$2", "memory");
}

static void syscall3(int number, int a, int b, int c) {
    register int v1 __asm__("$3") = number;
    register int a0 __asm__("$4") = a;
    register int a1 __asm__("$5") = b;
    register int a2 __asm__("$6") = c;
    __asm__ volatile("syscall" : "+r"(v1), "+r"(a0), "+r"(a1), "+r"(a2) : : "$2", "$7", "$8", "$9", "$10", "$11", "$12", "$13", "$14", "$15", "$24", "$25", "$31", "memory");
}

static u32 packet[4 * 512] __attribute__((aligned(64)));
static int used;

static void put(u32 a, u32 b, u32 c, u32 d) {
    volatile u32 *at = (volatile u32 *)packet + used * 4;
    at[0] = a, at[1] = b, at[2] = c, at[3] = d;
    ++used;
}
static void ad(u32 reg, u32 low, u32 high) { put(low, high, reg, 0); }

static void square(int x, int y, int w, int h, u32 rgb) {
    ad(0x00, 6, 0);                                                                       // PRIM: sprite
    ad(0x01, rgb | 0x80000000u, 0x3F800000u);                                             // RGBAQ
    ad(0x05, (u32)((1728 + x) << 4) | ((u32)((1824 + y) << 4) << 16), 0);                 // XYZ2
    ad(0x05, (u32)((1728 + x + w) << 4) | ((u32)((1824 + y + h) << 4) << 16), 0);
}

static void send(void) {
    ((volatile u32 *)packet)[0] = (u32)(used - 1) | 0x8000u;  // GIF tag: used-1 loops, end of packet, one A+D register
    REG32(0x1000A010) = (u32)packet & 0x1FFFFFFF;           // D2_MADR
    REG32(0x1000A020) = (u32)used;                          // D2_QWC
    REG32(0x1000A000) = 0x101;                              // from memory, start
    while (REG32(0x1000A000) & 0x100) {}
}

static void wait_vblank(void) {
    GS_CSR = 8;
    while (!(GS_CSR & 8)) {}
}

static int bounce(u32 t, int span) {
    const int p = (int)(t % (u32)(2 * span));
    return p < span ? p : 2 * span - p;
}

static void demo(void) __attribute__((used, noreturn));
__asm__(".set noreorder\n.globl _start\n_start:\nlui $29, 0x01F0\nj demo\nnop\n.set reorder");  // a stack near the top of memory

static void demo(void) {
    static const u32 kColors[8] = {0x3030E0, 0x30C0F0, 0x40D040, 0xE0A030, 0xE05090, 0x9040D0, 0xD0D0D0, 0x20A0A0};
    GS_CSR = 0x200;            // reset the GS
    syscall3(2, 1, 2, 1);      // SetGsCrt(interlaced, NTSC, frame)
    gs_write(0x12000000, 0x66, 0);                                       // PMODE: read circuit 2
    gs_write(0x12000090, 10u << 9, 0);                                   // DISPFB2: base 0, 640 wide, 32 bits
    gs_write(0x120000A0, 636u | (50u << 12) | (3u << 23), 2559u | (447u << 12));  // DISPLAY2
    REG32(0x1000E000) = 1;     // DMA on
    for (u32 t = 0;; ++t) {
        wait_vblank();
        used = 0;
        put(0, 0x10000000u, 0xE, 0);
        ad(0x4C, 10u << 16, 0);                              // FRAME_1
        ad(0x4E, 1u << 24 | 140, 1);                         // ZBUF_1: no depth writes
        ad(0x18, 1728u << 4, 1824u << 4);                    // XYOFFSET_1
        ad(0x40, 639u << 16, 447u << 16);                    // SCISSOR_1
        ad(0x47, 0x30000, 0);                                // TEST_1: always pass
        ad(0x1A, 1, 0);                                      // PRMODECONT
        ad(0x46, 1, 0);                                      // COLCLAMP
        square(0, 0, 640, 448, 0x502818);
        for (int i = 0; i < 8; ++i) square(bounce(t * (u32)(i + 2) + (u32)i * 70u, 560), 10 + i * 25, 80, 20, kColors[i]);
        square(0, 216, (int)(t % 640u) + 1, 6, 0xFFFFFF);    // one step a frame: a jump shows a lost frame
        send();
    }
}
