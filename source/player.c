#include <nds.h>
#include <stdio.h>
#include <string.h>
#include "stream.h"
#include "frame.h"
#include "synth.h"
#include "player.h"

#define INSIZE 8192
static struct mad_stream st;
static struct mad_frame fr;
static struct mad_synth sy;
static unsigned char in[INSIZE + MAD_BUFFER_GUARD];
static FILE *mp3;
static int state, pos, eof, rate;
static unsigned long total;
#define RING 32768 // stereo samples, about 0.7 s
static s16 ring[RING * 2];
static unsigned head, tail, drops;
static int ended;

static int decode(void) {
    for (;;) {
        if (!st.buffer || st.error == MAD_ERROR_BUFLEN) {
            if (eof) return 0;
            size_t keep = st.next_frame ? (size_t)(st.bufend - st.next_frame) : 0;
            if (keep >= INSIZE) keep = 0;
            if (keep) memmove(in, st.next_frame, keep);
            size_t n = fread(in + keep, 1, INSIZE - keep, mp3);
            if (n < INSIZE - keep) {
                eof = 1;
                memset(in + keep + n, 0, MAD_BUFFER_GUARD);
                n += MAD_BUFFER_GUARD;
            }
            mad_stream_buffer(&st, in, keep + n);
            st.error = MAD_ERROR_NONE;
        }
        if (mad_frame_decode(&fr, &st)) {
            if (st.error == MAD_ERROR_BUFLEN || MAD_RECOVERABLE(st.error)) continue;
            return 0;
        }
        mad_synth_frame(&sy, &fr);
        pos = 0;
        return 1;
    }
}

static s16 clip(mad_fixed_t v) {
    v >>= MAD_F_FRACBITS - 15;
    return v > 32767 ? 32767 : v < -32768 ? -32768 : v;
}

// decode ahead of playback, a few frames at a time
static void buffer(int frames) {
    while (!ended && RING - (head - tail) >= 1152) {
        if (!frames--) return;
        if (pos >= sy.pcm.length && !decode()) { ended = 1; return; }
        for (; pos < sy.pcm.length; pos++, head++) {
            s16 *o = &ring[(head % RING) * 2];
            o[0] = clip(sy.pcm.samples[0][pos]);
            o[1] = clip(sy.pcm.samples[sy.pcm.channels > 1][pos]);
        }
    }
}

// two looping hardware channels, refilled from the ARM9 side
#define N 16384
#define AHEAD 8192
static s16 left[N] __attribute__((aligned(32)));
static s16 right[N] __attribute__((aligned(32)));
static int chL = -1, chR = -1;
static unsigned long long ticks;
static u32 lastTick, written, audioEnd, period;

static void output(void) {
    u32 t = cpuGetTiming();
    ticks += (u32)(t - lastTick);
    lastTick = t;
    u32 played = ticks / period;
    if (written < played) written = played;
    while (written < played + AHEAD) {
        int i = written % N;
        if (state == 1 && tail != head) {
            left[i] = ring[(tail % RING) * 2];
            right[i] = ring[(tail % RING) * 2 + 1];
            tail++;
            total++;
            audioEnd = written + 1;
        } else {
            left[i] = right[i] = 0;
            if (state == 1 && !ended) drops++;
        }
        written++;
    }
    DC_FlushRange(left, sizeof(left));
    DC_FlushRange(right, sizeof(right));
    if (state == 1 && ended && tail == head && played >= audioEnd) state = 3;
}

void pl_init(void) {
    setCpuClock(true);
    soundEnable();
}

void pl_stop(void) {
    if (!mp3) return;
    soundKill(chL);
    soundKill(chR);
    cpuEndTiming();
    mad_frame_finish(&fr);
    mad_stream_finish(&st);
    fclose(mp3);
    mp3 = NULL;
    state = 0;
}

int pl_play(const char *path) {
    pl_stop();
    mp3 = fopen(path, "rb");
    if (!mp3) return 0;
    unsigned char h[10];
    long skip = 0;
    if (fread(h, 1, 10, mp3) == 10 && !memcmp(h, "ID3", 3))
        skip = 10 + ((h[6] << 21) | (h[7] << 14) | (h[8] << 7) | h[9]);
    fseek(mp3, skip, SEEK_SET);
    mad_stream_init(&st);
    mad_frame_init(&fr);
    mad_synth_init(&sy);
    eof = 0;
    total = 0;
    head = tail = drops = 0;
    ended = 0;
    if (!decode()) {
        mad_frame_finish(&fr);
        mad_stream_finish(&st);
        fclose(mp3);
        mp3 = NULL;
        return 0;
    }
    rate = sy.pcm.samplerate;
    buffer(1000);
    state = 1;
    // same divider as the sound hardware, so there is no drift
    period = 2 * ((BUS_CLOCK / 2) / rate);
    ticks = 0;
    written = audioEnd = 0;
    lastTick = 0;
    cpuStartTiming(0);
    output();
    chL = soundPlaySample(left, SoundFormat_16Bit, sizeof(left), rate, 127, 0, true, 0);
    chR = soundPlaySample(right, SoundFormat_16Bit, sizeof(right), rate, 127, 127, true, 0);
    return 1;
}

void pl_pause(void) { if (state == 1) state = 2; else if (state == 2) state = 1; }
void pl_update(void) {
    if (!mp3) return;
    output();
    buffer(6);
    output();
}
int pl_rate(void) { return rate; }
int pl_drops(void) { return drops; }
int pl_state(void) { return state; }
int pl_seconds(void) { return rate ? total / rate : 0; }
