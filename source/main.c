#include <nds.h>
#include <nds/cothread.h>
#include <fat.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#include <math.h>
#include <dirent.h>
#include <strings.h>
#include "player.h"

static PrintConsole top, bot;

static const signed char digit[10][40] = {
    {20,0,32,4,38,14,40,32,38,50,32,60,20,64,8,60,2,50,0,32,2,14,8,4,20,0,-1},
    {8,12,24,0,24,64,-1},
    {3,16,6,7,13,1,21,0,31,3,37,11,37,21,32,30,2,64,40,64,-1},
    {4,9,11,2,20,0,31,3,36,11,35,22,28,29,16,31,29,33,37,40,39,49,34,59,21,64,10,62,2,54,-1},
    {31,64,31,0,0,45,40,45,-1},
    {35,0,8,0,4,31,12,25,22,23,34,28,39,42,35,57,21,64,10,62,3,55,-1},
    {30,0,16,14,6,28,1,43,5,57,20,64,34,59,39,45,34,31,21,26,9,30,2,39,-1},
    {1,0,39,0,15,64,-1},
    {20,0,32,4,36,15,31,26,20,30,9,26,4,15,8,4,20,0,20,30,34,35,39,47,34,59,20,64,6,59,1,47,6,35,20,30,-1},
    {10,64,24,50,34,36,39,21,35,7,20,0,6,5,1,19,6,33,19,38,31,34,38,25,-1},
};
#define CW 256
#define CH 80
static u8 canvas[CW * CH] __attribute__((aligned(32)));
static int clockBg;

// anti-aliased round stroke
static void line(float ax, float ay, float bx, float by, float r) {
    int x0 = (ax < bx ? ax : bx) - r - 1, x1 = (ax > bx ? ax : bx) + r + 1;
    int y0 = (ay < by ? ay : by) - r - 1, y1 = (ay > by ? ay : by) + r + 1;
    float dx = bx - ax, dy = by - ay, len = dx * dx + dy * dy;
    for (int y = y0; y <= y1; y++)
        for (int x = x0; x <= x1; x++) {
            if (x < 0 || y < 0 || x >= CW || y >= CH) continue;
            float u = len > 0 ? ((x - ax) * dx + (y - ay) * dy) / len : 0;
            u = u < 0 ? 0 : u > 1 ? 1 : u;
            float ex = x - ax - u * dx, ey = y - ay - u * dy;
            float c = r + 0.5f - sqrtf(ex * ex + ey * ey);
            int v = c >= 1 ? 7 : c <= 0 ? 0 : (int)(c * 7);
            if (v > canvas[y * CW + x]) canvas[y * CW + x] = v;
        }
}

static void drawClock(void) {
    static int lastMin = -1;
    time_t t = time(NULL);
    struct tm *m = localtime(&t);
    consoleSelect(&top);
    printf("\x1b[15;11H%04d/%02d/%02d", m->tm_year + 1900, m->tm_mon + 1, m->tm_mday);
    if (m->tm_min == lastMin) return;
    lastMin = m->tm_min;
    int d[4] = {m->tm_hour / 10, m->tm_hour % 10, m->tm_min / 10, m->tm_min % 10};
    const int x[4] = {20, 72, 144, 196};
    memset(canvas, 0, sizeof(canvas));
    for (int i = 0; i < 4; i++) {
        const signed char *p = digit[d[i]];
        for (; p[2] >= 0; p += 2)
            line(x[i] + p[0], 8 + p[1], x[i] + p[2], 8 + p[3], 3.0f);
    }
    line(128, 28, 128, 28, 4.5f);
    line(128, 58, 128, 58, 4.5f);
    DC_FlushRange(canvas, sizeof(canvas));
    dmaCopy(canvas, (u8 *)bgGetGfxPtr(clockBg) + 32 * CW, sizeof(canvas));
}

#define MAXSONG 100
#define ROWS 17
static char song[MAXSONG][256];
static const char *musicDir = "";
static char songError[64] = "SD card error";
static int nsong, cur, playing = -1, page;

static void loadSongs(void) {
    static const char *dirs[] = {"sd:/music", "/music", "fat:/music"};
    DIR *d = NULL;
    for (int i = 0; i < 3 && !d; i++)
        if ((d = opendir(dirs[i]))) musicDir = dirs[i];
    if (!d) {
        strcpy(songError, "No /music folder");
        return;
    }
    struct dirent *e;
    int other = 0;
    while (nsong < MAXSONG && (e = readdir(d))) {
        size_t n = strlen(e->d_name);
        if (e->d_name[0] == '.') continue;
        if (n > 4 && n < 256 && !strcasecmp(e->d_name + n - 4, ".mp3"))
            strcpy(song[nsong++], e->d_name);
        else other++;
    }
    closedir(d);
    snprintf(songError, sizeof(songError), "No .mp3 (other files: %d)", other);
    qsort(song, nsong, 256, (int (*)(const void *, const void *))strcasecmp);
}

static void play(int i) {
    if (!nsong) return;
    cur = playing = (i + nsong) % nsong;
    char path[300];
    snprintf(path, sizeof(path), "%s/%s", musicDir, song[cur]);
    if (!pl_play(path)) playing = -1;
}

static void printName(const char *p) {
    int j = 0;
    for (; *p && j < 29; p++) {
        unsigned char c = *p;
        if (c < 0x80) { putchar(c); j++; }
        else if (c >= 0xC0) { putchar('?'); j++; }
    }
    while (j++ < 29) putchar(' ');
}

static void drawMusic(void) {
    consoleSelect(&bot);
    int s = pl_seconds();
    printf("\x1b[0;0H%s %d:%02d   \n\n",
           pl_state() == 1 ? "PLAY " : pl_state() == 2 ? "PAUSE" : "STOP ", s / 60, s % 60);
    if (playing >= 0) printf("\x1b[1;0H%dHz drop:%d    \n", pl_rate(), pl_drops());
    printf("\x1b[2;0H");
    if (!nsong) printf("%s\n", songError);
    int first = cur / ROWS * ROWS;
    for (int i = first; i < nsong && i < first + ROWS; i++) {
        printf("%c%c", i == cur ? '>' : ' ', i == playing ? '*' : ' ');
        printName(song[i]);
        putchar('\n');
    }
    for (int i = nsong - first; i < ROWS; i++) if (i >= 0) printf("%31s\n", "");
    printf("\x1b[21;0HA:play X:pause B:stop L/R:skip");
}

static void drawCalendar(void) {
    static const char *wd = " Su  Mo  Tu  We  Th  Fr  Sa";
    time_t t = time(NULL);
    struct tm m = *localtime(&t);
    int y = m.tm_year + 1900, mon = m.tm_mon;
    int len[12] = {31, 28, 31, 30, 31, 30, 31, 31, 30, 31, 30, 31};
    if ((y % 4 == 0 && y % 100) || y % 400 == 0) len[1] = 29;
    int first = (m.tm_wday - (m.tm_mday - 1) % 7 + 7) % 7;
    consoleSelect(&bot);
    printf("\x1b[2;12H%04d / %02d\x1b[5;2H%s", y, mon + 1, wd);
    for (int d = 1; d <= len[mon]; d++) {
        int p = first + d - 1;
        printf("\x1b[%d;%dH", 7 + p / 7 * 2, 2 + p % 7 * 4);
        if (d == m.tm_mday) printf("\x1b[33;1m[%2d]\x1b[37;1m", d);
        else printf(" %2d ", d);
    }
}

// lower part of the top screen: now playing
static void drawStatus(void) {
    consoleSelect(&top);
    printf("\x1b[18;1H%-6s", pl_state() == 1 ? "PLAY" : pl_state() == 2 ? "PAUSE" : "STOP");
    printf("\x1b[19;1H");
    printName(playing >= 0 ? song[playing] : "");
}

static void drawPage(int clear) {
    consoleSelect(&bot);
    if (clear) printf("\x1b[2J");
    if (page == 0) drawMusic();
    else drawCalendar();
    consoleSelect(&bot);
    printf("\x1b[23;2H%s", page == 0 ? "[ MUSIC ]        CALENDAR " : "  MUSIC         [CALENDAR]");
    drawStatus();
}

int main(void) {
    videoSetMode(MODE_5_2D);
    videoSetModeSub(MODE_0_2D);
    vramSetBankA(VRAM_A_MAIN_BG);
    vramSetBankC(VRAM_C_SUB_BG);
    consoleInit(&top, 0, BgType_Text4bpp, BgSize_T_256x256, 31, 0, true, true);
    consoleInit(&bot, 0, BgType_Text4bpp, BgSize_T_256x256, 31, 0, false, true);
    clockBg = bgInit(3, BgType_Bmp8, BgSize_B8_256x256, 4, 0);
    dmaFillHalfWords(0, bgGetGfxPtr(clockBg), 256 * 256);
    for (int i = 1; i < 8; i++) BG_PALETTE[i] = RGB15(i * 31 / 7, i * 31 / 7, i * 31 / 7);

    consoleSelect(&bot);
    pl_init();
    if (fatInitDefault()) {
        loadSongs();
    }

    int last = 29;
    consoleSelect(&bot);
    printf("\x1b[2J");
    while (1) {
        cothread_yield();
        swiWaitForVBlank();
        scanKeys();
        int k = keysDown(), redraw = 0, clear = 0;
        if (k & KEY_START) break;
        pl_update();
        if (pl_state() == 3) { play(playing + 1); redraw = 1; }
        int to = page;
        if (k & KEY_SELECT) to = !page;
        touchPosition t = {0};
        if (k & KEY_TOUCH) {
            touchRead(&t);
            if (t.py >= 176) to = t.px >= 128;
        }
        if (to != page) { page = to; redraw = clear = 1; }
        if (k & (KEY_L | KEY_R)) { play((playing < 0 ? cur : playing) + (k & KEY_R ? 1 : -1)); redraw = 1; }
        if (k & KEY_B) { pl_stop(); playing = -1; redraw = 1; }
        if (k & KEY_X) { pl_pause(); redraw = 1; }
        if (page == 0 && nsong) {
            if (k & KEY_UP) { cur = (cur + nsong - 1) % nsong; redraw = 1; }
            if (k & KEY_DOWN) { cur = (cur + 1) % nsong; redraw = 1; }
            if (k & KEY_A) { play(cur); redraw = 1; }
            if (k & KEY_TOUCH) {
                int i = cur / ROWS * ROWS + t.py / 8 - 2;
                if (t.py >= 16 && t.py < 16 + ROWS * 8 && i < nsong) { play(i); redraw = 1; }
            }
        }
        if (++last >= 30) { // twice a second, even if the RTC stops
            last = 0;
            drawClock();
            redraw = 1;
        }
        if (redraw) drawPage(clear);
    }
    pl_stop();
    return 0;
}
