#include <kernel.h>
#include <sifrpc.h>
#include <loadfile.h>
#include <sbv_patches.h>
#include <libpad.h>
#include <audsrv.h>
#include <gsKit.h>
#include <dmaKit.h>
#include <stdlib.h>

#define N 5
#define FOC 420.0f
#define RGB(r,g,b) GS_SETREG_RGBAQ(r,g,b,0x80,0)

extern unsigned char audsrv_irx[];
extern unsigned int size_audsrv_irx;

static char padBuf[256] __attribute__((aligned(64)));
static short boom[8192] __attribute__((aligned(64)));
static short bump[2048] __attribute__((aligned(64)));
static GSGLOBAL *gs;
static float camx = 0, hor;

static float SX(float x, float z) { return 320 + (x - camx) * FOC / z; }
static float SY(float y, float z) { return hor + (4.5f - y) * FOC / z; }

static void rect(float x, float y, float w, float h, u64 c) {
    gsKit_prim_sprite(gs, x, y, x + w, y + h, 1, c);
}
static void quad(float a, float b, float c, float d,
                 float e, float f, float g, float h, u64 col) {
    gsKit_prim_quad(gs, a, b, c, d, e, f, g, h, 1, col);
}
/* striscia piatta sull'asfalto */
static void flat(float x0, float x1, float z0, float z1, u64 c) {
    if (z0 < 3) z0 = 3;
    if (z1 <= z0) return;
    quad(SX(x0,z1), SY(0,z1), SX(x1,z1), SY(0,z1),
         SX(x0,z0), SY(0,z0), SX(x1,z0), SY(0,z0), c);
}
/* parete verticale rivolta verso la camera */
static void face(float x0, float x1, float y0, float y1, float z, u64 c) {
    rect(SX(x0,z), SY(y1,z), SX(x1,z) - SX(x0,z), SY(y0,z) - SY(y1,z), c);
}
static u64 shade(int r, int g, int b, int p) {
    return RGB(r * p / 100, g * p / 100, b * p / 100);
}
/* parallelepipedo: fianco visibile, tetto e retro */
static void box(float x, float y, float z, float w, float h, float d,
                int r, int g, int b) {
    float l = x - w / 2, R = x + w / 2, t = y + h, f = z + d, s;
    if (z < 3) return;
    if (l > camx || R < camx) {
        s = l > camx ? l : R;
        quad(SX(s,z), SY(t,z), SX(s,f), SY(t,f),
             SX(s,z), SY(y,z), SX(s,f), SY(y,f), shade(r,g,b,60));
    }
    quad(SX(l,f), SY(t,f), SX(R,f), SY(t,f),
         SX(l,z), SY(t,z), SX(R,z), SY(t,z), shade(r,g,b,125));
    face(l, R, y, t, z, shade(r,g,b,90));
}

static void car(float x, float z, int r, int g, int b) {
    if (z < 3) return;
    flat(x - 1.3f, x + 1.3f, z - 0.3f, z + 4.3f, RGB(35,35,38));
    box(x - 1.0f, 0, z + 3.0f, 0.5f, 0.7f, 0.8f, 20,20,20);
    box(x + 1.0f, 0, z + 3.0f, 0.5f, 0.7f, 0.8f, 20,20,20);
    box(x - 1.0f, 0, z + 0.2f, 0.5f, 0.7f, 0.8f, 20,20,20);
    box(x + 1.0f, 0, z + 0.2f, 0.5f, 0.7f, 0.8f, 20,20,20);
    box(x, 0.35f, z, 2.2f, 0.7f, 4.0f, r,g,b);
    box(x, 1.05f, z + 0.9f, 1.8f, 0.65f, 1.9f, r,g,b);
    face(x - 0.75f, x + 0.75f, 1.15f, 1.6f, z + 0.9f, RGB(110,180,220));
    face(x - 0.95f, x - 0.55f, 0.65f, 0.9f, z, RGB(255,60,40));
    face(x + 0.55f, x + 0.95f, 0.65f, 0.9f, z, RGB(255,60,40));
    face(x - 0.35f, x + 0.35f, 0.5f, 0.75f, z, RGB(230,230,230));
}

static void tree(float x, float z) {
    int i;
    box(x, 0, z, 0.6f, 1.2f, 0.6f, 110,70,30);
    if (z < 3) return;
    for (i = 0; i < 3; i++)
        gsKit_prim_triangle(gs, SX(x,z), SY(4.6f + i*0.9f, z),
            SX(x - 2 + i*0.4f, z), SY(1.0f + i*1.1f, z),
            SX(x + 2 - i*0.4f, z), SY(1.0f + i*1.1f, z),
            1, RGB(20, 80 + i*20, 35));
}

static void number(int v, float x, float y) {
    static const u8 seg[10] = {63,6,91,79,102,109,125,7,127,111};
    static const u8 r[7][4] = {{0,0,12,3},{9,0,3,11},{9,10,3,11},{0,18,12,3},
                               {0,10,3,11},{0,0,3,11},{0,9,12,3}};
    int i, s;
    for (i = 0; i < 6; i++, v /= 10)
        for (s = 0; s < 7; s++)
            if (seg[v % 10] & (1 << s))
                rect(x + (5-i)*18 + r[s][0], y + r[s][1], r[s][2], r[s][3],
                     RGB(255,255,255));
}

/* suoni generati: rumore che si spegne + tono basso */
static void make_sound(short *p, int n, int amp) {
    int i, v;
    for (i = 0; i < n; i++) {
        v = (rand() % (2 * amp) - amp) / 2 + ((i / 90) & 1 ? amp : -amp) / 2;
        p[i] = v * (n - i) / n;
    }
}

static void init_audio(void) {
    struct audsrv_fmt_t fmt;
    int ret;
    SifLoadModule("rom0:LIBSD", 0, NULL);
    SifExecModuleBuffer(audsrv_irx, size_audsrv_irx, 0, NULL, &ret);
    audsrv_init();
    fmt.freq = 22050;
    fmt.bits = 16;
    fmt.channels = 1;
    audsrv_set_format(&fmt);
    audsrv_set_volume(MAX_VOLUME);
    make_sound(boom, 8192, 26000);
    make_sound(bump, 2048, 12000);
}

static void spawn(float *ex, float *ez, int i) {
    int j;
    float far = 30;
    for (j = 0; j < N; j++)
        if (j != i && ez[j] > far) far = ez[j];
    ez[i] = far + 22 + rand() % 14;
    ex[i] = (rand() % 3 - 1) * 4.0f;
}

int main(void) {
    struct padButtonStatus pad;
    float px = 0, speed = 0.5f, scroll = 0, ex[N], ez[N];
    int i, k, n, score = 0, crash = 0, edge = 0, restart = 1;
    u32 btn, old = 0;

    SifInitRpc(0);
    sbv_patch_enable_lmb();
    SifLoadModule("rom0:SIO2MAN", 0, NULL);
    SifLoadModule("rom0:PADMAN", 0, NULL);
    padInit(0);
    padPortOpen(0, 0, padBuf);
    init_audio();

    gs = gsKit_init_global();
    gs->PrimAlphaEnable = GS_SETTING_OFF;
    gs->ZBuffering = GS_SETTING_OFF;
    dmaKit_init(D_CTRL_RELE_OFF, D_CTRL_MFD_OFF, D_CTRL_STS_UNSPEC,
                D_CTRL_STD_OFF, D_CTRL_RCYC_8, 1 << DMA_CHANNEL_GIF);
    dmaKit_chan_init(DMA_CHANNEL_GIF);
    gsKit_init_screen(gs);
    gsKit_mode_switch(gs, GS_ONESHOT);
    hor = gs->Height * 0.36f;

    while (1) {
        int state = padGetState(0, 0);
        btn = 0;
        if ((state == PAD_STATE_STABLE || state == PAD_STATE_FINDCTP1)
            && padRead(0, 0, &pad))
            btn = 0xffff ^ pad.btns;

        if (crash && (btn & ~old & PAD_START)) restart = 1;
        if (restart) {
            restart = crash = score = 0;
            px = 0; speed = 0.5f;
            for (i = 0; i < N; i++) ez[i] = 0;
            for (i = 0; i < N; i++) spawn(ex, ez, i);
        }
        if (!crash) {
            if (btn & PAD_LEFT)  px -= 0.13f;
            if (btn & PAD_RIGHT) px += 0.13f;
            if (btn & PAD_CROSS)  speed += 0.008f;
            if (btn & PAD_SQUARE) speed -= 0.02f;
            if (speed < 0.35f) speed = 0.35f;
            if (speed > 1.3f) speed = 1.3f;
            if (px > 4.8f || px < -4.8f) {
                px = px > 0 ? 4.8f : -4.8f;
                if (!edge) audsrv_play_audio((char *)bump, sizeof(bump));
                edge = 1;
                speed *= 0.99f;
            } else edge = 0;

            scroll += speed;
            while (scroll >= 16) scroll -= 16;

            for (i = 0; i < N; i++) {
                ez[i] -= speed - 0.22f;
                if (ez[i] < 3) { spawn(ex, ez, i); score += 10; }
                if (px - ex[i] < 2.2f && ex[i] - px < 2.2f &&
                    ez[i] < 13 && ez[i] > 5 && !crash) {
                    crash = 1;
                    audsrv_stop_audio();
                    audsrv_play_audio((char *)boom, sizeof(boom));
                }
            }
        }
        old = btn;
        camx = px * 0.7f;

        /* cielo, sole, montagne, prato */
        for (i = 0; i < 8; i++)
            rect(0, i * hor / 8, 640, hor / 8 + 1,
                 RGB(60 + i*20, 120 + i*15, 220 + i*3));
        rect(500, 40, 36, 36, RGB(255,230,120));
        for (i = 0; i < 6; i++) {
            float m = i * 130 - 40 - camx * 4;
            gsKit_prim_triangle(gs, m, hor, m + 90, hor - 50 - (i%3)*20,
                                m + 190, hor, 1, RGB(90,100,140));
        }
        rect(0, hor, 640, gs->Height - hor, RGB(50,140,55));

        for (k = 18; k >= 0; k--) {
            float z = k * 8 - scroll;
            if (z + 8 <= 3) continue;
            flat(-30, 30, z, z + 8, k & 1 ? RGB(50,140,55) : RGB(60,160,60));
            flat(-6.6f, 6.6f, z, z + 8, k & 1 ? RGB(210,40,40) : RGB(235,235,235));
            flat(-6, 6, z, z + 8, k & 1 ? RGB(72,72,78) : RGB(78,78,84));
            flat(-2.1f, -1.9f, z, z + 4, RGB(240,240,240));
            flat(1.9f, 2.1f, z, z + 4, RGB(240,240,240));
        }
        for (k = 18; k >= 0; k -= 2) {
            float z = k * 8 - scroll;
            tree(-11, z);
            tree(11, z);
        }

        /* auto dalla piu' lontana alla piu' vicina */
        {
            int done[N] = {0}, mine = 0;
            for (n = 0; n < N; n++) {
                int best = -1;
                for (i = 0; i < N; i++)
                    if (!done[i] && (best < 0 || ez[i] > ez[best])) best = i;
                done[best] = 1;
                if (!mine && ez[best] < 9) {
                    car(px, 9, 220, 30, 30);
                    mine = 1;
                }
                if (ez[best] < 140)
                    car(ex[best], ez[best], 40 + best*45, 90, 220 - best*40);
            }
            if (!mine) car(px, 9, 220, 30, 30);
        }

        number(score, 40, 30);
        rect(40, 62, 108, 8, RGB(30,30,30));
        rect(40, 62, speed * 83, 8, RGB(255,190,0));
        if (crash) {
            rect(0, 0, 640, 10, RGB(255,40,0));
            rect(0, gs->Height - 10, 640, 10, RGB(255,40,0));
        }

        gsKit_queue_exec(gs);
        gsKit_sync_flip(gs);
    }
    return 0;
}
