/*
 * retune432 pitch shifter — WSOLA ring-buffer implementation
 *
 * Fractional-rate read through a ring buffer with cubic Hermite
 * interpolation. When write-read gap grows by PS_SPLICE_HOP beyond
 * PS_GAP_NOMINAL, a cross-correlation search finds the best splice
 * point and a raised-cosine crossfade bridges old and new read
 * positions. Splices are small (~10ms) and frequent (~0.55s) for
 * transparent audio on music at 432/440 ratio.
 */
#include "pitch_shifter.h"
#include <string.h>
#include <math.h>

static inline float cubic_hermite(float y0, float y1, float y2, float y3, float t) {
    float c0 = y1;
    float c1 = 0.5f * (y2 - y0);
    float c2 = y0 - 2.5f * y1 + 2.0f * y2 - 0.5f * y3;
    float c3 = 0.5f * (y3 - y0) + 1.5f * (y1 - y2);
    return ((c3 * t + c2) * t + c1) * t + c0;
}

static inline float ring_read(const float *ring, double pos) {
    int i0 = ((int)pos - 1) & PS_RING_MASK;
    int i1 = ((int)pos)     & PS_RING_MASK;
    int i2 = ((int)pos + 1) & PS_RING_MASK;
    int i3 = ((int)pos + 2) & PS_RING_MASK;
    float t = (float)(pos - floor(pos));
    return cubic_hermite(ring[i0], ring[i1], ring[i2], ring[i3], t);
}

static double compute_gap(int write_pos, double read_pos) {
    double gap = (double)write_pos - read_pos;
    if (gap < 0.0) gap += PS_RING_SIZE;
    return gap;
}

/* cross-correlation over one channel to find best splice offset */
static int find_best_offset(const float *ring, double old_pos, double new_pos_base,
                             int search_range) {
    float best_corr = -1e30f;
    int best_off = 0;
    int corr_len = PS_XFADE_LEN;
    int step = 2; /* check every other sample for speed */
    for (int off = -search_range; off <= search_range; off++) {
        double candidate = new_pos_base + off;
        if (candidate < 0) candidate += PS_RING_SIZE;
        float corr = 0.0f;
        for (int k = 0; k < corr_len; k += step) {
            float a = ring_read(ring, fmod(old_pos + k, (double)PS_RING_SIZE));
            float b = ring_read(ring, fmod(candidate + k, (double)PS_RING_SIZE));
            corr += a * b;
        }
        if (corr > best_corr) {
            best_corr = corr;
            best_off = off;
        }
    }
    return best_off;
}

void ps_init(pitch_shifter_t *ps, int sample_rate, int channels, double ratio) {
    memset(ps, 0, sizeof(*ps));
    ps->sample_rate = sample_rate;
    ps->channels = channels < 1 ? 1 : (channels > PS_MAX_CHANNELS ? PS_MAX_CHANNELS : channels);
    ps->ratio = ratio;
    ps->enabled = 1;
    ps->warm = 0;
    ps->warmup_remaining = PS_GAP_NOMINAL;
    ps->write_pos = 0;
    ps->read_pos = 0.0;
    ps->xfading = 0;
}

void ps_reset(pitch_shifter_t *ps) {
    for (int ch = 0; ch < ps->channels; ch++)
        memset(ps->ring[ch], 0, sizeof(ps->ring[ch]));
    ps->write_pos = 0;
    ps->read_pos = 0.0;
    ps->warm = 0;
    ps->warmup_remaining = PS_GAP_NOMINAL;
    ps->xfading = 0;
}

void ps_set_ratio(pitch_shifter_t *ps, double ratio) {
    ps->ratio = ratio;
}

void ps_process_float(pitch_shifter_t *ps, const float *in, float *out, int frames) {
    int ch_count = ps->channels;

    if (!ps->enabled || fabs(ps->ratio - 1.0) < 1e-7) {
        if (in != out)
            memcpy(out, in, (size_t)frames * (size_t)ch_count * sizeof(float));
        return;
    }

    for (int i = 0; i < frames; i++) {
        /* write input into ring */
        for (int ch = 0; ch < ch_count; ch++)
            ps->ring[ch][ps->write_pos] = in[i * ch_count + ch];
        ps->write_pos = (ps->write_pos + 1) & PS_RING_MASK;

        /* warmup: output silence while buffer fills */
        if (!ps->warm) {
            for (int ch = 0; ch < ch_count; ch++)
                out[i * ch_count + ch] = 0.0f;
            ps->warmup_remaining--;
            if (ps->warmup_remaining <= 0) {
                ps->warm = 1;
                ps->read_pos = (double)((ps->write_pos - PS_GAP_NOMINAL) & PS_RING_MASK);
            }
            continue;
        }

        /* read from ring with interpolation */
        if (ps->xfading) {
            float alpha = (float)ps->xfade_pos / (float)(PS_XFADE_LEN);
            float w = 0.5f * (1.0f - cosf((float)M_PI * alpha));
            for (int ch = 0; ch < ch_count; ch++) {
                float old_val = ring_read(ps->ring[ch],
                    fmod(ps->xfade_old_read, (double)PS_RING_SIZE));
                float new_val = ring_read(ps->ring[ch],
                    fmod(ps->xfade_new_read, (double)PS_RING_SIZE));
                out[i * ch_count + ch] = old_val * (1.0f - w) + new_val * w;
            }
            ps->xfade_old_read += ps->ratio;
            ps->xfade_new_read += ps->ratio;
            ps->xfade_pos++;
            if (ps->xfade_pos >= PS_XFADE_LEN) {
                ps->xfading = 0;
                ps->read_pos = fmod(ps->xfade_new_read, (double)PS_RING_SIZE);
            }
        } else {
            for (int ch = 0; ch < ch_count; ch++)
                out[i * ch_count + ch] = ring_read(ps->ring[ch], ps->read_pos);
            ps->read_pos += ps->ratio;
            if (ps->read_pos >= (double)PS_RING_SIZE)
                ps->read_pos -= (double)PS_RING_SIZE;
        }

        /* check gap and trigger crossfade if needed */
        if (!ps->xfading) {
            double gap = compute_gap(ps->write_pos, ps->read_pos);
            if (gap > (double)PS_GAP_TRIGGER) {
                /* splice: advance read to restore nominal gap */
                double new_read_base = (double)ps->write_pos - (double)PS_GAP_NOMINAL;
                if (new_read_base < 0.0) new_read_base += (double)PS_RING_SIZE;

                int offset = find_best_offset(ps->ring[0], ps->read_pos,
                                               new_read_base, PS_SEARCH_WIN);
                ps->xfade_old_read = ps->read_pos;
                ps->xfade_new_read = fmod(new_read_base + (double)offset,
                                          (double)PS_RING_SIZE);
                if (ps->xfade_new_read < 0.0)
                    ps->xfade_new_read += (double)PS_RING_SIZE;
                ps->xfade_pos = 0;
                ps->xfading = 1;
            }
        }
    }
}

void ps_process_s16(pitch_shifter_t *ps, const int16_t *in, int16_t *out, int frames) {
    int ch_count = ps->channels;
    int total = frames * ch_count;

    if (!ps->enabled || fabs(ps->ratio - 1.0) < 1e-7) {
        if (in != out)
            memcpy(out, in, (size_t)total * sizeof(int16_t));
        return;
    }

    float fbuf_in[4096];
    float fbuf_out[4096];
    int pos = 0;
    while (pos < frames) {
        int chunk = frames - pos;
        if (chunk * ch_count > 4096)
            chunk = 4096 / ch_count;
        for (int s = 0; s < chunk * ch_count; s++)
            fbuf_in[s] = (float)in[(pos * ch_count) + s] / 32768.0f;
        ps_process_float(ps, fbuf_in, fbuf_out, chunk);
        for (int s = 0; s < chunk * ch_count; s++) {
            float v = fbuf_out[s] * 32768.0f;
            if (v > 32767.0f) v = 32767.0f;
            if (v < -32768.0f) v = -32768.0f;
            out[(pos * ch_count) + s] = (int16_t)v;
        }
        pos += chunk;
    }
}
