// components/recorder/include/en_markers.h
// "Important moment" markers pressed during recording (design doc FR-02, §8).
// Pure logic: no hardware, host-unit-testable.
//
// Markers are keyed to the session sample clock (the same uint64 sample space
// used by en_pack / echonote_block.sample_offset) so the phone can align them
// with audio without a separate wall clock. Presses are monotonic and debounced:
// a new marker closer than min_gap_samples to the last one is coalesced away, so
// a bouncing contact or an accidental double-press does not spam the timeline.
#pragma once

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#define EN_MARKER_MAX        64u
#define EN_MARKER_KIND_MARK  1u // user-flagged important moment

typedef struct {
    uint64_t sample; // session sample offset when the marker was pressed
    uint8_t  kind;
} en_marker_t;

typedef struct {
    en_marker_t items[EN_MARKER_MAX];
    size_t      count;
    uint64_t    min_gap_samples;
} en_marker_set_t;

// Initialise an empty timeline. min_gap_samples coalesces presses that arrive
// closer together than that many audio samples.
void en_marker_init(en_marker_set_t *set, uint64_t min_gap_samples);

// Append a marker. Returns the index (>=0) on success, -1 if the sample is
// non-monotonic or too close to the previous marker (coalesced), or -2 if the
// set is full.
int en_marker_add(en_marker_set_t *set, uint64_t sample, uint8_t kind);

size_t en_marker_count(const en_marker_set_t *set);
const en_marker_t *en_marker_at(const en_marker_set_t *set, size_t index);

// Drop all markers (used when a session is discarded / factory reset).
void en_marker_clear(en_marker_set_t *set);

// Convert a sample offset to milliseconds for a given sample rate (never 0).
uint64_t en_sample_to_ms(uint64_t sample, uint32_t rate_hz);
