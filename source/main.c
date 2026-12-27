#include <nds.h>
#include <nds/cothread.h>
#include <dswifi9.h>
#include <fat.h>
#include <netinet/in.h>
#include <sys/socket.h>
#include <sys/ioctl.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#include <dirent.h>
#include <strings.h>
#include "player.h"

#define MAXDEV 6
typedef struct { char key[96], name[24]; int pct, conn, chg; time_t seen; } Dev;
static Dev dev[MAXDEV];
static int ndev;
static char group[64];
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

// RTWSB1|group|selfId|id|name|pct|conn|chg|time
static void handle(char *s) {
    char *f[9];
    int n = 0;
    f[n++] = s;
    for (; *s && n < 9; s++)
        if (*s == '|') { *s = 0; f[n++] = s + 1; }
    if (n < 9 || strcmp(f[0], "RTWSB1")) return;
    if (group[0] && strcmp(f[1], group)) return;
    char key[96];
    snprintf(key, sizeof(key), "%s/%s", f[2], f[3]);
    int i = 0;
    while (i < ndev && strcmp(dev[i].key, key)) i++;
    if (i == MAXDEV) return;
    if (i == ndev) ndev++;
    Dev *d = &dev[i];
    strcpy(d->key, key);
    int j = 0;
    for (const unsigned char *p = (unsigned char *)f[4]; *p && j < 23; p++) {
        if (*p < 0x80) d->name[j++] = *p;
        else if (*p >= 0xC0) d->name[j++] = '?';
    }
    d->name[j] = 0;
    d->pct = atoi(f[5]);
    d->conn = f[6][0] == '1';
    d->chg = f[7][0] == '1';
    d->seen = time(NULL);
}

static void drawList(void) {
    consoleSelect(&bot);
    printf("\x1b[0;0HBattery  group: %.14s\n\n", group[0] ? group : "(all)");
    if (!ndev) printf("Waiting...\n");
    for (int i = 0; i < ndev; i++) {
        Dev *d = &dev[i];
        int p = d->pct < 0 ? 0 : d->pct > 100 ? 100 : d->pct;
        int color = p >= 50 ? 32 : p > 20 ? 33 : 31;
        printf("%-22.22s%-4s\n", d->name, d->chg ? " CHG" : "");
        printf("\x1b[%d;1m", color);
        for (int k = 0; k < 20; k++) putchar(k < p / 5 ? '#' : '-');
        if (d->pct < 0) printf("  --%%");
        else printf(" %3d%%", p);
        printf("\x1b[37;1m%-4s %ds   \n", d->conn ? "" : " off", (int)(time(NULL) - d->seen));
    }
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

// lower part of the top screen: now playing and lowest battery
static void drawStatus(void) {
    consoleSelect(&top);
    printf("\x1b[18;1H%-6s", pl_state() == 1 ? "PLAY" : pl_state() == 2 ? "PAUSE" : "STOP");
    printf("\x1b[19;1H");
    printName(playing >= 0 ? song[playing] : "");
    int low = -1;
    for (int i = 0; i < ndev; i++)
        if (dev[i].conn && dev[i].pct >= 0 && (low < 0 || dev[i].pct < dev[low].pct)) low = i;
    if (low >= 0) printf("\x1b[22;1H%-22.22s %3d%%", dev[low].name, dev[low].pct);
    else printf("\x1b[22;1H%30s", "");
}

static void drawPage(int sock, int clear) {
    consoleSelect(&bot);
    if (clear) printf("\x1b[2J");
    if (page == 0) drawMusic();
    else if (page == 1) {
        if (sock >= 0) drawList();
        else printf("\x1b[0;0HWi-Fi failed");
    } else drawCalendar();
    consoleSelect(&bot);
    static const char *tab[3] = {" MUSIC  ", "BATTERY ", "CALENDAR"};
    for (int i = 0; i < 3; i++) {
        printf("\x1b[23;%dH%c%s", i * 11, i == page ? '[' : ' ', tab[i]);
        if (i < 2) putchar(i == page ? ']' : ' ');
    }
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
        FILE *fp = fopen("sd:/rtws.txt", "r");
        if (fp) {
            if (fgets(group, sizeof(group), fp)) group[strcspn(group, "\r\n")] = 0;
            fclose(fp);
        }
    }
    printf("Connecting Wi-Fi...\n");
    int sock = -1;
    if (Wifi_InitDefault(WFC_CONNECT | WIFI_ATTEMPT_DSI_MODE)) {
        sock = socket(AF_INET, SOCK_DGRAM, 0);
        struct sockaddr_in a = {0};
        a.sin_family = AF_INET;
        a.sin_port = htons(48731);
        a.sin_addr.s_addr = INADDR_ANY;
        int on = 1;
        if (bind(sock, (struct sockaddr *)&a, sizeof(a)) < 0) sock = -1;
        else ioctl(sock, FIONBIO, &on);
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
        if (k & KEY_SELECT) to = (page + 1) % 3;
        touchPosition t = {0};
        if (k & KEY_TOUCH) {
            touchRead(&t);
            if (t.py >= 176) to = t.px / 86;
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
        if (sock >= 0) {
            char buf[512];
            int len = recv(sock, buf, sizeof(buf) - 1, 0);
            if (len > 0) { buf[len] = 0; handle(buf); }
        }
        time_t now = time(NULL);
        if (now != last) {
            last = now;
            drawClock();
            redraw = 1;
        }
        if (redraw) drawPage(sock, clear);
    }
    pl_stop();
    return 0;
}
