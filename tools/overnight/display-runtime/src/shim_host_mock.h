#ifndef VNC_SHIM_HOST_MOCK_H
#define VNC_SHIM_HOST_MOCK_H
/* Host-only x86_64 test fixtures; never included in the target AArch64 build. */
#include <stdint.h>
#include <stddef.h>

typedef struct AHardwareBuffer {
    unsigned char *data;
    uint32_t width, height, rowStride;
    int id, locked, unlocks;
} AHardwareBuffer;

typedef struct AHardwareBuffer_Desc {
    uint32_t width, height, layers, format;
    uint64_t usage;
    uint32_t stride, rfu0;
    uint64_t rfu1;
} AHardwareBuffer_Desc;

typedef struct AHardwareBuffer_Plane {
    void *data;
    uint32_t pixelStride, rowStride;
} AHardwareBuffer_Plane;

typedef struct AHardwareBuffer_Planes {
    uint32_t planeCount;
    AHardwareBuffer_Plane planes[4];
} AHardwareBuffer_Planes;

#define AHARDWAREBUFFER_FORMAT_R8G8B8A8_UNORM 1u
#define AHARDWAREBUFFER_USAGE_CPU_WRITE_OFTEN (3UL << 4)
#define AHARDWAREBUFFER_USAGE_GPU_SAMPLED_IMAGE (1UL << 8)

void host_mock_log(char level, const char *fmt, ...);
const char *host_mock_property(const char *name);
int AHardwareBuffer_allocate(const AHardwareBuffer_Desc *, AHardwareBuffer **);
int AHardwareBuffer_lockPlanes(AHardwareBuffer *, uint64_t, int32_t, const void *, AHardwareBuffer_Planes *);
int AHardwareBuffer_unlock(AHardwareBuffer *, int32_t *);
void AHardwareBuffer_release(AHardwareBuffer *);
#endif
