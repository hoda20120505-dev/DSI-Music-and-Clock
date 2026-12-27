#include <nds.h>
#include <nds/cothread.h>
#include <fat.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#include <dirent.h>
#include <strings.h>
#include "player.h"

static PrintConsole top, bot;

static const char *font[10] = {
    "####.##.##.####", "..#..#..#..#..#", "###..#####..###", "###..####..####",
    "#.##.####..#..#", "####..###..####", "####..####.####", "###..#..#..#..#",
    "####.#####.####", "####.####..####"};

static void drawClock(void) {
    time_t t = time(NULL);
    struct tm *m = localtime(&t);
    int d[4] = {m->tm_hour / 10, m->tm_hour % 10, m->tm_min / 10, m->tm_min % 10};
    const int x[4] = {3, 9, 19, 25};
    consoleSelect(&top);
    for (int i = 0; i < 4; i++)
        for (int r = 0; r < 5; r++) {
            printf("\x1b[%d;%dH", 7 + r, x[i]);
            for (int c = 0; c < 3; c++)
                printf("%c%c", font[d[i]][r * 3 + c], font[d[i]][r * 3 + c]);
        }
    printf("\x1b[8;16H%c\x1b[10;16H%c", m->tm_sec % 2 ? ' ' : 'o', m->tm_sec % 2 ? ' ' : 'o');
    printf("\x1b[15;11H%04d/%02d/%02d", m->tm_year + 1900, m->tm_mon + 1, m->tm_mday);
}

#define MAXSONG 100
#define ROWS 17
static char song[MAXSONG][128];
static int nsong, cur, playing = -1, page;

static void loadSongs(void) {
    DIR *d = opendir("sd:/music");
    if (!d) return;
    struct dirent *e;
    while (nsong < MAXSONG && (e = readdir(d))) {
        size_t n = strlen(e->d_name);
        if (n > 4 && n < 128 && e->d_name[0] != '.' && !strcasecmp(e->d_name + n - 4, ".mp3"))
            strcpy(song[nsong++], e->d_name);
    }
    closedir(d);
    qsort(song, nsong, 128, (int (*)(const void *, const void *))strcasecmp);
}

static void play(int i) {
    if (!nsong) return;
    cur = playing = (i + nsong) % nsong;
    char path[160];
    snprintf(path, sizeof(path), "sd:/music/%s", song[cur]);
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
    if (!nsong) printf("Put MP3 files in /music\n");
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
    videoSetMode(MODE_0_2D);
    videoSetModeSub(MODE_0_2D);
    vramSetBankA(VRAM_A_MAIN_BG);
    vramSetBankC(VRAM_C_SUB_BG);
    consoleInit(&top, 0, BgType_Text4bpp, BgSize_T_256x256, 31, 0, true, true);
    consoleInit(&bot, 0, BgType_Text4bpp, BgSize_T_256x256, 31, 0, false, true);

    consoleSelect(&bot);
    pl_init();
    if (fatInitDefault()) {
        loadSongs();
    }

    time_t last = 0;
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
        time_t now = time(NULL);
        if (now != last) {
            last = now;
            drawClock();
            redraw = 1;
        }
        if (redraw) drawPage(clear);
    }
    pl_stop();
    return 0;
}
