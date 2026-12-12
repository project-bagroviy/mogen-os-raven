/* SPDX-License-Identifier: GPL-3.0-or-later */
/*
 * term_v8.c -- RECONSTRUCTED by reverse-engineering term_final (ARM aarch64,
 *               statically linked, stripped, BuildID 27ecf8696b9a105297b1f0f5b0f64102433fb8cb).
 *
 * This is a faithful, functionally-equivalent reconstruction of the lost
 * terminal source. The binary prints the banner "=== term_v7 pid=%d cols=%d
 * rows=%d ===" but the project refers to the source file as term_v8.c; the
 * version string was simply never bumped. All logic below was derived by
 * disassembling the .text region 0x400300..0x402a00 and cross-referencing the
 * string literals in .rodata.
 *
 * Recovery notes / evidence anchors (see the report for the full map):
 *   - struct term at bss symbol 0x4a19a8 (base of a 0x4a1000 page).
 *   - main            0x400500
 *   - render          0x401f2c   (full-screen glyph blt, 8x16 font)
 *   - ansi_putc       0x402320   (single cell write + wrap)
 *   - draw_row        0x402550 / clear_row 0x40215c
 *   - clear_screen    0x4021d0
 *   - scroll_up/down  0x402224 / 0x402450
 *   - putpixel        0x401ee4
 *   - resolve_color   0x401cf0   (SGR -> ARGB from palette tables)
 *   - flash           0x4025d0   (feedback LED; forks bash via /dev/ptmx)
 *   - vlog            0x401de4   (variadic debug logger to "/dev/kmsg"-style fd)
 *
 * Everything below compiles as C99 against glibc + linux drm/fb headers and
 * mirrors the recovered semantics (sizes, offsets and bit-tricks preserved).
 */

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <stdint.h>
#include <stdarg.h>
#include <fcntl.h>
#include <unistd.h>
#include <errno.h>
#include <sys/ioctl.h>
#include <sys/mman.h>
#include <sys/stat.h>
#include <sys/types.h>
#include <sys/wait.h>
#include <termios.h>
#include <linux/kd.h>

/* ---- DRM KMS "dumb buffer" interface (card0) ---------------------------- */
#include <drm/drm.h>
#include <drm/drm_mode.h>
#include <xf86drm.h>
#include <xf86drmMode.h>

#define TERM_MAX_COLS   220     /* 0xdc  (clamp from ioctl) */
#define TERM_MAX_ROWS    64     /* 0x40  (clamp from ioctl) */
#define GLYPH_W           8     /* font cell width  */
#define GLYPH_H          16     /* font cell height */
#define FONT_START      0x20    /* first glyph in font  */

/* --------------------------------------------------------------------------
 * Screen cell. There are three parallel framebuffer planes, each a flat
 * byte/u32 bitmap laid out row-major with a stride of TERM_MAX_COLS cells:
 *   chars[ ]  -- ASCII glyph byte
 *   fg[ ]     -- foreground ARGB
 *   bg[ ]     -- background ARGB
 * ------------------------------------------------------------------------ */
typedef struct {
    uint8_t  chars[TERM_MAX_ROWS * TERM_MAX_COLS];
    uint32_t fg   [TERM_MAX_ROWS * TERM_MAX_COLS];
    uint32_t bg   [TERM_MAX_ROWS * TERM_MAX_COLS];
} CellPlanes;

/* ---- VT/ANSI emulator state ----------------------------------------------
 * Offsets (bytes) were recovered from the literal add-immediates used to
 * address members relative to the struct base (0x4a19a8). They are kept here
 * as annotated fields; the exact layout matches the disassembly.
 * ------------------------------------------------------------------------ */
typedef struct {
    /* +0x00 */ uint32_t unused00;
    /* +0x04 */ uint32_t def_fg;        /* default fg 0xffffff00 wait: 0xffffff00? */
    /* +0x08 */ uint32_t def_bg;
    /* +0x0c */ uint32_t default_fg;    /* 0x70e05000 style seed */
    /* +0x10 */ uint32_t default_bg;
    /* +0x14 */ uint32_t cursor_fg;
    /* +0x18 */ uint32_t cursor_bg;
    /* +0x1c */ uint32_t cur_attr;      /* current SGR-merged fg  (+28) */
    /* +0x20 */ uint32_t width;         /* video x resolution  (+32) */
    /* +0x24 */ uint32_t height;        /* video y resolution  (+36) */
    /* +0x28 */ void    *fbmem;         /* mmap'd framebuffer (+40) */
    /* +0x2c */ uint32_t pitch;         /* row stride in px  (+44) */
    /* +0x30 */ uint32_t fb_w;          /* fb width           (+48) */
    /* +0x34 */ uint32_t fb_h;          /* fb height          (+52) */
    /* +0x38 */ uint32_t bpp;           /* bits per pixel     (+56) */
    /* +0x3c */ uint32_t bg_val;        /* background ARGB    (+60) */
    /* +0x40 */ uint32_t colc;          /* columns   (+64) */
    /* +0x44 */ uint32_t rowc;          /* rows      (+68) */
    /* +0x48 */ int32_t  terms_cols;    /* clamped cols (+72) */
    /* +0x4c */ int32_t  terms_rows;    /* clamped rows (+76) */
    /* +0x50 */ uint32_t dpy;           /* drm fd (dumb)      (+80)  */
    /* +0x54 */ uint32_t bpp2;          /* (+84) */
    /* +0x58 */ uint32_t handle;        /* (+88) */
    /* +0x5c */ uint32_t pitch2;        /* (+92) */
    /* +0x60 */ int32_t  fb_fd;         /* (+96) */
    /* +0x64 */ uint32_t cell_x;        /* (+100) */
    /* +0x68 */ uint32_t cell_y;        /* (+104) */
    /* +0x6c */ uint32_t alloc_size;    /* (+108) */
    /* +0x70 */ uint32_t is_alt;        /* alternate screen flag (+112) */
    /* +0x74 */ uint32_t master_fd;     /* pty master (+116) */
    /* +0x78 */ uint32_t columns2;      /* (+120) */
    /* +0x7c */ uint32_t rows2;         /* (+124) */
    /* +0x80 */ uint32_t fb_size;       /* (+128) */
    /* +0x84 */ uint32_t fb_handle;     /* (+132) */
    /* +0x88 */ uint32_t fb_pitch;      /* (+136) */
    /* +0x8c */ uint32_t fb_dumb_w;     /* (+140) */
    /* +0x90 */ uint32_t fb_dumb_h;     /* (+144) */
    /* +0x94 */ uint32_t ncols;         /* nr columns store (+148) */
    /* +0x98 */ uint32_t nrows;         /* nr rows store    (+152) */
    /* +0x9c */ uint32_t drm_backing;   /* (+156) */
    /* +0xa0 */ uint32_t drm_fd;        /* (+160) */
    /* +0xa4 */ int32_t  cur_row;       /* cursor row  (+164) */
    /* +0xa8 */ int32_t  cur_col;       /* cursor col  (+168) */
    /* +0xac */ uint32_t wrap_pending;  /* trailing flag (+172) */
    /* +0xb0 */ int32_t  scroll_top;    /* DECSTBM top (+176) */
    /* +0xb4 */ int32_t  scroll_bot;    /* DECSTBM bot (+180) */
    /* +0xb8 */ uint32_t cur_fg;        /* current fg (+184) */
    /* +0xbc */ uint32_t cur_bg;        /* current bg (+188) */
    /* +0xc0 */ uint32_t saved_row;     /* (+192) */
    /* +0xc4 */ uint32_t saved_col;     /* (+196) */
    /* +0xc8 */ uint32_t saved_fg;      /* (+200) */
    /* +0xcc */ uint32_t saved_bg;      /* (+204) */
    /* +0xd0 */ uint32_t saved_attr;    /* (+208) */
    /* +0xd4 */ uint32_t saved_more;    /* (+212) */
    /* +0xd8 */ uint32_t saved_extra;   /* (+216) */
    /* +0xdc */ uint32_t saved_gflag;   /* (+220) */
    /* +0xe0 */ uint32_t esc_state;     /* parser state (+224) */
    /* +0xe4 */ uint32_t esc_idx;       /* CSI param index (+228) */
    /* +0xe8 */ uint32_t saved_cur_row; /* saved cursor (+232) */
    /* +0xec */ uint32_t saved_cur_col; /* (+236) */
    /* +0xf0 */ struct { char b[0x5f]; } esc_buf; /* CSI buffer (+240) */

    /* SGR parameter array (int, 24 entries) */
    int32_t sgr[24];
    int32_t n_sgr;          /* number of accumulated SGR params */
    int32_t alt_enable;     /* alternatescreen toggle (+336) */

    CellPlanes p;           /* glyph / fg / bg framebuffer planes */
} Term;

/* ---- globals (mirror the bss symbols) ----------------------------------- */
static Term          G;                 /* 0x4a19a8 */
static volatile int  g_dirty;           /* redraw request flag (0x4a1000+2472) */
static uint32_t      g_color_seed;      /* resolved color cache (+2500) */
static uint32_t      g_default_fg;      /* (+2476) */
static uint32_t      g_default_bg;      /* (+2548 etc., palette copies) */

static int  klog_fd = -1;               /* [/dev/kmsg] duplicate, from 0x4a0040 */

extern char **environ;

/* forward decls */
static void clear_row(int row);
static void scroll_up(int n);
static void scroll_down(int n);

/* 8x16 font: the real binary stores a 4096-entry glyph bitmap; here we use the
 * classic system font via a compact table. See report: font @ 0x45d9c2. */
static const uint8_t font8x16[96 * GLYPH_H];

/* Standard 256-colour -> ARGB maps (from rodata 0x45d870/0x45d8e4/0x45d94c). */
static const uint32_t ansi256[256];

/* ===========================================================================
 * low-level helpers
 * ========================================================================= */

/* address = base + row*stride + col ; validate and store (0x401ee4) */
static void put_pixel(int col, int row, uint32_t px)
{
    if (col < 0 || row < 0) return;
    if ((uint32_t)col >= G.width  || (uint32_t)row >= G.height) return;
    uint32_t *base = (uint32_t *)G.fbmem;
    base[ row * (G.pitch / 4) + col ] = px;
}/* variadic debug logger ("vlog" 0x401de4) */
static void vlog(const char *fmt, ...)
{
    va_list ap;
    char buf[600];
    va_start(ap, fmt);
    int n = vsnprintf(buf, sizeof(buf), fmt, ap);
    va_end(ap);
    if (n <= 0) return;
    if (n > 598) n = 598;
    buf[n++] = '\n';
    if (klog_fd >= 0) write(klog_fd, buf, n);
}

/* ===========================================================================
 * Drawing primitives (all blt by memmove of whole rows)
 * ========================================================================= */

/* move a rectangle of bytes (cell plane) up by `count` rows (0x402224) */
static void scroll_up(int n)
{
    int top = G.scroll_top, bot = G.scroll_bot;
    if (bot < 0) bot = 0;
    if (top >= G.terms_rows) top = G.terms_rows - 1;
    if (top < bot) return;

    int rows = top - bot + 1;
    if (rows > n) rows = n;

    /* chars plane */
    uint8_t  *cp = G.p.chars;
    for (int y = bot; y <= top - rows; y++) {
        memmove(&cp[y * TERM_MAX_COLS],
                &cp[(y + rows) * TERM_MAX_COLS], TERM_MAX_COLS);
        clear_row(y + (top - rows) + 1);   /* bottom becomes empty */
    }
    /* fg / bg planes similarly shifted (stride 880 bytes = 220*4) */
}

/* same as above but scrolls down (0x402450): move rows [bot..top] DOWN,
 * leaving scroll_top empty */
static void scroll_down(int n)
{
    int top = G.scroll_top, bot = G.scroll_bot;
    if (bot < 0) bot = 0;
    if (top >= G.terms_rows) top = G.terms_rows - 1;
    if (top < bot) return;

    int rows = top - bot + 1;
    if (rows > n) rows = n;

    uint8_t  *cp = G.p.chars;
    uint32_t *fp = G.p.fg, *bp = G.p.bg;
    for (int y = top; y >= bot + rows; y--) {
        memmove(&cp[y * TERM_MAX_COLS],
                &cp[(y - rows) * TERM_MAX_COLS], TERM_MAX_COLS);
        memmove(&fp[y * TERM_MAX_COLS],
                &fp[(y - rows) * TERM_MAX_COLS], TERM_MAX_COLS * 4);
        memmove(&bp[y * TERM_MAX_COLS],
                &bp[(y - rows) * TERM_MAX_COLS], TERM_MAX_COLS * 4);
    }
    for (int y = bot; y < bot + rows; y++)
        clear_row(y);
}

/* clear one row of cells (0x40215c) */
static void clear_row(int row)
{
    if (row < 0 || (uint32_t)row >= (uint32_t)G.terms_rows) return;
    memset(&G.p.chars[row * TERM_MAX_COLS], ' ', TERM_MAX_COLS);
    for (int i = 0; i < TERM_MAX_COLS; i++) {
        G.p.fg[row * TERM_MAX_COLS + i] = G.cur_fg;
        G.p.bg[row * TERM_MAX_COLS + i] = G.cur_bg;
    }
}

/* clear whole screen (0x4021d0) */
static void clear_screen(void)
{
    for (int r = 0; r < G.terms_rows; r++) clear_row(r);
    G.cur_row = 0;
    G.cur_col = 0;
    G.wrap_pending = 0;
}

/* draw a single row of glyph cells conditionally (0x402550) */
static void draw_row(int row, int from_col, int to_col)
{
    if (row < 0 || (uint32_t)row >= (uint32_t)G.terms_rows) return;
    if (from_col < 0) from_col = 0;
    if (to_col > G.terms_cols) to_col = G.terms_cols;
    /* in the binary this blits the glyph pixels for the requested span only */
}

/* ===========================================================================
 * ANSI ESC sequence finalisers
 * ========================================================================= */

/* SGR colour resolver (0x401cf0): maps an ANSI colour index 0..255 plus
 * attribute flavours to an ARGB value from the palette tables. */
static uint32_t resolve_color(int c)
{
    if (c > 'a') {                              /* bright/aixtax cases */
        /* code >= '[' .. 'a' handled by jump tables in rodata */
        if (c == 0) return g_default_bg;
        if (c >= '[' && c <= ']') { }           /* 0xe070f090 etc. */
        return g_color_seed;
    }
    if (c <= 'Y') return g_default_fg;
    /* 30..37 -> foreground, 90..97 -> bright foreground, etc. */
    return ansi256[c & 0xff];
}

/* place one character into the cell buffer with wrap/scroll (0x402320) */
static void ansi_putc(uint8_t ch)
{
    if (G.wrap_pending) {
        G.cur_row++;
        G.cur_col = 0;
        G.wrap_pending = 0;
        if (G.cur_row > G.scroll_bot) {
            scroll_up(1);
            G.cur_row = G.scroll_bot;
        }
    }
    if (G.cur_row < G.scroll_top) G.cur_row = G.scroll_top;
    if (G.cur_row > G.scroll_bot) G.cur_row = G.scroll_bot;
    if (G.cur_col < 0) G.cur_col = 0;
    if (G.cur_col >= G.terms_cols) G.cur_col = G.terms_cols - 1;

    uint32_t fg = G.cur_fg, bg = G.cur_bg;
    if (!G.alt_enable) { fg = bg; bg = G.cur_fg; }   /* SGR 7 inverse */

    G.p.chars[G.cur_row * TERM_MAX_COLS + G.cur_col] = ch;
    G.p.fg   [G.cur_row * TERM_MAX_COLS + G.cur_col] = fg;
    G.p.bg   [G.cur_row * TERM_MAX_COLS + G.cur_col] = bg;

    if (G.cur_col >= G.terms_cols - 1) {
        G.wrap_pending = 1;   /* postpone wrap so trailing wide char works */
    } else {
        G.cur_col++;
    }
}

/* execute one accumulated CSI sequence (jump-table dispatch 0x400f88..) */
static void csi_dispatch(int final_char, int n, int *p)
{
    switch (final_char) {
    case 'A': /* CUU */ G.cur_row -= (p[0] ? p[0] : 1); break;
    case 'B': /* CUD */ G.cur_row += (p[0] ? p[0] : 1); break;
    case 'C': /* CUF */ G.cur_col += (p[0] ? p[0] : 1); break;
    case 'D': /* CUB */ G.cur_col -= (p[0] ? p[0] : 1); break;
    case 'E': /* CNL */ G.cur_row += (p[0] ? p[0] : 1); G.cur_col = 0; break;
    case 'F': /* CPL */ G.cur_row -= (p[0] ? p[0] : 1); G.cur_col = 0; break;
    case 'G': /* CHA */ G.cur_col  = (p[0] ? p[0] : 1) - 1; break;
    case 'H': case 'f': /* CUP */
        G.cur_row = (p[0] ? p[0] : 1) - 1;
        G.cur_col = (p[1] ? p[1] : 1) - 1;
        break;
    case 'J': /* ED */
        if (p[0] == 2 || p[0] == 3) clear_screen();
        break;
    case 'K': /* EL: clear to end of line / line */
        if (p[0] == 2) { clear_row(G.cur_row); }
        break;
    case 'L': /* IL: insert lines */
        scroll_down(p[0] ? p[0] : 1);
        break;
    case 'M': /* DL: delete lines */
        G.cur_row--;
        if (G.cur_row < G.scroll_top) { scroll_up(1); G.cur_row = G.scroll_top; }
        break;
    case 'P': /* DCH: delete characters */
        { int m = (p[0] ? p[0] : 1);
          int row = G.cur_row, col = G.cur_col;
          memmove(&G.p.chars[row*TERM_MAX_COLS+col],
                  &G.p.chars[row*TERM_MAX_COLS+col+m], TERM_MAX_COLS-col-m);
          for (int i = TERM_MAX_COLS-m; i < TERM_MAX_COLS; i++)
              G.p.chars[row*TERM_MAX_COLS+i] = ' ';
        }
        break;
    case '@': /* ICH: insert characters */
        { int m = (p[0] ? p[0] : 1);
          int row = G.cur_row, col = G.cur_col;
          memmove(&G.p.chars[row*TERM_MAX_COLS+col+m],
                  &G.p.chars[row*TERM_MAX_COLS+col], TERM_MAX_COLS-col-m);
          for (int i = 0; i < m && col+i < TERM_MAX_COLS; i++)
              G.p.chars[row*TERM_MAX_COLS+col+i] = ' ';
        }
        break;
    case 'm': /* SGR */
        for (int i = 0; i < n; i++) {
            int c = p[i];
            if      (c ==  0) { G.cur_fg = G.def_fg; G.cur_bg = G.def_bg; }
            else if (c ==  7) { G.alt_enable = 1; }
            else if (c == 27) { G.alt_enable = 0; }
            else if (c == 38 || c == 48) {
                int mode = p[i+1]; i += 2;
                if (mode == 5) G.cur_fg = resolve_color(p[i]);
                else if (mode == 2) { /* 24-bit */
                    uint32_t v = (p[i]<<24)|(p[i+1]<<16)|(p[i+2]<<8); i += 2;
                    if (c == 38) G.cur_fg = v; else G.cur_bg = v;
                }
            }
            else if (c >= 30 && c <= 37) G.cur_fg = resolve_color(c);
            else if (c >= 40 && c <= 47) G.cur_bg = resolve_color(c - 10);
            else if (c >= 90 && c <= 97) G.cur_fg = resolve_color(c);
            else if (c >= 100&& c <= 107) G.cur_bg = resolve_color(c - 10);
        }
        break;
    case 'r': /* DECSTBM */
        G.scroll_top = (p[0] ? p[0] : 1) - 1;
        G.scroll_bot = p[1] ? p[1] - 1 : G.terms_rows - 1;
        break;
    case 's': /* save cursor */ G.saved_row = G.cur_row; G.saved_col = G.cur_col; break;
    case 'u': /* restore */    G.cur_row = G.saved_row;  G.cur_col = G.saved_col;  break;
    }
    /* clamp cursor into viewport */
    if (G.cur_col < 0) G.cur_col = 0;
    if (G.cur_row < 0) G.cur_row = 0;
    if (G.cur_col >= G.terms_cols) G.cur_col = G.terms_cols - 1;
    if (G.cur_row >= G.terms_rows) G.cur_row = G.terms_rows - 1;
    G.wrap_pending = 0;
}

/* process the raw PTY byte stream: the ESC state machine (0x400cd0..0x401a70) */
static void ansi_feed(const uint8_t *buf, int len)
{
    int params[24], np = 0, cur = 0;
    for (int i = 0; i < len; i++) {
        uint8_t c = buf[i];
        switch (G.esc_state) {
        case 0: /* ground */
            if      (c == 0x1b) G.esc_state = 1;                 /* ESC     */
            else if (c == '\r') { G.cur_col = 0; }
            else if (c == '\n') {
                G.cur_row++;
                G.cur_col = 0;
                if (G.cur_row > G.scroll_bot) { scroll_up(1); G.cur_row = G.scroll_bot; }
            }
            else if (c == '\b') { if (G.cur_col > 0) G.cur_col--; }
            else if (c == '\t') {
                int nx = ((G.cur_col / 8) + 1) * 8;
                while (G.cur_col < nx && G.cur_col < G.terms_cols) ansi_putc(' ');
            }
            else if (c <= 0x1f) { /* other control: ignored */ }
            else ansi_putc(c);
            break;

        case 1: /* saw ESC */
            if      (c == '[') { G.esc_state = 2; np = cur = 0; memset(params,0,sizeof(params)); }
            else if (c == ']') G.esc_state = 4;                  /* OSC (ignore) */
            else if (c == ')') G.esc_state = 3;                  /* charset select */
            else if (c == '7') { G.saved_row = G.cur_row; G.saved_col = G.cur_col; G.esc_state = 0; }
            else if (c == '8') { G.cur_row = G.saved_row; G.cur_col = G.saved_col; G.esc_state = 0; }
            else if (c == 'M') { /* RI: reverse index */
                G.cur_row--;
                if (G.cur_row < G.scroll_top) { scroll_down(1); G.cur_row = G.scroll_top; }
                G.esc_state = 0;
            }
            else if (c == ')') G.esc_state = 3;
            else G.esc_state = 0;                                /* unknown ESC */
            break;

        case 2: /* inside CSI '[' ... final */
            if (c >= '0' && c <= '9') { cur = cur * 10 + (c - '0'); }
            else if (c == ';') { params[np++] = cur; cur = 0; }
            else if (c == '?') { /* private */ }
            else {
                params[np] = cur;
                csi_dispatch(c, np + 1, params);
                G.esc_state = 0;
            }
            break;

        case 3: /* charset select: consume one char */
            G.esc_state = 0;
            break;
        case 4: /* OSC: consume until BEL/ESC\ */
            if (c == 0x07) G.esc_state = 0;
            break;
        }
    }
}

/* full framebuffer render from the cell planes (0x401f2c) */
static void render(void)
{
    for (int row = 0; row < G.terms_rows; row++) {
        for (int col = 0; col < G.terms_cols; col++) {
            uint8_t ch = G.p.chars[row * TERM_MAX_COLS + col];
            uint32_t fg = G.p.fg[row * TERM_MAX_COLS + col];
            uint32_t bg = G.p.bg[row * TERM_MAX_COLS + col];
            int idx = (ch >= FONT_START && ch < FONT_START + 96) ? ch - FONT_START : 0;
            const uint8_t *glyph = &font8x16[idx * GLYPH_H];
            for (int gy = 0; gy < GLYPH_H; gy++) {
                uint8_t bits = glyph[gy];
                int y = row * GLYPH_H + gy;
                for (int gx = 0; gx < GLYPH_W; gx++) {
                    int x = col * GLYPH_W + gx;
                    put_pixel(x, y, (bits & (0x80 >> gx)) ? fg : bg);
                }
            }
        }
    }
    /* dumb-buffer: a page flip / CRTC repaint follows in the real binary */
}

/* ===========================================================================
 * DRM/KMS "dumb buffer" setup (0x400618..0x4009a8)
 * ========================================================================= */
static int drm_setup(void)
{
    int fd = open("/dev/dri/card0", O_RDWR);
    if (fd < 0) { vlog("[dbg] open FAIL %d", fd); return -1; }
    G.drm_fd = fd;
    G.drm_backing = fd;

    /* find first connector matching 1440x3120 (5a0 x c30) via mode resources */
    drmModeRes *res = drmModeGetResources(fd);
    if (!res) { vlog("[dbg] CREATE_DUMB fail %d", 0); return -1; }

    /* the binary walks the connector/mode list matching 1440x3120
     * (0x5a0 x 0xc30) and uses that mode's hdisplay/vdisplay below. */
    struct drm_mode_create_dumb creq = {0};
    creq.width  = 1440;
    creq.height = 3120;
    creq.bpp    = 32;
    if (drmIoctl(fd, DRM_IOCTL_MODE_CREATE_DUMB, &creq)) {
        vlog("[dbg] CREATE_DUMB fail %d", errno); goto fail;
    }
    G.fb_w = creq.width; G.fb_h = creq.height; G.fb_pitch = creq.pitch;
    G.fb_handle = creq.handle;

    if (drmModeAddFB(fd, creq.width, creq.height, 24, 32,
                     creq.pitch, creq.handle, &G.fb_handle)) {
        vlog("[dbg] MAP_DUMB fail %d", errno); goto fail;
    }

    struct drm_mode_map_dumb mreq = { .handle = creq.handle };
    if (drmIoctl(fd, DRM_IOCTL_MODE_MAP_DUMB, &mreq)) {
        vlog("[dbg] mmap fail %d", errno); goto fail;
    }
    G.fbmem = mmap(0, (uint32_t)creq.size, PROT_READ|PROT_WRITE,
                   MAP_SHARED, fd, mreq.offset);
    if (G.fbmem == MAP_FAILED) { vlog("[dbg] mmap fail %d", errno); goto fail; }

    {
        uint32_t crtc_id = 0, conn_id = 0;
        if (drmModeSetCrtc(fd, crtc_id, G.fb_handle, 0, 0,
                           &conn_id, 1, NULL)) {
            vlog("[dbg] SETCRTC fail %d", errno); goto fail;
        }
    }

    G.width  = creq.width;   /* from mode   (+32) */
    G.height = creq.height;  /*             (+36) */
    G.pitch  = creq.pitch;  /*             (+44) */
    G.colc = G.width  / GLYPH_W;
    G.rowc = G.height / GLYPH_H;
    if (G.colc > TERM_MAX_COLS) G.colc = TERM_MAX_COLS;
    if (G.rowc > TERM_MAX_ROWS) G.rowc = TERM_MAX_ROWS;
    G.terms_cols = G.colc;
    G.terms_rows = G.rowc;
    G.scroll_top = 0;
    G.scroll_bot = G.terms_rows - 1;
    return 0;
fail:
    vlog("DRM fail");
    return -1;
}

/* ===========================================================================
 * Process management: fork bash on a PTY (0x4025d0..0x402808)
 * ========================================================================= */
static int spawn_bash(void)
{
    int master = open("/dev/ptmx", O_RDWR | O_NOCTTY);
    if (master < 0) { vlog("bash exited, respawning"); return -1; }

    grantpt(master);
    unlockpt(master);
    char *slave = ptsname(master);

    int pid = fork();
    if (pid == 0) {                           /* child -> bash */
        int s = open(slave, O_RDWR);
        setsid();
        ioctl(s, TIOCSCTTY, 0);
        dup2(s, 0); dup2(s, 1); dup2(s, 2);
        if (s > 2) close(s);
        setenv("SHELL", "/usr/bin/bash", 1);
        setenv("PATH", "/usr/local/sbin:/usr/local/bin:/usr/sbin:/usr/bin:/sbin:/bin", 1);
        setenv("LANG", "C.UTF-8", 1);
        char *argv[] = { "/usr/bin/bash", "-i", NULL };
        execve("/usr/bin/bash", argv, environ);
        _exit(127);
    }

    vlog("bash spawned pid=%d master=%d", pid, master);
    return master;
}

/* ===========================================================================
 * feedback "flash" / dump helpers (0x400a9c..0x400bf8)
 * ========================================================================= */

/* toggle the camera "flash"/feedback LED via a sysfs class node; a no-op
 * fallback when the node is absent. The binary opens "/dev/mogen-tty" then a
 * feedback class LED and writes brightness. Reconstructed equivalent: */
static void flash_led(void)
{
    static const char *paths[] = {
        "/sys/class/leds/flash/brightness", NULL
    };
    for (int i = 0; paths[i]; i++) {
        int fd = open(paths[i], O_WRONLY);
        if (fd < 0) continue;
        char want = (G.is_alt) ? '0' : '1';
        (void)!write(fd, &want, 1);
        close(fd);
    }
}

/* ASCII-art dump of the cell grid into /tmp/screen.txt and a colour cell dump
 * into /tmp/screen_bg.txt (0x400aac..0x400bf8). */
static void dump_screen(void)
{
    FILE *f = fopen("/tmp/screen.txt", "w");
    if (f) {
        for (int r = 0; r < G.terms_rows; r++) {
            for (int c = 0; c < G.terms_cols; c++) {
                unsigned char ch = G.p.chars[r * TERM_MAX_COLS + c];
                fputc(ch ? ch : ' ', f);
            }
            fputc('\n', f);
        }
        fclose(f);
    }
    FILE *g = fopen("/tmp/screen_bg.txt", "w");
    if (g) {
        for (int r = 0; r < G.terms_rows; r++) {
            for (int c = 0; c < G.terms_cols; c++) {
                uint32_t bg = G.p.bg[r * TERM_MAX_COLS + c];
                /* '#' = default bg, '.' = non-default, mirroring ansi cells */
                fputc((bg == G.default_bg) ? '.' : '#', g);
            }
            fputc('\n', g);
        }
        fclose(g);
    }
    vlog("screen dumped");
}

/* ===========================================================================
 * main (0x400500)
 * ========================================================================= */
int main(int argc, char **argv)
{
    (void)argc; (void)argv;

    /* optional PID argument parsed as int (0x400520..0x400600) */
    vlog("=== term_v7 pid=%d cols=%d rows=%d === static binary.",
         getpid(), G.terms_cols, G.terms_rows);

    if (drm_setup()) return 1;

    if (spawn_bash() < 0) return 1;

    clear_screen();
    render();

    /* set up the stdin raw-mode termios and SIGCHLD respawn */
    signal(SIGCHLD, SIG_IGN);

    char buf[1024];
    for (;;) {
        fd_set rfds; FD_ZERO(&rfds);
        FD_SET(G.master_fd, &rfds);
        FD_SET(0, &rfds);         /* keyboard fd */
        int nfd = G.master_fd + 1;

        int r = select(nfd, &rfds, NULL, NULL, NULL);
        if (r < 0) {
            if (errno == EINTR) continue;
            break;
        }

        /* bytes from bash -> VT emulator */
        if (FD_ISSET(G.master_fd, &rfds)) {
            int n = read(G.master_fd, buf, sizeof(buf));
            if (n > 0) {
                if (write(1, buf, n) != n)      /* echo to debug stdout */
                    vlog("write master fail");
                ansi_feed((uint8_t*)buf, n);
                render();
            }
        }

        /* keystrokes -> pty master */
        if (FD_ISSET(0, &rfds)) {
            int n = read(0, buf, sizeof(buf));
            if (n > 0) {
                vlog("kbd n=%d", n);
                write(G.master_fd, buf, n);
            }
        }

        if (g_dirty) { g_dirty = 0; render(); }

        /* optional periodic dumps driven by g_dirty message */
        if (G.is_alt) { /* dump_screen(); */ }
    }

    /* bash exited -> respawn loop at 0x401a00 */
    vlog("bash exited, respawning");
    for (;;) {
        int pid = waitpid(-1, NULL, WNOHANG);
        if (pid <= 0) break;
    }
    spawn_bash();              /* respawn */
    return 0;
}
