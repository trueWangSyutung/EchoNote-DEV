// components/recorder/en_markers.c
#include "en_markers.h"

void en_marker_init(en_marker_set_t *set, uint64_t min_gap_samples) {
    set->count = 0;
    set->min_gap_samples = min_gap_samples;
}

int en_marker_add(en_marker_set_t *set, uint64_t sample, uint8_t kind) {
    if (set->count > 0) {
        const en_marker_t *last = &set->items[set->count - 1];
        // Non-monotonic (should not happen on a live clock) or too close: coalesce.
        if (sample <= last->sample || sample - last->sample < set->min_gap_samples) {
            return -1;
        }
    }
    if (set->count >= EN_MARKER_MAX) {
        return -2;
    }
    set->items[set->count].sample = sample;
    set->items[set->count].kind = kind;
    return (int)set->count++;
}

size_t en_marker_count(const en_marker_set_t *set) {
    return set->count;
}

const en_marker_t *en_marker_at(const en_marker_set_t *set, size_t index) {
    if (index >= set->count) {
        return NULL;
    }
    return &set->items[index];
}

void en_marker_clear(en_marker_set_t *set) {
    set->count = 0;
}

uint64_t en_sample_to_ms(uint64_t sample, uint32_t rate_hz) {
    if (rate_hz == 0) {
        return 0;
    }
    return sample * 1000u / rate_hz;
}
