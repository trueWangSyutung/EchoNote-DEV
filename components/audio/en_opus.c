// components/audio/en_opus.c
#include "en_opus.h"

#include "opus.h"

bool en_opus_init(en_opus_t *e, int sample_rate, int frame_ms, int bitrate_bps)
{
    if (!e || sample_rate <= 0 || frame_ms <= 0) {
        return false;
    }
    e->enc = NULL;
    e->sample_rate = sample_rate;
    e->channels = 1;
    e->frame_samples = sample_rate * frame_ms / 1000;
    if (e->frame_samples <= 0) {
        return false;
    }

    int err = OPUS_OK;
    OpusEncoder *enc = opus_encoder_create(sample_rate, 1, OPUS_APPLICATION_VOIP, &err);
    if (err != OPUS_OK || !enc) {
        return false;
    }
    // CBR keeps block sizing predictable for the ~1 s packing policy (§5.2).
    opus_encoder_ctl(enc, OPUS_SET_BITRATE(bitrate_bps));
    opus_encoder_ctl(enc, OPUS_SET_COMPLEXITY(5));
    opus_encoder_ctl(enc, OPUS_SET_SIGNAL(OPUS_SIGNAL_VOICE));
    e->enc = enc;
    return true;
}

void en_opus_destroy(en_opus_t *e)
{
    if (e && e->enc) {
        opus_encoder_destroy((OpusEncoder *)e->enc);
        e->enc = NULL;
    }
}

int en_opus_encode(en_opus_t *e, const int16_t *pcm, uint8_t *dst, int dst_cap)
{
    if (!e || !e->enc || !pcm || !dst || dst_cap <= 0) {
        return -1;
    }
    opus_int32 n = opus_encode((OpusEncoder *)e->enc, pcm, e->frame_samples,
                               dst, dst_cap);
    return (int)n; // negative on error, byte count otherwise
}
