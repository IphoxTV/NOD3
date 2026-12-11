#ifndef NOD3_LIVE_STUDIO_H
#define NOD3_LIVE_STUDIO_H

#include <stdint.h>
#include <stdbool.h>
#include <string.h>
#include "nod3_runtime.h"

typedef struct {
    char     name[64];
    uint64_t merkle_hash;
    double   live_val;
    double   prev_state;
    double   iv_lo, iv_hi;
    uint32_t wcet_cycles;
    bool     kept_state;
} N3LiveNodeTelemetry;

typedef struct {
    uint64_t            edit_epoch;
    uint32_t            node_count;
    N3LiveNodeTelemetry nodes[64];
    uint32_t            total_wcet_cycles;
    double              total_wcet_us;
    bool                all_proofs_valid;
    char                live_diag[160];
} N3LiveStudioFrame;

static inline void n3_frame_init(N3LiveStudioFrame* frame) {
    memset(frame, 0, sizeof(*frame));
    frame->all_proofs_valid = true;
}

static inline void n3_frame_record_node(
    N3LiveStudioFrame* frame,
    const char* name,
    double val,
    N3Interval iv,
    uint32_t cycles
) {
    if (frame->node_count >= 64) return;
    N3LiveNodeTelemetry* nt = &frame->nodes[frame->node_count++];
    strncpy(nt->name, name, sizeof(nt->name) - 1);
    nt->name[sizeof(nt->name) - 1] = '\0';
    nt->merkle_hash = n3_merkle_fnv1a64(name, frame->node_count * 2654435761ULL);
    nt->live_val = val;
    nt->prev_state = val;
    nt->iv_lo = iv.lo;
    nt->iv_hi = iv.hi;
    nt->wcet_cycles = cycles;
    nt->kept_state = true;
    frame->total_wcet_cycles += cycles;
    frame->total_wcet_us = (double)frame->total_wcet_cycles / 3200.0;
}

static inline bool n3_live_hotswap_commit(
    N3LiveStudioFrame* restrict running,
    N3LiveStudioFrame* restrict staged
) {
    for (uint32_t i = 0; i < staged->node_count; ++i) {
        staged->nodes[i].kept_state = false;
        for (uint32_t j = 0; j < running->node_count; ++j) {
            if (strcmp(staged->nodes[i].name, running->nodes[j].name) == 0) {
                staged->nodes[i].prev_state = running->nodes[j].prev_state;
                staged->nodes[i].kept_state = true;
                break;
            }
        }
    }
    if (!staged->all_proofs_valid) return false;
    staged->edit_epoch = running->edit_epoch + 1ULL;
    *running = *staged;
    return true;
}

#endif /* NOD3_LIVE_STUDIO_H */
