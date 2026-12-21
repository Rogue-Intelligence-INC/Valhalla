#ifndef WAVE_GPU_DRV_H
#define WAVE_GPU_DRV_H

#include "gpu.h"

typedef struct {
    uint32_t backend;
    uint32_t display;
    uint32_t caps;
    uint32_t vendor;
    uint32_t device;
    uint64_t vram;
    uint32_t units;
    uint32_t ready;
    uint32_t glready;
} GpuDrvCaps;

int64_t gpu_wave_cpu(uint64_t op, uint64_t n, int64_t start, int64_t step,
                     const void *a, const void *b, void *c);
typedef struct {
    int64_t ready;
    uint64_t timeout;
} GpuTransportState;

int64_t gpu_wave_transport(uint64_t mode, GpuTransportState *state,
                           const GpuJobHdr *job, const int64_t *a,
                           const int64_t *b, void *c, GpuRspHdr *reply);

#endif
