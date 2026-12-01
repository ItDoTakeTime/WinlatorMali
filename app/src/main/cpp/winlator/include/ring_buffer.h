#ifndef WINLATOR_RING_BUFFER_H
#define WINLATOR_RING_BUFFER_H

#include <stdatomic.h>
#include <stdint.h>
#include <stdlib.h>
#include <string.h>
#include <pthread.h>

#include "events.h"

typedef struct RingBuffer {
    atomic_uint* head;
    atomic_uint* tail;
    atomic_uint* status;
    void* buffer;
    void* sharedData;
    uint32_t bufferSize;
    /* Process-local producer lock; it does not synchronize writers in other processes. */
    pthread_mutex_t writeMutex;
} RingBuffer;

#define RING_STATUS_IDLE (1u<<0)
#define RING_STATUS_EXIT (1u<<1)
#define RING_STATUS_WAIT (1u<<2)

extern void RingBuffer_setHead(RingBuffer* ring, uint32_t head);
extern uint32_t RingBuffer_getHead(RingBuffer* ring);
extern void RingBuffer_setTail(RingBuffer* ring, uint32_t tail);
extern uint32_t RingBuffer_getTail(RingBuffer* ring);
extern void RingBuffer_setStatus(RingBuffer* ring, uint32_t status);
extern void RingBuffer_unsetStatus(RingBuffer* ring, uint32_t status);
extern bool RingBuffer_hasStatus(RingBuffer* ring, uint32_t status);
extern RingBuffer* RingBuffer_create(int shmFd, uint32_t bufferSize);
extern uint32_t RingBuffer_size(RingBuffer* ring);
extern uint32_t RingBuffer_freeSpace(RingBuffer* ring);
extern bool RingBuffer_read(RingBuffer* ring, void* data, uint32_t size);
extern bool RingBuffer_write(RingBuffer* ring, const void *data, uint32_t size);
extern bool RingBuffer_writev(RingBuffer* ring, const void* first, uint32_t firstSize, const void* second, uint32_t secondSize);
extern bool RingBuffer_writev3(RingBuffer* ring, const void* first, uint32_t firstSize, const void* second, uint32_t secondSize, const void* third, uint32_t thirdSize);
extern uint32_t RingBuffer_getSHMemSize(uint32_t bufferSize);
extern void RingBuffer_free(RingBuffer* ring);
extern bool RingBuffer_waitForRead(RingBuffer* ring, uint32_t size);
extern bool RingBuffer_waitForWrite(RingBuffer* ring, uint32_t size);

#define RING_READ_BEGIN(ring, data, size) \
    uint32_t ringHead = 0; \
    void* ringData = NULL; \
    bool ringReadValid = false; \
    do { \
        if ((size) < 0 || !(ring) || !(ring)->buffer || (uint32_t)(size) > (ring)->bufferSize) break; \
        if ((size) == 0) { ringReadValid = true; break; } \
        if (!RingBuffer_waitForRead((ring), (uint32_t)(size))) break; \
        ringHead = RingBuffer_getHead(ring); \
        uint32_t ringOffset = ringHead & (ring->bufferSize - 1); \
        if ((uint32_t)(size) <= ring->bufferSize - ringOffset) { \
            data = (char*)ring->buffer + ringOffset; \
        } \
        else { \
            data = malloc((size_t)(size)); \
            if (!data) { ringHead = 0; break; } \
            uint32_t start = ring->bufferSize - ringOffset; \
            memcpy(data, (char*)ring->buffer + ringOffset, start); \
            memcpy((char*)data + start, ring->buffer, (uint32_t)(size) - start); \
            ringData = data; \
        } \
        ringHead += (uint32_t)(size); \
        ringReadValid = true; \
    } \
    while (0)

#define RING_READ_END(ring) \
    do { \
        if (ringData) { \
            free(ringData); \
            ringData = NULL; \
        } \
        if (ringHead > 0) RingBuffer_setHead(ring, ringHead); \
    } \
    while (0)

#define RING_WRITE_BEGIN(ring, size) \
    uint32_t ringTail = 0; \
    void* ringData = NULL; \
    uint32_t ringDataSize = 0; \
    uint32_t ringOffset = 0; \
    bool ringWriteLocked = false; \
    bool ringWriteCommit = false; \
    do { \
        if (size == 0 || pthread_mutex_lock(&(ring)->writeMutex) != 0) break; \
        ringWriteLocked = true; \
        if (!RingBuffer_waitForWrite(ring, size)) break; \
        ringTail = RingBuffer_getTail(ring); \
        ringOffset = ringTail & (ring->bufferSize - 1); \
        if (size <= ring->bufferSize - ringOffset) { \
            ringData = (char*)ring->buffer + ringOffset; \
        } \
        else { \
            ringData = malloc(size); \
            if (!ringData) break; \
            ringDataSize = size; \
        } \
        ringTail += size; \
        ringWriteCommit = true; \
    } \
    while (0)

#define RING_WRITE_END(ring) \
    do { \
        if (ringWriteCommit) { \
            if (ringDataSize > 0) { \
                uint32_t ringStart = ring->bufferSize - ringOffset; \
                memcpy((char*)ring->buffer + ringOffset, ringData, ringStart); \
                memcpy(ring->buffer, (char*)ringData + ringStart, ringDataSize - ringStart); \
                free(ringData); \
                ringData = NULL; \
            } \
            RingBuffer_setTail(ring, ringTail); \
        } \
        else if (ringDataSize > 0) { \
            free(ringData); \
            ringData = NULL; \
        } \
        if (ringWriteLocked) { \
            pthread_mutex_unlock(&(ring)->writeMutex); \
            ringWriteLocked = false; \
        } \
    } \
    while (0)

#endif