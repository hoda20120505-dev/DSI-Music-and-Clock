
#include <nds.h>
#include <maxmod9.h>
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
 
static mm_word fill(mm_word len, mm_addr dest, mm_stream_formats format) {
    s16 *out = dest;
    for (mm_word i = 0; i < len; i++) {
        if (state == 1 && pos >= sy.pcm.length && !decode()) state = 3;
        if (state != 1) { *out++ = 0; *out++ = 0; continue; }
        *out++ = clip(sy.pcm.samples[0][pos]);
        *out++ = clip(sy.pcm.samples[sy.pcm.channels > 1][pos]);
        pos++;
        total++;
    }
    return len;
}
 
void pl_init(void) {
    mm_ds_system sys = {0};
    sys.fifo_channel = FIFO_MAXMOD;
    mmInit(&sys);
}
 
void pl_stop(void) {
    if (!mp3) return;
    mmStreamClose();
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
    if (!decode()) {
        mad_frame_finish(&fr);
        mad_stream_finish(&st);
        fclose(mp3);
        mp3 = NULL;
        return 0;
    }
    rate = sy.pcm.samplerate;
    state = 1;
    mm_stream s = {0};
    s.sampling_rate = rate;
    s.buffer_length = 4096;
    s.callback = fill;
    s.format = MM_STREAM_16BIT_STEREO;
    s.timer = MM_TIMER0;
    s.manual = true;
    mmStreamOpen(&s);
    return 1;
}
 
void pl_pause(void) { if (state == 1) state = 2; else if (state == 2) state = 1; }
void pl_update(void) { if (mp3) mmStreamUpdate(); }
int pl_state(void) { return state; }
int pl_seconds(void) { return rate ? total / rate : 0; }
 
