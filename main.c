#include <kernel.h>
#include <sifrpc.h>
#include <loadfile.h>
#include <libpad.h>
#include <gsKit.h>
#include <dmaKit.h>
#include <stdlib.h>

#define N 4
static char padBuf[256] __attribute__((aligned(64)));
static GSGLOBAL *gs;

static void rect(float x, float y, float w, float h, u64 c) {
    gsKit_prim_sprite(gs, x, y, x + w, y + h, 1, c);
}

static void car(float x, float y, u64 body) {
    u64 black = GS_SETREG_RGBAQ(10,10,10,0,0);
    u64 glass = GS_SETREG_RGBAQ(120,190,230,0,0);
    rect(x-4, y+8, 6, 16, black);  rect(x+38, y+8, 6, 16, black);
    rect(x-4, y+46, 6, 16, black); rect(x+38, y+46, 6, 16, black);
    rect(x, y, 40, 70, body);
    rect(x+6, y+16, 28, 14, glass);
    rect(x+6, y+48, 28, 9, glass);
}

/* cifre a 7 segmenti, senza font */
static void number(int v, float x, float y) {
    static const u8 seg[10] = {63,6,91,79,102,109,125,7,127,111};
    static const u8 r[7][4] = {{0,0,12,3},{9,0,3,11},{9,10,3,11},{0,18,12,3},
                               {0,10,3,11},{0,0,3,11},{0,9,12,3}};
    u64 white = GS_SETREG_RGBAQ(255,255,255,0,0);
    int i, s;
    for (i = 0; i < 6; i++, v /= 10)
        for (s = 0; s < 7; s++)
            if (seg[v % 10] & (1 << s))
                rect(x + (5-i)*18 + r[s][0], y + r[s][1], r[s][2], r[s][3], white);
}

/* nuova auto sopra lo schermo, distanziata dalle altre */
static void spawn(float *ex, float *ey, int i) {
    int j;
    float top = 0;
    for (j = 0; j < N; j++)
        if (j != i && ey[j] < top) top = ey[j];
    ey[i] = top - 190 - rand() % 120;
    ex[i] = 180 + (rand() % 3) * 100 + 30;
}

int main(void) {
    struct padButtonStatus b;
    float px = 300, speed = 4, scroll = 0, ex[N], ey[N];
    int i, score = 0, crash = 0;
    u32 btn, old = 0;

    SifInitRpc(0);
    SifLoadModule("rom0:SIO2MAN", 0, NULL);
    SifLoadModule("rom0:PADMAN", 0, NULL);
    padInit(0);
    padPortOpen(0, 0, padBuf);

    gs = gsKit_init_global();
    gs->PrimAlphaEnable = GS_SETTING_OFF;
    gs->ZBuffering = GS_SETTING_OFF;
    dmaKit_init(D_CTRL_RELE_OFF, D_CTRL_MFD_OFF, D_CTRL_STS_UNSPEC,
                D_CTRL_STD_OFF, D_CTRL_RCYC_8, 1 << DMA_CHANNEL_GIF);
    dmaKit_chan_init(DMA_CHANNEL_GIF);
    gsKit_init_screen(gs);
    gsKit_mode_switch(gs, GS_ONESHOT);

    for (i = 0; i < N; i++) ey[i] = 1000;
    for (i = 0; i < N; i++) spawn(ex, ey, i);

    while (1) {
        int state = padGetState(0, 0);
        btn = 0;
        if ((state == PAD_STATE_STABLE || state == PAD_STATE_FINDCTP1)
            && padRead(0, 0, &b))
            btn = 0xffff ^ b.btns;

        if (crash) {
            if (btn & ~old & PAD_START) {
                crash = 0; score = 0; speed = 4; px = 300;
                for (i = 0; i < N; i++) ey[i] = 1000;
                for (i = 0; i < N; i++) spawn(ex, ey, i);
            }
        } else {
            if (btn & PAD_LEFT)  px -= 4;
            if (btn & PAD_RIGHT) px += 4;
            if (btn & PAD_CROSS)  speed += 0.08f;
            if (btn & PAD_SQUARE) speed -= 0.15f;
            if (speed < 3) speed = 3;
            if (speed > 12) speed = 12;
            if (px < 186) px = 186;
            if (px > 434) px = 434;

            scroll += speed;
            if (scroll >= 80) scroll -= 80;

            for (i = 0; i < N; i++) {
                ey[i] += speed - 2;
                if (ey[i] > gs->Height) { spawn(ex, ey, i); score += 10; }
                if (px < ex[i] + 40 && px + 40 > ex[i] &&
                    330 < ey[i] + 70 && 400 > ey[i]) crash = 1;
            }
        }
        old = btn;

        gsKit_clear(gs, GS_SETREG_RGBAQ(30,120,40,0,0));
        rect(180, 0, 300, gs->Height, GS_SETREG_RGBAQ(70,70,75,0,0));
        rect(172, 0, 8, gs->Height, GS_SETREG_RGBAQ(230,230,230,0,0));
        rect(480, 0, 8, gs->Height, GS_SETREG_RGBAQ(230,230,230,0,0));
        for (i = -1; i < 7; i++) {
            rect(277, i*80 + scroll, 6, 40, GS_SETREG_RGBAQ(240,240,240,0,0));
            rect(377, i*80 + scroll, 6, 40, GS_SETREG_RGBAQ(240,240,240,0,0));
        }
        for (i = 0; i < N; i++)
            car(ex[i], ey[i], GS_SETREG_RGBAQ(40,80,220,0,0));
        car(px, 330, crash ? GS_SETREG_RGBAQ(255,150,0,0,0)
                           : GS_SETREG_RGBAQ(220,30,30,0,0));
        number(score, 40, 40);

        gsKit_queue_exec(gs);
        gsKit_sync_flip(gs);
    }
    return 0;
}
