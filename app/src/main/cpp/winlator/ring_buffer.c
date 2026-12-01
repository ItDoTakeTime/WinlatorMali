#include <unistd.h>
#include <stdio.h>
#include <stdbool.h>
#include <stdint.h>
#include <stdlib.h>
#include <string.h>
#include <stddef.h>
#include <pthread.h>
#include <sys/mman.h>

#include "ring_buffer.h"
#include "time_utils.h"
#include "events.h"

#define STRUCT_OFFSETS() \
    struct Offsets { \
        uint32_t head; \
        uint32_t tail; \
        uint32_t status; \
        void* buffer; \
    }

#ifdef __ANDROID__
#include <android/log.h>
#define debug_printf(...) __android_log_print(ANDROID_LOG_DEBUG, "System.out", __VA_ARGS__)
#else
#define debug_printf(...) fprintf(stderr, __VA_ARGS__)
#endif

void RingBuffer_setHead(RingBuffer* ring, uint32_t head) {
    atomic_store_explicit(ring->head, head, memory_order_release);
}

uint32_t RingBuffer_getHead(RingBuffer* ring) {
    return atomic_load_explicit(ring->head, memory_order_acquire);
}

void RingBuffer_setTail(RingBuffer* ring, uint32_t tail) {
    return atomic_store_explicit(ring->tail, tail, memory_order_release);
}

uint32_t RingBuffer_getTail(RingBuffer* ring) {
    return atomic_load_explicit(ring->tail, memory_order_acquire);
}

void RingBuffer_setStatus(RingBuffer* ring, uint32_t status) {
    atomic_fetch_or_explicit(ring->status, status, memory_order_seq_cst);
}

void RingBuffer_unsetStatus(RingBuffer* ring, uint32_t status) {
    atomic_fetch_and_explicit(ring->status, ~status, memory_order_seq_cst);
}

bool RingBuffer_hasStatus(RingBuffer* ring, uint32_t status) {
    return (atomic_load_explicit(ring->status, memory_order_seq_cst) & status);
}

RingBuffer* RingBuffer_create(int shmFd, uint32_t bufferSize) {
    STRUCT_OFFSETS();

    uint32_t shmSize = RingBuffer_getSHMemSize(bufferSize);
    if (shmFd < 0 || shmSize == 0) return NULL;

    void* sharedData = mmap(NULL, (size_t)shmSize, PROT_READ | PROT_WRITE, MAP_SHARED, shmFd, 0);
    if (sharedData == MAP_FAILED) return NULL;

    RingBuffer* ring = calloc(1, sizeof(RingBuffer));
    if (!ring) {
        munmap(sharedData, (size_t)shmSize);
        return NULL;
    }
    if (pthread_mutex_init(&ring->writeMutex, NULL) != 0) {
        munmap(sharedData, (size_t)shmSize);
        free(ring);
        return NULL;
    }

    memset(sharedData, 0, (size_t)shmSize);
    ring->sharedData = sharedData;
    ring->head = (atomic_uint*)((char*)sharedData + offsetof(struct Offsets, head));
    ring->tail = (atomic_uint*)((char*)sharedData + offsetof(struct Offsets, tail));
    ring->status = (atomic_uint*)((char*)sharedData + offsetof(struct Offsets, status));
    ring->buffer = (char*)sharedData + offsetof(struct Offsets, buffer);
    ring->bufferSize = bufferSize;

    atomic_init(ring->head, 0u);
    atomic_init(ring->tail, 0u);
    atomic_init(ring->status, RING_STATUS_IDLE);

    /*
     * The indices and status live in MAP_SHARED memory and are accessed by
     * multiple processes. Non-lock-free atomics may use process-local locks,
     * which are not suitable for this shared-memory protocol.
     */
    if (!atomic_is_lock_free(ring->head) ||
        !atomic_is_lock_free(ring->tail) ||
        !atomic_is_lock_free(ring->status)) {
        munmap(sharedData, (size_t)shmSize);
        pthread_mutex_destroy(&ring->writeMutex);
        free(ring);
        return NULL;
    }

    return ring;
}

static bool RingBuffer_isValid(const RingBuffer* ring) {
    return ring && ring->head && ring->tail && ring->status && ring->buffer &&
           ring->bufferSize != 0 && (ring->bufferSize & (ring->bufferSize - 1)) == 0;
}

uint32_t RingBuffer_size(RingBuffer* ring) {
    if (!RingBuffer_isValid(ring)) return UINT32_MAX;
    uint32_t used = RingBuffer_getTail(ring) - RingBuffer_getHead(ring);
    return used <= ring->bufferSize ? used : UINT32_MAX;
}

uint32_t RingBuffer_freeSpace(RingBuffer* ring) {
    if (!RingBuffer_isValid(ring)) return 0;
    uint32_t used = RingBuffer_size(ring);
    return used <= ring->bufferSize ? ring->bufferSize - used : 0;
}

bool RingBuffer_read(RingBuffer* ring, void* data, uint32_t size) {
    if (!RingBuffer_isValid(ring) || (size > 0 && !data)) return false;
    if (size == 0) return true;
    if (size > ring->bufferSize) {
        debug_printf("ring: buffer overflow on read (%d/%d)\n", size, ring->bufferSize);
        return false;
    }

    if (!RingBuffer_waitForRead(ring, size)) return false;
    uint32_t head = RingBuffer_getHead(ring);
    uint32_t offset = head & (ring->bufferSize - 1);

    if (size <= ring->bufferSize - offset) {
        memcpy(data, (char*)ring->buffer + offset, size);
    }
    else {
        uint32_t start = ring->bufferSize - offset;
        memcpy(data, (char*)ring->buffer + offset, start);
        memcpy((char*)data + start, ring->buffer, size - start);
    }

    RingBuffer_setHead(ring, head + size);
    return true;
}

bool RingBuffer_write(RingBuffer* ring, const void* data, uint32_t size) {
    if (!RingBuffer_isValid(ring) || (size > 0 && !data)) return false;
    if (size == 0) return true;
    if (size > ring->bufferSize) {
        debug_printf("ring: buffer overflow on write (%d/%d)\n", size, ring->bufferSize);
        return false;
    }

    if (pthread_mutex_lock(&ring->writeMutex) != 0) return false;
    bool result = false;
    if (RingBuffer_waitForWrite(ring, size)) {
        uint32_t tail = RingBuffer_getTail(ring);
        uint32_t offset = tail & (ring->bufferSize - 1);

        if (size <= ring->bufferSize - offset) {
            memcpy((char*)ring->buffer + offset, data, size);
        }
        else {
            uint32_t start = ring->bufferSize - offset;
            memcpy((char*)ring->buffer + offset, data, start);
            memcpy(ring->buffer, (const char*)data + start, size - start);
        }

        RingBuffer_setTail(ring, tail + size);
        result = true;
    }
    pthread_mutex_unlock(&ring->writeMutex);
    return result;
}

static void RingBuffer_copyIn(RingBuffer* ring, uint32_t position, const void* source, uint32_t size) {
    if (size == 0) return;

    uint32_t offset = position & (ring->bufferSize - 1);
    uint32_t firstPart = size < ring->bufferSize - offset ? size : ring->bufferSize - offset;
    memcpy((char*)ring->buffer + offset, source, firstPart);
    if (size > firstPart) {
        memcpy(ring->buffer, (const char*)source + firstPart, size - firstPart);
    }
}

bool RingBuffer_writev3(RingBuffer* ring, const void* first, uint32_t firstSize,
                        const void* second, uint32_t secondSize,
                        const void* third, uint32_t thirdSize) {
    if (!RingBuffer_isValid(ring) ||
        (firstSize > 0 && !first) ||
        (secondSize > 0 && !second) ||
        (thirdSize > 0 && !third) ||
        firstSize > UINT32_MAX - secondSize) return false;

    uint32_t partialSize = firstSize + secondSize;
    if (partialSize > UINT32_MAX - thirdSize) return false;
    uint32_t totalSize = partialSize + thirdSize;
    if (totalSize == 0) return true;
    if (totalSize > ring->bufferSize) {
        debug_printf("ring: buffer overflow on writev3 (%u/%u)\\n", totalSize, ring->bufferSize);
        return false;
    }

    if (pthread_mutex_lock(&ring->writeMutex) != 0) return false;
    bool result = false;
    if (RingBuffer_waitForWrite(ring, totalSize)) {
        uint32_t tail = RingBuffer_getTail(ring);
        RingBuffer_copyIn(ring, tail, first, firstSize);
        RingBuffer_copyIn(ring, tail + firstSize, second, secondSize);
        RingBuffer_copyIn(ring, tail + partialSize, third, thirdSize);

        /*
         * Publish all request segments with one release-store so consumers
         * cannot observe a header before its trailing data is committed.
         */
        RingBuffer_setTail(ring, tail + totalSize);
        result = true;
    }
    pthread_mutex_unlock(&ring->writeMutex);
    return result;
}

bool RingBuffer_writev(RingBuffer* ring, const void* first, uint32_t firstSize,
                       const void* second, uint32_t secondSize) {
    return RingBuffer_writev3(ring, first, firstSize, second, secondSize, NULL, 0);
}

uint32_t RingBuffer_getSHMemSize(uint32_t bufferSize) {
    STRUCT_OFFSETS();

    const size_t headerSize = offsetof(struct Offsets, buffer);
    if (bufferSize == 0 || (bufferSize & (bufferSize - 1)) != 0 ||
        (size_t)bufferSize > UINT32_MAX - headerSize) return 0;
    return (uint32_t)(headerSize + (size_t)bufferSize);
}

void RingBuffer_free(RingBuffer* ring) {
    if (!ring) return;

    if (ring->sharedData) {
        RingBuffer_setStatus(ring, RING_STATUS_EXIT);
        munmap(ring->sharedData, RingBuffer_getSHMemSize(ring->bufferSize));
        ring->sharedData = NULL;
    }

    pthread_mutex_destroy(&ring->writeMutex);
    free(ring);
}

bool RingBuffer_waitForRead(RingBuffer* ring, uint32_t size) {
    if (!RingBuffer_isValid(ring) || size > ring->bufferSize) return false;
    uint32_t busyWaitIter = 0;
    for (;;) {
        if (RingBuffer_hasStatus(ring, RING_STATUS_EXIT)) return false;
        uint32_t available = RingBuffer_size(ring);
        if (available == UINT32_MAX) return false;
        if (available >= size) return true;
        busyWait(&busyWaitIter);
    }
}

bool RingBuffer_waitForWrite(RingBuffer* ring, uint32_t size) {
    if (!RingBuffer_isValid(ring) || size > ring->bufferSize) return false;
    uint32_t busyWaitIter = 0;
    for (;;) {
        if (RingBuffer_hasStatus(ring, RING_STATUS_EXIT)) return false;
        uint32_t available = RingBuffer_freeSpace(ring);
        if (RingBuffer_size(ring) == UINT32_MAX) return false;
        if (available >= size) return true;
        busyWait(&busyWaitIter);
    }
}