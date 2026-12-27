/* Gorilla Gillo para Wii (homebrew). Feito com libogc / devkitPPC.
 * Controles: Nunchuk (stick anda), A pula, B usa/minera, setas giram a camera, HOME sai.
 * Sem Nunchuk: setas andam, 2 pula, 1 usa, + e - giram a camera. */
#include <gccore.h>
#include <ogc/lwp_watchdog.h>
#include <wiiuse/wpad.h>
#include <fat.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <stdarg.h>
#include <math.h>
#include <malloc.h>
#include <sys/stat.h>

#ifndef DEFAULT_FIFO_SIZE
#define DEFAULT_FIFO_SIZE (256 * 1024)
#endif

#ifndef PI
#define PI 3.14159265f
#endif
#define SW 640
#define SH 480
#define SEG 10
#define RING 6
#define MAXTREE 220
#define MAXBAN 30
#define MAXORE 24
#define MAXLBL 24

typedef struct { float r, g, b; } Col;

/* ---------------------------------------------------------------- video */
static void *frameBuffer[2] = { NULL, NULL };
static GXRModeObj *rmode;
static int fb = 0;
static void *gp_fifo = NULL;

/* ---------------------------------------------------------------- camera / luz */
static float camx, camy, camz, cfx, cfy, cfz;
static Col sky = { 135, 206, 235 };
static float fogNear = 55, fogFar = 140;
static float LX, LY, LZ;
static float ctab[SEG + 1], stab[SEG + 1];
static float sphx[(RING + 1) * (SEG + 1)], sphy[(RING + 1) * (SEG + 1)], sphz[(RING + 1) * (SEG + 1)], sphs[(RING + 1) * (SEG + 1)];

static void init_math(void) {
    float l = sqrtf(0.4f * 0.4f + 0.85f * 0.85f + 0.35f * 0.35f);
    LX = 0.4f / l; LY = 0.85f / l; LZ = 0.35f / l;
    for (int j = 0; j <= SEG; j++) { ctab[j] = cosf(2 * PI * j / SEG); stab[j] = sinf(2 * PI * j / SEG); }
    for (int i = 0; i <= RING; i++) {
        float lat = PI * i / RING, y = cosf(lat), r = sinf(lat);
        for (int j = 0; j <= SEG; j++) {
            int k = i * (SEG + 1) + j;
            sphx[k] = r * ctab[j]; sphy[k] = y; sphz[k] = r * stab[j];
            float d = sphx[k] * LX + sphy[k] * LY + sphz[k] * LZ;
            sphs[k] = d > 0 ? d : 0;
        }
    }
}

static int vis(float x, float y, float z, float r) {
    float dx = x - camx, dy = y - camy, dz = z - camz;
    float d2 = dx * dx + dy * dy + dz * dz, lim = fogFar + r;
    if (d2 > lim * lim) return 0;
    if (dx * cfx + dy * cfy + dz * cfz < -r) return 0;
    return 1;
}
static float fogf(float x, float y, float z) {
    float dx = x - camx, dy = y - camy, dz = z - camz;
    float f = (sqrtf(dx * dx + dy * dy + dz * dz) - fogNear) / (fogFar - fogNear);
    return f < 0 ? 0 : (f > 1 ? 1 : f);
}
static inline void colv(Col c, float sh, float fg) {
    float s = 0.42f + 0.58f * sh;
    float r = c.r * s, g = c.g * s, b = c.b * s;
    r += (sky.r - r) * fg; g += (sky.g - g) * fg; b += (sky.b - b) * fg;
    GX_Color4u8((u8)r, (u8)g, (u8)b, 255);
}

/* ---------------------------------------------------------------- primitivas 3D */
static void sph(float cx, float cy, float cz, float rxz, float ry, Col c) {
    if (!vis(cx, cy, cz, rxz > ry ? rxz : ry)) return;
    float fg = fogf(cx, cy, cz);
    GX_Begin(GX_TRIANGLES, GX_VTXFMT0, RING * SEG * 6);
    for (int i = 0; i < RING; i++)
        for (int j = 0; j < SEG; j++) {
            int a = i * (SEG + 1) + j, b = a + 1, c2 = a + SEG + 1, d = c2 + 1;
            int idx[6] = { a, c2, b, b, c2, d };
            for (int k = 0; k < 6; k++) {
                int q = idx[k];
                GX_Position3f32(cx + sphx[q] * rxz, cy + sphy[q] * ry, cz + sphz[q] * rxz);
                colv(c, sphs[q], fg);
            }
        }
    GX_End();
}

static void cone(float cx, float by, float cz, float r, float h, Col c) {
    float my = by + h * 0.5f;
    if (!vis(cx, my, cz, r > h * 0.5f ? r : h * 0.5f)) return;
    float fg = fogf(cx, my, cz), len = sqrtf(h * h + r * r);
    GX_Begin(GX_TRIANGLES, GX_VTXFMT0, SEG * 3);
    for (int j = 0; j < SEG; j++) {
        float am = 2 * PI * (j + 0.5f) / SEG;
        float sh = cosf(am) * (h / len) * LX + (r / len) * LY + sinf(am) * (h / len) * LZ;
        if (sh < 0) sh = 0;
        GX_Position3f32(cx + r * ctab[j], by, cz + r * stab[j]); colv(c, sh, fg);
        GX_Position3f32(cx + r * ctab[j + 1], by, cz + r * stab[j + 1]); colv(c, sh, fg);
        GX_Position3f32(cx, by + h, cz); colv(c, sh, fg);
    }
    GX_End();
}

static void cyl(float cx, float by, float cz, float r, float h, Col c) {
    float my = by + h * 0.5f;
    if (!vis(cx, my, cz, r > h * 0.5f ? r : h * 0.5f)) return;
    float fg = fogf(cx, my, cz);
    GX_Begin(GX_TRIANGLES, GX_VTXFMT0, SEG * 9);
    for (int j = 0; j < SEG; j++) {
        float am = 2 * PI * (j + 0.5f) / SEG;
        float sh = cosf(am) * LX + sinf(am) * LZ;
        if (sh < 0) sh = 0;
        float x0 = cx + r * ctab[j], z0 = cz + r * stab[j], x1 = cx + r * ctab[j + 1], z1 = cz + r * stab[j + 1];
        GX_Position3f32(x0, by, z0); colv(c, sh, fg);
        GX_Position3f32(x1, by, z1); colv(c, sh, fg);
        GX_Position3f32(x1, by + h, z1); colv(c, sh, fg);
        GX_Position3f32(x0, by, z0); colv(c, sh, fg);
        GX_Position3f32(x1, by + h, z1); colv(c, sh, fg);
        GX_Position3f32(x0, by + h, z0); colv(c, sh, fg);
        GX_Position3f32(cx, by + h, cz); colv(c, LY, fg);
        GX_Position3f32(x0, by + h, z0); colv(c, LY, fg);
        GX_Position3f32(x1, by + h, z1); colv(c, LY, fg);
    }
    GX_End();
}

static void box(float cx, float cy, float cz, float w, float h, float d, Col c) {
    float hx = w * 0.5f, hy = h * 0.5f, hz = d * 0.5f;
    float rad = sqrtf(hx * hx + hy * hy + hz * hz);
    if (!vis(cx, cy, cz, rad)) return;
    float fg = fogf(cx, cy, cz);
    float x0 = cx - hx, x1 = cx + hx, y0 = cy - hy, y1 = cy + hy, z0 = cz - hz, z1 = cz + hz;
    float sxp = LX > 0 ? LX : 0, sxn = -LX > 0 ? -LX : 0, syp = LY > 0 ? LY : 0, syn = -LY > 0 ? -LY : 0, szp = LZ > 0 ? LZ : 0, szn = -LZ > 0 ? -LZ : 0;
    GX_Begin(GX_QUADS, GX_VTXFMT0, 24);
    GX_Position3f32(x1, y0, z0); colv(c, sxp, fg); GX_Position3f32(x1, y1, z0); colv(c, sxp, fg); GX_Position3f32(x1, y1, z1); colv(c, sxp, fg); GX_Position3f32(x1, y0, z1); colv(c, sxp, fg);
    GX_Position3f32(x0, y0, z0); colv(c, sxn, fg); GX_Position3f32(x0, y1, z0); colv(c, sxn, fg); GX_Position3f32(x0, y1, z1); colv(c, sxn, fg); GX_Position3f32(x0, y0, z1); colv(c, sxn, fg);
    GX_Position3f32(x0, y1, z0); colv(c, syp, fg); GX_Position3f32(x1, y1, z0); colv(c, syp, fg); GX_Position3f32(x1, y1, z1); colv(c, syp, fg); GX_Position3f32(x0, y1, z1); colv(c, syp, fg);
    GX_Position3f32(x0, y0, z0); colv(c, syn, fg); GX_Position3f32(x1, y0, z0); colv(c, syn, fg); GX_Position3f32(x1, y0, z1); colv(c, syn, fg); GX_Position3f32(x0, y0, z1); colv(c, syn, fg);
    GX_Position3f32(x0, y0, z1); colv(c, szp, fg); GX_Position3f32(x1, y0, z1); colv(c, szp, fg); GX_Position3f32(x1, y1, z1); colv(c, szp, fg); GX_Position3f32(x0, y1, z1); colv(c, szp, fg);
    GX_Position3f32(x0, y0, z0); colv(c, szn, fg); GX_Position3f32(x1, y0, z0); colv(c, szn, fg); GX_Position3f32(x1, y1, z0); colv(c, szn, fg); GX_Position3f32(x0, y1, z0); colv(c, szn, fg);
    GX_End();
}

static void ground(Col a, Col b) {
    const float T = 16.0f;
    int tx0 = (int)floorf(camx / T) - 6, tz0 = (int)floorf(camz / T) - 6;
    GX_Begin(GX_QUADS, GX_VTXFMT0, 13 * 13 * 4);
    for (int i = 0; i < 13; i++)
        for (int j = 0; j < 13; j++) {
            int ix = tx0 + i, iz = tz0 + j;
            float x0 = ix * T, z0 = iz * T, x1 = x0 + T, z1 = z0 + T;
            Col c = ((ix + iz) & 1) ? b : a;
            float fg = fogf(x0 + T * 0.5f, 0, z0 + T * 0.5f);
            GX_Position3f32(x0, 0, z0); colv(c, 0.6f, fg);
            GX_Position3f32(x1, 0, z0); colv(c, 0.6f, fg);
            GX_Position3f32(x1, 0, z1); colv(c, 0.6f, fg);
            GX_Position3f32(x0, 0, z1); colv(c, 0.6f, fg);
        }
    GX_End();
}

/* ---------------------------------------------------------------- texto 2D (fonte 5x7) */
static const char FONTCH[] = " 0123456789ABCDEFGHIJKLMNOPQRSTUVWXYZ:/+-!.$,?";
static const u8 FONTD[][7] = {
    {0,0,0,0,0,0,0},
    {0x0E,0x11,0x13,0x15,0x19,0x11,0x0E},{0x04,0x0C,0x04,0x04,0x04,0x04,0x0E},{0x0E,0x11,0x01,0x02,0x04,0x08,0x1F},
    {0x1F,0x02,0x04,0x02,0x01,0x11,0x0E},{0x02,0x06,0x0A,0x12,0x1F,0x02,0x02},{0x1F,0x10,0x1E,0x01,0x01,0x11,0x0E},
    {0x06,0x08,0x10,0x1E,0x11,0x11,0x0E},{0x1F,0x01,0x02,0x04,0x08,0x08,0x08},{0x0E,0x11,0x11,0x0E,0x11,0x11,0x0E},
    {0x0E,0x11,0x11,0x0F,0x01,0x02,0x0C},
    {0x0E,0x11,0x11,0x1F,0x11,0x11,0x11},{0x1E,0x11,0x11,0x1E,0x11,0x11,0x1E},{0x0E,0x11,0x10,0x10,0x10,0x11,0x0E},
    {0x1C,0x12,0x11,0x11,0x11,0x12,0x1C},{0x1F,0x10,0x10,0x1E,0x10,0x10,0x1F},{0x1F,0x10,0x10,0x1E,0x10,0x10,0x10},
    {0x0E,0x11,0x10,0x17,0x11,0x11,0x0F},{0x11,0x11,0x11,0x1F,0x11,0x11,0x11},{0x0E,0x04,0x04,0x04,0x04,0x04,0x0E},
    {0x07,0x02,0x02,0x02,0x02,0x12,0x0C},{0x11,0x12,0x14,0x18,0x14,0x12,0x11},{0x10,0x10,0x10,0x10,0x10,0x10,0x1F},
    {0x11,0x1B,0x15,0x15,0x11,0x11,0x11},{0x11,0x11,0x19,0x15,0x13,0x11,0x11},{0x0E,0x11,0x11,0x11,0x11,0x11,0x0E},
    {0x1E,0x11,0x11,0x1E,0x10,0x10,0x10},{0x0E,0x11,0x11,0x11,0x15,0x12,0x0D},{0x1E,0x11,0x11,0x1E,0x14,0x12,0x11},
    {0x0F,0x10,0x10,0x0E,0x01,0x01,0x1E},{0x1F,0x04,0x04,0x04,0x04,0x04,0x04},{0x11,0x11,0x11,0x11,0x11,0x11,0x0E},
    {0x11,0x11,0x11,0x11,0x11,0x0A,0x04},{0x11,0x11,0x11,0x15,0x15,0x15,0x0A},{0x11,0x11,0x0A,0x04,0x0A,0x11,0x11},
    {0x11,0x11,0x11,0x0A,0x04,0x04,0x04},{0x1F,0x01,0x02,0x04,0x08,0x10,0x1F},
    {0x00,0x04,0x00,0x00,0x00,0x04,0x00},{0x01,0x01,0x02,0x04,0x08,0x10,0x10},{0x00,0x04,0x04,0x1F,0x04,0x04,0x00},
    {0x00,0x00,0x00,0x1F,0x00,0x00,0x00},{0x04,0x04,0x04,0x04,0x04,0x00,0x04},{0x00,0x00,0x00,0x00,0x00,0x0C,0x0C},
    {0x04,0x0F,0x14,0x0E,0x05,0x1E,0x04},{0x00,0x00,0x00,0x00,0x0C,0x04,0x08},{0x0E,0x11,0x01,0x02,0x04,0x00,0x04}
};
static int glyph(char ch) {
    if (ch >= 'a' && ch <= 'z') ch = (char)(ch - 32);
    if (!ch) return 0;
    const char *p = strchr(FONTCH, ch);
    return p ? (int)(p - FONTCH) : 0;
}
static float textw(const char *s, float sc) { return (float)strlen(s) * 6 * sc; }
static void text(float x, float y, float sc, const char *s, Col c) {
    for (int pass = 0; pass < 2; pass++) {
        float ox = pass == 0 ? sc * 0.8f : 0;
        int n = 0;
        for (const char *p = s; *p; p++) {
            const u8 *g = FONTD[glyph(*p)];
            for (int r = 0; r < 7; r++) for (int b = 0; b < 5; b++) if (g[r] & (16 >> b)) n++;
        }
        if (!n) return;
        GX_Begin(GX_QUADS, GX_VTXFMT0, n * 4);
        float cx = x + ox;
        for (const char *p = s; *p; p++) {
            const u8 *g = FONTD[glyph(*p)];
            for (int r = 0; r < 7; r++)
                for (int b = 0; b < 5; b++)
                    if (g[r] & (16 >> b)) {
                        float px0 = cx + b * sc, py0 = y + ox + r * sc, px1 = px0 + sc, py1 = py0 + sc;
                        u8 rr = pass ? (u8)c.r : 0, gg = pass ? (u8)c.g : 0, bb = pass ? (u8)c.b : 0;
                        GX_Position3f32(px0, py0, -1); GX_Color4u8(rr, gg, bb, 255);
                        GX_Position3f32(px1, py0, -1); GX_Color4u8(rr, gg, bb, 255);
                        GX_Position3f32(px1, py1, -1); GX_Color4u8(rr, gg, bb, 255);
                        GX_Position3f32(px0, py1, -1); GX_Color4u8(rr, gg, bb, 255);
                    }
            cx += 6 * sc;
        }
        GX_End();
    }
}
static void rect2d(float x, float y, float w, float h, Col c, u8 a) {
    GX_Begin(GX_QUADS, GX_VTXFMT0, 4);
    GX_Position3f32(x, y, -1); GX_Color4u8((u8)c.r, (u8)c.g, (u8)c.b, a);
    GX_Position3f32(x + w, y, -1); GX_Color4u8((u8)c.r, (u8)c.g, (u8)c.b, a);
    GX_Position3f32(x + w, y + h, -1); GX_Color4u8((u8)c.r, (u8)c.g, (u8)c.b, a);
    GX_Position3f32(x, y + h, -1); GX_Color4u8((u8)c.r, (u8)c.g, (u8)c.b, a);
    GX_End();
}

/* rotulos 3D projetados na tela */
typedef struct { float x, y, z; char t[24]; } Lbl;
static Lbl lbls[MAXLBL];
static int nlbl = 0;
static void addLabel(float x, float y, float z, const char *t) {
    if (nlbl >= MAXLBL) return;
    lbls[nlbl].x = x; lbls[nlbl].y = y; lbls[nlbl].z = z;
    strncpy(lbls[nlbl].t, t, 23); lbls[nlbl].t[23] = 0; nlbl++;
}
static void drawLabels(void) {
    float rx = -cfz, rz = cfx, rl = sqrtf(rx * rx + rz * rz);
    if (rl < 0.0001f) return;
    rx /= rl; rz /= rl;
    /* up = right x forward */
    float ux = rz * cfy - 0 * cfz, uy = 0 * cfx - rx * cfz, uz = rx * cfy - rz * cfx;
    float focal = (SH * 0.5f) / tanf(30.0f * PI / 180.0f);
    for (int i = 0; i < nlbl; i++) {
        float dx = lbls[i].x - camx, dy = lbls[i].y - camy, dz = lbls[i].z - camz;
        float depth = dx * cfx + dy * cfy + dz * cfz;
        if (depth < 1.0f || depth > 70.0f) continue;
        float sxp = SW * 0.5f + (dx * rx + dz * rz) * focal / depth;
        float syp = SH * 0.5f - (dx * ux + dy * uy + dz * uz) * focal / depth;
        float w = textw(lbls[i].t, 2);
        if (sxp < -w || sxp > SW + w) continue;
        Col bg = { 20, 40, 30 }, fgc = { 255, 230, 120 };
        rect2d(sxp - w * 0.5f - 4, syp - 4, w + 8, 22, bg, 190);
        text(sxp - w * 0.5f, syp, 2, lbls[i].t, fgc);
    }
}

/* ---------------------------------------------------------------- estado do jogo */
typedef struct { u32 magic; int coins, volts, xp, ban, color, bag[3]; } Save;
static Save S;
static const char *SAVEPATH = "sd:/apps/gorilagillo/save.bin";
static int fatOk = 0, dirty = 0;
static int level(void) { return S.xp / 200 + 1; }
static int levelPrice(void) { return 50 + 25 * (level() - 1); }
static int bagCount(void) { return S.bag[0] + S.bag[1] + S.bag[2]; }
static const int ORE_VAL[3] = { 10, 30, 75 };
static const int ORE_REQ[3] = { 0, 10, 20 };
static const char *ORE_NAME[3] = { "FERRO", "OURO", "DIAMANTE" };
static const Col ORE_COL[3] = { { 201, 184, 168 }, { 255, 196, 0 }, { 102, 242, 255 } };
static const Col FURS[6] = { { 107, 122, 143 }, { 230, 57, 70 }, { 53, 183, 255 }, { 46, 204, 113 }, { 155, 89, 182 }, { 255, 140, 66 } };

static void save_game(void) {
    if (!fatOk) return;
    mkdir("sd:/apps", 0777); mkdir("sd:/apps/gorilagillo", 0777);
    FILE *f = fopen(SAVEPATH, "wb");
    if (!f) return;
    S.magic = 0x47494C4F;
    fwrite(&S, sizeof(S), 1, f); fclose(f); dirty = 0;
}
static void load_game(void) {
    memset(&S, 0, sizeof(S));
    if (!fatOk) return;
    FILE *f = fopen(SAVEPATH, "rb");
    if (!f) return;
    Save t;
    if (fread(&t, sizeof(t), 1, f) == 1 && t.magic == 0x47494C4F && t.color >= 0 && t.color < 6) S = t;
    fclose(f);
}

static char msg[64];
static float msgT = 0;
static void toast(const char *fmt, ...) {
    va_list ap; va_start(ap, fmt); vsnprintf(msg, sizeof(msg), fmt, ap); va_end(ap); msgT = 3.0f;
}

static unsigned lcg = 12345;
static float rnd(void) { lcg = lcg * 1664525u + 1013904223u; return ((lcg >> 8) & 0xFFFF) / 65536.0f; }

typedef struct { float x, z, r; } Circ;
static Circ trees[MAXTREE]; static int ntrees = 0;
typedef struct { float x, z, t; int on; } Ban;
static Ban bans[MAXBAN];
typedef struct { float x, z; int type, hp; float respawn; } Ore;
static Ore ores[MAXORE]; static int nores = 0;
typedef struct { float x, z; int type; const char *name; } Station;
enum { ST_COMP, ST_REC, ST_OFI };
static Station stations[3] = { { -11, -24, ST_COMP, "COMPUTADOR" }, { 0, -24, ST_REC, "RECICLADORA" }, { 11, -24, ST_OFI, "OFICINA" } };

static float px = 0, pz = 10, py = 0, vy = 0, face = 0, camYaw = 0, anim = 0, spd01 = 0, swing = 0, mineCd = 0;
static int mode = 0; /* 0 hub, 1 caverna */
static float gateOpen = 0, tgame = 0, autosave = 0;

static void build_hub(void) {
    lcg = 777; ntrees = 0;
    for (int i = 0; i < 70; i++) {
        float a = rnd() * 2 * PI, r = 20 + rnd() * 80, x = cosf(a) * r, z = sinf(a) * r;
        if (fabsf(x) < 26 && z < -16 && z > -46) continue;
        if (x > 30 && fabsf(z) < 30) continue;
        if (fabsf(x) < 7 && z < 4 && z > -26) continue;
        if (ntrees < MAXTREE) { trees[ntrees].x = x; trees[ntrees].z = z; trees[ntrees].r = 0.9f; ntrees++; }
    }
    for (int i = 0; i < 100; i++) { /* barreira de arvores */
        float a = 2 * PI * i / 100.0f, r = 108 + (i % 2) * 2.5f;
        if (ntrees < MAXTREE) { trees[ntrees].x = cosf(a) * r; trees[ntrees].z = sinf(a) * r; trees[ntrees].r = 1.4f; ntrees++; }
    }
    lcg = 4242;
    for (int i = 0; i < MAXBAN; i++) {
        float x, z; int tries = 0;
        do { float a = rnd() * 2 * PI, r = 9 + rnd() * 85; x = cosf(a) * r; z = sinf(a) * r; tries++; }
        while (tries < 30 && ((fabsf(x) < 26 && z < -16 && z > -46) || (x > 36 && fabsf(z) < 30)));
        bans[i].x = x; bans[i].z = z; bans[i].t = 0; bans[i].on = 1;
    }
}
static void build_cave(void) {
    lcg = 99; nores = 0;
    int counts[3] = { 12, 6, 4 };
    for (int t = 0; t < 3; t++)
        for (int k = 0; k < counts[t] && nores < MAXORE; k++) {
            float x, z; int tries = 0, good;
            do {
                float a = rnd() * 2 * PI, r = 8 + rnd() * 30; x = cosf(a) * r; z = sinf(a) * r; good = 1;
                for (int j = 0; j < nores; j++) if (hypotf(ores[j].x - x, ores[j].z - z) < 4.0f) good = 0;
                if (hypotf(x, z - 36) < 6) good = 0;
                tries++;
            } while (!good && tries < 60);
            ores[nores].x = x; ores[nores].z = z; ores[nores].type = t; ores[nores].hp = 3; ores[nores].respawn = 0; nores++;
        }
}

static void go_mode(int m) {
    mode = m; vy = 0; py = 0;
    if (m == 1) { px = 0; pz = 36; face = 0; camYaw = 0; sky.r = 16; sky.g = 12; sky.b = 24; fogNear = 25; fogFar = 75; }
    else { px = 33; pz = 0; face = -PI / 2; camYaw = -PI / 2; sky.r = 135; sky.g = 206; sky.b = 235; fogNear = 55; fogFar = 140; }
}

/* ---------------------------------------------------------------- gorila (sem pernas) */
#define LOC(lx, ly, lz) x + rtx * (lx) + fwx * (lz), y + (ly), z + rtz * (lx) + fwz * (lz)
static void gorilla(float x, float y, float z, float f, Col fur, float an, float sp, float sw, int pick) {
    Col skin = { 240, 201, 165 }, ink = { 20, 16, 14 }, white = { 255, 255, 255 }, shadow = { 40, 80, 35 }, brown = { 123, 79, 42 }, steel = { 180, 190, 200 };
    float fwx = sinf(f), fwz = -cosf(f), rtx = cosf(f), rtz = sinf(f);
    float bob = 0.05f * sinf(an * 2.0f) * sp;
    sph(x, 0.03f, z, 1.0f, 0.03f, shadow);
    sph(LOC(0, 1.15f + bob, 0), 0.8f, 0.78f, fur);
    sph(LOC(0, 1.08f + bob, 0.38f), 0.52f, 0.54f, skin);
    sph(LOC(0, 2.08f + bob, 0.1f), 0.6f, 0.56f, fur);
    sph(LOC(0, 2.0f + bob, 0.42f), 0.42f, 0.37f, skin);
    for (int s = -1; s <= 1; s += 2) {
        sph(LOC(s * 0.2f, 2.16f + bob, 0.74f), 0.075f, 0.1f, ink);
        sph(LOC(s * 0.2f + s * 0.02f, 2.2f + bob, 0.8f), 0.03f, 0.035f, white);
        sph(LOC(s * 0.6f, 2.18f + bob, 0.05f), 0.18f, 0.18f, fur);
        sph(LOC(s * 0.62f, 2.18f + bob, 0.12f), 0.1f, 0.1f, skin);
    }
    sph(LOC(0, 2.0f + bob, 0.8f), 0.06f, 0.045f, ink);
    sph(LOC(0, 2.62f + bob, 0.05f), 0.16f, 0.2f, fur);
    for (int s = -1; s <= 1; s += 2) {
        float ph = an * 4.5f + (s > 0 ? 0 : PI);
        float swg = sinf(ph) * 0.6f * sp, lift = cosf(ph) * 0.4f * sp;
        if (lift < 0) lift = 0;
        float shx = s * 0.85f, shy = 1.55f + bob, shz = 0;
        float hx = s * 1.08f, hy = 0.32f + lift, hz = 0.2f + swg;
        if (s > 0 && sw > 0) { float u = sw / 0.35f; hx = 1.0f; hy = 2.2f - 1.8f * (1 - u); hz = 0.5f + 0.5f * (1 - u); }
        for (int k = 1; k <= 3; k++) {
            float t = k / 4.0f, lx = shx + (hx - shx) * t + s * 0.22f * sinf(PI * t), ly = shy + (hy - shy) * t, lz = shz + (hz - shz) * t;
            sph(LOC(lx, ly, lz), 0.28f, 0.28f, fur);
        }
        sph(LOC(shx, shy, shz), 0.34f, 0.34f, fur);
        sph(LOC(hx, hy, hz), 0.3f, 0.26f, skin);
        if (pick && s > 0) {
            for (int k = 1; k <= 4; k++) sph(LOC(hx, hy + 0.25f * k, hz), 0.07f, 0.14f, brown);
            sph(LOC(hx - 0.3f, hy + 1.05f, hz), 0.12f, 0.1f, steel);
            sph(LOC(hx, hy + 1.1f, hz), 0.12f, 0.1f, steel);
            sph(LOC(hx + 0.3f, hy + 1.05f, hz), 0.12f, 0.1f, steel);
        }
    }
}

/* ---------------------------------------------------------------- mundo */
static void draw_hub(float t) {
    Col g1 = { 95, 168, 71 }, g2 = { 86, 156, 62 };
    ground(g1, g2);
    Col trunk = { 123, 79, 42 }, leaf1 = { 47, 125, 50 }, leaf2 = { 63, 155, 59 };
    for (int i = 0; i < ntrees; i++) {
        float h = trees[i].r > 1.0f ? 1.4f : 1.0f;
        cyl(trees[i].x, 0, trees[i].z, 0.4f * h, 3.2f * h, trunk);
        cone(trees[i].x, 2.6f * h, trees[i].z, 2.2f * h, 3.4f * h, leaf1);
        cone(trees[i].x, 4.6f * h, trees[i].z, 1.6f * h, 3.0f * h, leaf2);
    }
    /* instalacao */
    Col wall = { 200, 210, 205 }, roof = { 47, 143, 91 }, dark = { 40, 50, 55 }, win = { 110, 190, 230 };
    box(0, 4.5f, -34, 36, 9, 12, wall); box(0, 9.3f, -34, 37.5f, 0.7f, 13.5f, roof);
    box(0, 2.2f, -27.9f, 7, 4.4f, 0.3f, dark);
    for (int i = -2; i <= 2; i++) if (i) box(i * 6.5f, 5.2f, -27.9f, 3, 2.2f, 0.25f, win);
    /* computador */
    Col desk = { 57, 74, 86 }, scr = { 53, 240, 160 };
    box(-11, 0.7f, -24, 3.6f, 1.4f, 1.6f, desk); box(-11, 2.4f, -24.6f, 3, 1.8f, 0.25f, dark); box(-11, 2.4f, -24.42f, 2.6f, 1.4f, 0.1f, scr);
    /* recicladora */
    Col rec = { 39, 174, 96 }, gold = { 255, 210, 63 }, slot = { 6, 18, 8 };
    box(0, 1.8f, -24, 3.6f, 3.6f, 2.8f, rec); box(0, 2.5f, -22.55f, 2.2f, 1.2f, 0.2f, slot); cyl(0, 3.6f, -24, 0.7f, 0.4f + 0.1f * sinf(t * 3), gold);
    /* oficina */
    Col ofi = { 30, 58, 76 }, brown = { 123, 79, 42 }, cyan = { 111, 231, 255 };
    box(11, 0.75f, -24, 7, 1.5f, 1.5f, ofi); box(11, 2.3f, -24, 1.6f, 0.2f, 0.2f, cyan); cyl(11, 1.5f, -24, 0.1f, 1.6f, brown);
    for (int i = 0; i < 3; i++) addLabel(stations[i].x, 5.0f, stations[i].z, stations[i].name);
    /* montanha e caverna */
    Col rock = { 125, 133, 128 }, blk = { 5, 6, 8 }, door = { 162, 59, 47 };
    cone(60, 0, 0, 17, 26, rock); cone(54, 0, 18, 11, 17, rock); cone(54, 0, -18, 11, 16, rock); cone(68, 0, 9, 15, 22, rock); cone(68, 0, -11, 15, 20, rock);
    box(43.6f, 3, 0, 3, 6, 7, blk);
    float dy = 3 + gateOpen * 6.2f;
    box(41.9f, dy, 0, 1.2f, 6, 7, door);
    addLabel(41.5f, 7.5f, 0, "CAVERNA");
    /* bananas */
    Col yel = { 255, 225, 53 };
    for (int i = 0; i < MAXBAN; i++) {
        if (!bans[i].on) continue;
        float by = 1.3f + 0.2f * sinf(t * 2 + bans[i].x);
        sph(bans[i].x, by, bans[i].z, 0.22f, 0.3f, yel);
        sph(bans[i].x + 0.25f * cosf(t), by + 0.2f, bans[i].z + 0.25f * sinf(t), 0.2f, 0.2f, yel);
        sph(bans[i].x - 0.25f * cosf(t), by + 0.2f, bans[i].z - 0.25f * sinf(t), 0.2f, 0.2f, yel);
    }
}
static void draw_cave(float t) {
    Col f1 = { 70, 66, 78 }, f2 = { 62, 58, 72 };
    ground(f1, f2);
    Col wallc = { 60, 50, 75 }, crys = { 192, 132, 252 };
    for (int i = 0; i < 44; i++) {
        float a = 2 * PI * i / 44.0f;
        cone(cosf(a) * 54, 0, sinf(a) * 54, 6, 16 + (i % 3) * 4, wallc);
        if (i % 4 == 0) cone(cosf(a) * 49, 0, sinf(a) * 49, 0.9f, 3.2f, crys);
    }
    Col stone = { 104, 97, 110 };
    for (int i = 0; i < nores; i++) {
        if (ores[i].hp <= 0) continue;
        float ox = ores[i].x, oz = ores[i].z;
        sph(ox, 0.7f, oz, 1.1f, 0.85f, stone);
        for (int k = 0; k < 5; k++) { float a = k * 1.256f; sph(ox + cosf(a) * 0.85f, 1.0f + (k % 2) * 0.55f, oz + sinf(a) * 0.85f, 0.38f, 0.46f, ORE_COL[ores[i].type]); }
    }
    Col portal = { 111, 231, 255 };
    cyl(0, 0, 42, 1.8f, 0.3f, portal); cone(0, 0.3f, 42, 0.9f, 9 + sinf(t * 3), portal);
    addLabel(0, 6.5f, 42, "SAIDA");
}

/* ---------------------------------------------------------------- entrada */
static float inSX, inSY; static int inJump, inAct, inActDown, inHome, inRotL, inRotR, inRecenter;
static void read_input(void) {
    WPAD_ScanPads();
    u32 down = WPAD_ButtonsDown(0), held = WPAD_ButtonsHeld(0);
    WPADData *wd = WPAD_Data(0);
    int nun = (wd && wd->exp.type == WPAD_EXP_NUNCHUK);
    inSX = inSY = 0; inRecenter = 0;
    if (nun) {
        float mag = wd->exp.nunchuk.js.mag, ang = wd->exp.nunchuk.js.ang * PI / 180.0f;
        if (mag > 0.12f) { if (mag > 1) mag = 1; inSX = sinf(ang) * mag; inSY = cosf(ang) * mag; }
        inRotL = (held & WPAD_BUTTON_LEFT) != 0; inRotR = (held & WPAD_BUTTON_RIGHT) != 0;
        inRecenter = (wd->exp.nunchuk.btns_held & (NUNCHUK_BUTTON_C | NUNCHUK_BUTTON_Z)) != 0;
    } else {
        if (held & WPAD_BUTTON_UP) inSY += 1;
        if (held & WPAD_BUTTON_DOWN) inSY -= 1;
        if (held & WPAD_BUTTON_LEFT) inSX -= 1;
        if (held & WPAD_BUTTON_RIGHT) inSX += 1;
        inRotL = (held & WPAD_BUTTON_MINUS) != 0; inRotR = (held & WPAD_BUTTON_PLUS) != 0;
    }
    inJump = (down & (WPAD_BUTTON_A | WPAD_BUTTON_2)) != 0;
    inAct = (down & (WPAD_BUTTON_B | WPAD_BUTTON_1)) != 0;
    inActDown = (held & (WPAD_BUTTON_B | WPAD_BUTTON_1)) != 0;
    inHome = (down & WPAD_BUTTON_HOME) != 0;
}

static void collide_circle(float x, float z, float r) {
    float dx = px - x, dz = pz - z, d = sqrtf(dx * dx + dz * dz), m = r + 0.8f;
    if (d < m) { if (d < 0.001f) { dx = 1; dz = 0; d = 1; } px = x + dx / d * m; pz = z + dz / d * m; }
}
static void collide_box(float x0, float x1, float z0, float z1) {
    float m = 0.8f;
    if (px > x0 - m && px < x1 + m && pz > z0 - m && pz < z1 + m && py < 12) {
        float l = px - (x0 - m), r = (x1 + m) - px, u = pz - (z0 - m), d = (z1 + m) - pz;
        float mn = l; int w = 0;
        if (r < mn) { mn = r; w = 1; } if (u < mn) { mn = u; w = 2; } if (d < mn) { mn = d; w = 3; }
        if (w == 0) px = x0 - m; else if (w == 1) px = x1 + m; else if (w == 2) pz = z0 - m; else pz = z1 + m;
    }
}

static const char *prompt = NULL;
static char promptbuf[64];

static void update(float dt) {
    tgame += dt; autosave += dt;
    if (msgT > 0) msgT -= dt;
    if (swing > 0) swing -= dt;
    if (mineCd > 0) mineCd -= dt;
    if (inRotL) camYaw -= 2.2f * dt;
    if (inRotR) camYaw += 2.2f * dt;
    if (inRecenter) { float d = face - camYaw; while (d > PI) d -= 2 * PI; while (d < -PI) d += 2 * PI; camYaw += d * (dt * 5 > 1 ? 1 : dt * 5); }
    float fx = sinf(camYaw), fz = -cosf(camYaw), rx = cosf(camYaw), rz = sinf(camYaw);
    float mx = fx * inSY + rx * inSX, mz = fz * inSY + rz * inSX, m = sqrtf(mx * mx + mz * mz);
    if (m > 1) { mx /= m; mz /= m; m = 1; }
    float speed = 8.5f;
    px += mx * speed * dt; pz += mz * speed * dt;
    spd01 += ((m > 0.05f ? m : 0) - spd01) * (dt * 10 > 1 ? 1 : dt * 10);
    if (m > 0.05f) {
        float target = atan2f(mx, -mz), d = target - face;
        while (d > PI) d -= 2 * PI;
        while (d < -PI) d += 2 * PI;
        face += d * (dt * 12 > 1 ? 1 : dt * 12);
        anim += dt * (0.6f + m);
    }
    if (inJump && py <= 0.001f) vy = 9.5f;
    vy -= 24 * dt; py += vy * dt;
    if (py < 0) { py = 0; vy = 0; }

    if (mode == 0) {
        for (int i = 0; i < ntrees; i++) if (fabsf(trees[i].x - px) < 6 && fabsf(trees[i].z - pz) < 6) collide_circle(trees[i].x, trees[i].z, trees[i].r);
        collide_box(-18, 18, -40, -28);
        collide_box(41.2f, 46, -3.6f, 3.6f);
        collide_box(-12.8f, -9.2f, -25, -23); collide_box(-1.8f, 1.8f, -25.4f, -22.6f); collide_box(7.5f, 14.5f, -24.8f, -23.2f);
        float r = sqrtf(px * px + pz * pz);
        if (r > 104) { px *= 104 / r; pz *= 104 / r; }
        for (int i = 0; i < MAXBAN; i++) {
            if (!bans[i].on) { bans[i].t -= dt; if (bans[i].t <= 0) bans[i].on = 1; continue; }
            if (fabsf(bans[i].x - px) < 1.7f && fabsf(bans[i].z - pz) < 1.7f && py < 2.8f) {
                bans[i].on = 0; bans[i].t = 20; S.coins += 2; S.ban++; dirty = 1;
                if (S.ban == 10) toast("CAVERNA ABERTA!"); else toast("BANANA! %d", S.ban);
            }
        }
        if (S.ban >= 10 && gateOpen < 1) { gateOpen += dt * 0.5f; if (gateOpen > 1) gateOpen = 1; }
        prompt = NULL;
        for (int i = 0; i < 3; i++) {
            if (hypotf(px - stations[i].x, pz - (stations[i].z + 2.5f)) < 3.4f) {
                if (stations[i].type == ST_COMP) { prompt = "B: MUDAR A COR DO GORILA"; if (inAct) { S.color = (S.color + 1) % 6; dirty = 1; toast("COR NOVA!"); } }
                if (stations[i].type == ST_REC) {
                    int tot = S.bag[0] * ORE_VAL[0] + S.bag[1] * ORE_VAL[1] + S.bag[2] * ORE_VAL[2];
                    snprintf(promptbuf, sizeof(promptbuf), "B: VENDER MINERIOS (%d VOLTS)", tot); prompt = promptbuf;
                    if (inAct) { if (tot > 0) { S.volts += tot; S.bag[0] = S.bag[1] = S.bag[2] = 0; dirty = 1; toast("+%d VOLTS", tot); } else toast("BOLSA VAZIA"); }
                }
                if (stations[i].type == ST_OFI) {
                    snprintf(promptbuf, sizeof(promptbuf), "B: COMPRAR NIVEL (%d VOLTS)", levelPrice()); prompt = promptbuf;
                    if (inAct) { int p = levelPrice(); if (S.volts >= p) { S.volts -= p; S.xp += 200; dirty = 1; toast("NIVEL %d!", level()); } else toast("FALTAM %d VOLTS", p - S.volts); }
                }
            }
        }
        if (hypotf(px - 39.5f, pz) < 3.6f) {
            if (S.ban >= 10) { prompt = "B: ENTRAR NA CAVERNA"; if (inAct) { go_mode(1); toast("MINERE COM O B"); } }
            else { snprintf(promptbuf, sizeof(promptbuf), "CAVERNA TRANCADA: BANANAS %d/10", S.ban); prompt = promptbuf; }
        }
    } else {
        float r = sqrtf(px * px + pz * pz);
        if (r > 46) { px *= 46 / r; pz *= 46 / r; }
        prompt = NULL;
        Ore *nearOre = NULL; float nd = 3.4f;
        for (int i = 0; i < nores; i++) {
            if (ores[i].hp <= 0) { ores[i].respawn -= dt; if (ores[i].respawn <= 0) ores[i].hp = 3; continue; }
            collide_circle(ores[i].x, ores[i].z, 0.9f);
            float d = hypotf(px - ores[i].x, pz - ores[i].z);
            if (d < nd) { nd = d; nearOre = &ores[i]; }
        }
        if (nearOre) {
            int t = nearOre->type;
            if (level() < ORE_REQ[t]) { snprintf(promptbuf, sizeof(promptbuf), "%s PRECISA NIVEL %d", ORE_NAME[t], ORE_REQ[t]); prompt = promptbuf; }
            else if (bagCount() >= 10) prompt = "BOLSA CHEIA: VENDA NA RECICLADORA";
            else {
                snprintf(promptbuf, sizeof(promptbuf), "B: MINERAR %s", ORE_NAME[t]); prompt = promptbuf;
                if (inActDown && mineCd <= 0) {
                    mineCd = 0.5f; swing = 0.35f; nearOre->hp--;
                    if (nearOre->hp <= 0) { nearOre->respawn = 40; S.bag[t]++; S.xp += 10; dirty = 1; toast("+1 %s", ORE_NAME[t]); }
                }
            }
        }
        if (hypotf(px, pz - 42) < 3.4f) { prompt = "B: SAIR DA CAVERNA"; if (inAct) { go_mode(0); } }
    }
    if (inHome) { save_game(); exit(0); }
    if (autosave > 30) { autosave = 0; if (dirty) save_game(); }
}

/* ---------------------------------------------------------------- desenho do quadro */
static void begin_frame(void) {
    GXColor bg = { (u8)sky.r, (u8)sky.g, (u8)sky.b, 255 };
    GX_SetCopyClear(bg, 0x00ffffff);
    GX_SetViewport(0, 0, rmode->fbWidth, rmode->efbHeight, 0, 1);
    GX_InvVtxCache();
    GX_SetZMode(GX_TRUE, GX_LEQUAL, GX_TRUE);
    GX_SetCullMode(GX_CULL_NONE);
}
static void end_frame(void) {
    GX_DrawDone();
    fb ^= 1;
    GX_SetZMode(GX_TRUE, GX_LEQUAL, GX_TRUE);
    GX_SetColorUpdate(GX_TRUE);
    GX_CopyDisp(frameBuffer[fb], GX_TRUE);
    VIDEO_SetNextFramebuffer(frameBuffer[fb]);
    VIDEO_Flush();
    VIDEO_WaitVSync();
}

static void render(void) {
    Mtx view, ident; Mtx44 persp, ortho;
    float dist = 7.5f, fx = sinf(camYaw), fz = -cosf(camYaw);
    camx = px - fx * dist; camz = pz - fz * dist; camy = py + 3.8f;
    float lx = px, ly = py + 1.7f, lz = pz;
    float dx = lx - camx, dy = ly - camy, dz = lz - camz, dl = sqrtf(dx * dx + dy * dy + dz * dz);
    cfx = dx / dl; cfy = dy / dl; cfz = dz / dl;
    begin_frame();
    guVector cam = { camx, camy, camz }, up = { 0, 1, 0 }, look = { lx, ly, lz };
    guLookAt(view, &cam, &up, &look);
    guPerspective(persp, 60, (f32)SW / SH, 0.3f, 300.0f);
    GX_LoadProjectionMtx(persp, GX_PERSPECTIVE);
    GX_LoadPosMtxImm(view, GX_PNMTX0);
    nlbl = 0;
    if (mode == 0) draw_hub(tgame); else draw_cave(tgame);
    gorilla(px, py, pz, face, FURS[S.color], anim, spd01, swing, mode == 1);
    /* HUD */
    guMtxIdentity(ident);
    guOrtho(ortho, 0, SH, 0, SW, 0, 10);
    GX_LoadProjectionMtx(ortho, GX_ORTHOGRAPHIC);
    GX_LoadPosMtxImm(ident, GX_PNMTX0);
    GX_SetZMode(GX_FALSE, GX_ALWAYS, GX_FALSE);
    drawLabels();
    Col white = { 255, 255, 255 }, yel = { 255, 214, 64 }, cy = { 111, 231, 255 }, lime = { 184, 242, 196 };
    char b[96];
    snprintf(b, sizeof(b), "GILLO$ %d", S.coins); text(32, 24, 3, b, yel);
    snprintf(b, sizeof(b), "VOLTS %d", S.volts); text(250, 24, 3, b, cy);
    snprintf(b, sizeof(b), "NIVEL %d  XP %d/200", level(), S.xp % 200); text(32, 54, 3, b, white);
    snprintf(b, sizeof(b), "BOLSA %d/10", bagCount()); text(32, 84, 3, b, lime);
    if (mode == 0) {
        if (S.ban < 10) snprintf(b, sizeof(b), "BANANAS %d/10 PARA ABRIR A CAVERNA", S.ban); else snprintf(b, sizeof(b), "A CAVERNA ESTA ABERTA!");
        text(32, 114, 2, b, white);
    }
    if (prompt) { float w = textw(prompt, 3); Col bg = { 20, 40, 30 }; rect2d(SW / 2 - w / 2 - 10, 380, w + 20, 34, bg, 190); text(SW / 2 - w / 2, 386, 3, prompt, white); }
    if (msgT > 0) { float w = textw(msg, 4); if (w > SW - 64) w = SW - 64; text(SW / 2 - w / 2, 160, 4, msg, yel); }
    if (tgame < 12) {
        const char *h1 = "STICK: ANDAR   A: PULAR   B: USAR", *h2 = "SETAS: CAMERA   HOME: SAIR";
        text(SW / 2 - textw(h1, 2) / 2, 424, 2, h1, white);
        text(SW / 2 - textw(h2, 2) / 2, 444, 2, h2, white);
    }
    end_frame();
}

/* ---------------------------------------------------------------- inicio */
static void init_video(void) {
    VIDEO_Init();
    WPAD_Init();
    WPAD_SetDataFormat(0, WPAD_FMT_BTNS_ACC_IR);
    rmode = VIDEO_GetPreferredMode(NULL);
    frameBuffer[0] = MEM_K0_TO_K1(SYS_AllocateFramebuffer(rmode));
    frameBuffer[1] = MEM_K0_TO_K1(SYS_AllocateFramebuffer(rmode));
    VIDEO_Configure(rmode);
    VIDEO_SetNextFramebuffer(frameBuffer[fb]);
    VIDEO_SetBlack(FALSE);
    VIDEO_Flush();
    VIDEO_WaitVSync();
    if (rmode->viTVMode & VI_NON_INTERLACE) VIDEO_WaitVSync();
    gp_fifo = memalign(32, DEFAULT_FIFO_SIZE);
    memset(gp_fifo, 0, DEFAULT_FIFO_SIZE);
    GX_Init(gp_fifo, DEFAULT_FIFO_SIZE);
    GXColor bg = { 135, 206, 235, 255 };
    GX_SetCopyClear(bg, 0x00ffffff);
    GX_SetViewport(0, 0, rmode->fbWidth, rmode->efbHeight, 0, 1);
    f32 yscale = GX_GetYScaleFactor(rmode->efbHeight, rmode->xfbHeight);
    u32 xfbHeight = GX_SetDispCopyYScale(yscale);
    GX_SetScissor(0, 0, rmode->fbWidth, rmode->efbHeight);
    GX_SetDispCopySrc(0, 0, rmode->fbWidth, rmode->efbHeight);
    GX_SetDispCopyDst(rmode->fbWidth, xfbHeight);
    GX_SetCopyFilter(rmode->aa, rmode->sample_pattern, GX_TRUE, rmode->vfilter);
    GX_SetFieldMode(rmode->field_rendering, ((rmode->viHeight == 2 * rmode->xfbHeight) ? GX_ENABLE : GX_DISABLE));
    if (rmode->aa) GX_SetPixelFmt(GX_PF_RGB565_Z16, GX_ZC_LINEAR); else GX_SetPixelFmt(GX_PF_RGB8_Z24, GX_ZC_LINEAR);
    GX_SetCullMode(GX_CULL_NONE);
    GX_CopyDisp(frameBuffer[fb], GX_TRUE);
    GX_SetDispCopyGamma(GX_GM_1_0);
    GX_ClearVtxDesc();
    GX_SetVtxDesc(GX_VA_POS, GX_DIRECT);
    GX_SetVtxDesc(GX_VA_CLR0, GX_DIRECT);
    GX_SetVtxAttrFmt(GX_VTXFMT0, GX_VA_POS, GX_POS_XYZ, GX_F32, 0);
    GX_SetVtxAttrFmt(GX_VTXFMT0, GX_VA_CLR0, GX_CLR_RGBA, GX_RGBA8, 0);
    GX_SetNumChans(1);
    GX_SetNumTexGens(0);
    GX_SetTevOrder(GX_TEVSTAGE0, GX_TEXCOORDNULL, GX_TEXMAP_NULL, GX_COLOR0A0);
    GX_SetTevOp(GX_TEVSTAGE0, GX_PASSCLR);
}

#ifdef HOST_TEST
extern int test_frame;
extern void test_report(void);
static void autoplay(void) {
    static int ore_i = 0;
    if (test_frame == 300) { S.ban = 10; px = 36.5f; pz = 0; }
    if (test_frame == 330) S.xp = 4400;
    if (mode == 1 && test_frame > 400) {
        int f = test_frame - 400;
        if (f % 120 == 0 && ore_i < nores) { px = ores[ore_i].x + 2.0f; pz = ores[ore_i].z; ore_i++; }
    }
    if (test_frame == 2600) { px = 0; pz = 41; }
    if (test_frame == 2800) { px = 0; pz = -22; }
}
#endif

int main(int argc, char **argv) {
    init_math();
    init_video();
    fatOk = fatInitDefault() ? 1 : 0;
    load_game();
    build_hub(); build_cave();
    go_mode(0);
    u64 last = gettime();
    for (;;) {
        u64 now = gettime();
        float dt = (float)ticks_to_microsecs(now - last) / 1000000.0f;
        last = now;
        if (dt > 0.05f) dt = 0.05f;
        if (dt < 0.001f) dt = 0.001f;
        read_input();
#ifdef HOST_TEST
        autoplay();
#endif
        update(dt);
        render();
#ifdef HOST_TEST
        if (++test_frame > 3000) { test_report(); printf("coins=%d volts=%d xp=%d ban=%d bag=%d/%d/%d lvl=%d mode=%d px=%.1f py=%.1f pz=%.1f\n", S.coins, S.volts, S.xp, S.ban, S.bag[0], S.bag[1], S.bag[2], level(), mode, px, py, pz); if (isnan(px) || isnan(py) || isnan(pz) || isnan(camx)) { printf("NAN!\n"); return 2; } return 0; }
#endif
    }
    return 0;
}
