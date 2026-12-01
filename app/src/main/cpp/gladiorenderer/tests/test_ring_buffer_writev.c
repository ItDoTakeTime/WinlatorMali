#include <assert.h>
#include <pthread.h>
#include <stdatomic.h>
#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>
#include <unistd.h>

#include "ring_buffer.h"

enum {
    PRODUCERS = 4,
    RECORDS_PER_PRODUCER = 1000,
    RECORD_SIZE = 12
};

typedef struct ProducerArgs {
    RingBuffer* ring;
    uint32_t producerId;
} ProducerArgs;

typedef struct ProducerPayload {
    uint32_t sequence;
    uint32_t checksum;
} ProducerPayload;

static void* producerMain(void* opaque) {
    ProducerArgs* producer = opaque;
    for (uint32_t sequence = 0; sequence < RECORDS_PER_PRODUCER; sequence++) {
        uint32_t id = producer->producerId;
        uint32_t checksum = id ^ sequence ^ 0xA5A55A5Au;
        if (!RingBuffer_writev3(producer->ring, &id, sizeof(id),
                                &sequence, sizeof(sequence),
                                &checksum, sizeof(checksum))) return (void*)1;
    }
    return NULL;
}

int main(void) {
    atomic_uint head;
    atomic_uint tail;
    atomic_uint status;
    unsigned char storage[8] = {0};
    RingBuffer ring = {
        .head = &head,
        .tail = &tail,
        .status = &status,
        .buffer = storage,
        .sharedData = NULL,
        .bufferSize = sizeof(storage)
    };

    atomic_init(&head, 6u);
    atomic_init(&tail, 6u);
    atomic_init(&status, 0u);
    assert(pthread_mutex_init(&ring.writeMutex, NULL) == 0);

    const unsigned char header[] = {0x11, 0x22, 0x33};
    const unsigned char payload[] = {0x44, 0x55, 0x66, 0x77};
    const unsigned char expected[] = {0x11, 0x22, 0x33, 0x44, 0x55, 0x66, 0x77};
    unsigned char actual[sizeof(expected)] = {0};

    assert(RingBuffer_writev(&ring, header, sizeof(header), payload, sizeof(payload)));
    assert(RingBuffer_getTail(&ring) == 13u);
    assert(RingBuffer_size(&ring) == sizeof(expected));
    assert(RingBuffer_read(&ring, actual, sizeof(actual)));
    assert(memcmp(actual, expected, sizeof(expected)) == 0);
    assert(RingBuffer_getHead(&ring) == 13u);

    const unsigned char firstSegment[] = {0x81, 0x82};
    const unsigned char secondSegment[] = {0x91, 0x92};
    const unsigned char thirdSegment[] = {0xA1, 0xA2, 0xA3};
    const unsigned char expectedThree[] = {0x81, 0x82, 0x91, 0x92, 0xA1, 0xA2, 0xA3};
    unsigned char actualThree[sizeof(expectedThree)] = {0};
    assert(RingBuffer_writev3(&ring, firstSegment, sizeof(firstSegment),
                              secondSegment, sizeof(secondSegment),
                              thirdSegment, sizeof(thirdSegment)));
    assert(RingBuffer_getTail(&ring) == 20u);
    assert(RingBuffer_read(&ring, actualThree, sizeof(actualThree)));
    assert(memcmp(actualThree, expectedThree, sizeof(expectedThree)) == 0);
    assert(RingBuffer_getHead(&ring) == 20u);

    assert(RingBuffer_writev(&ring, NULL, 0, NULL, 0));
    assert(RingBuffer_writev3(&ring, NULL, 0, NULL, 0, NULL, 0));
    assert(!RingBuffer_writev(&ring, NULL, 1, payload, sizeof(payload)));
    assert(!RingBuffer_writev(&ring, header, sizeof(header), payload, sizeof(storage)));
    assert(!RingBuffer_writev(&ring, header, UINT32_MAX, payload, 1));
    assert(!RingBuffer_writev3(&ring, firstSegment, sizeof(firstSegment),
                               secondSegment, sizeof(secondSegment), NULL, 1));
    assert(!RingBuffer_writev3(&ring, header, UINT32_MAX, payload, 1, thirdSegment, 1));
    assert(!RingBuffer_writev3(&ring, header, 1, payload, UINT32_MAX - 1u, thirdSegment, 1));
    assert(!RingBuffer_writev3(&ring, header, sizeof(header), payload, sizeof(payload),
                               thirdSegment, sizeof(thirdSegment)));
    assert(RingBuffer_getTail(&ring) == 20u);

    const unsigned char macroPayload[] = {0xA1, 0xB2, 0xC3, 0xD4};
    unsigned char macroResult[sizeof(macroPayload)] = {0};
    atomic_store(&head, UINT32_MAX - 1u);
    atomic_store(&tail, UINT32_MAX - 1u);
    RingBuffer* ringPtr = &ring;
    RING_WRITE_BEGIN(ringPtr, sizeof(macroPayload));
    assert(ringWriteCommit);
    memcpy(ringData, macroPayload, sizeof(macroPayload));
    RING_WRITE_END(ringPtr);
    assert(RingBuffer_getTail(&ring) == 2u);
    assert(RingBuffer_read(&ring, macroResult, sizeof(macroResult)));
    assert(memcmp(macroPayload, macroResult, sizeof(macroPayload)) == 0);
    assert(pthread_mutex_destroy(&ring.writeMutex) == 0);

    atomic_uint concurrentHead;
    atomic_uint concurrentTail;
    atomic_uint concurrentStatus;
    unsigned char concurrentStorage[1024] = {0};
    RingBuffer concurrentRing = {
        .head = &concurrentHead,
        .tail = &concurrentTail,
        .status = &concurrentStatus,
        .buffer = concurrentStorage,
        .sharedData = NULL,
        .bufferSize = sizeof(concurrentStorage)
    };
    atomic_init(&concurrentHead, 0u);
    atomic_init(&concurrentTail, 0u);
    atomic_init(&concurrentStatus, 0u);
    assert(pthread_mutex_init(&concurrentRing.writeMutex, NULL) == 0);

    ProducerArgs args[PRODUCERS];
    pthread_t producers[PRODUCERS];
    for (uint32_t i = 0; i < PRODUCERS; i++) {
        args[i].ring = &concurrentRing;
        args[i].producerId = i;
        assert(pthread_create(&producers[i], NULL, producerMain, &args[i]) == 0);
    }

    bool seen[PRODUCERS][RECORDS_PER_PRODUCER] = {{false}};
    for (uint32_t record = 0; record < PRODUCERS * RECORDS_PER_PRODUCER; record++) {
        struct {
            uint32_t id;
            ProducerPayload payload;
        } packet;
        assert(RingBuffer_read(&concurrentRing, &packet, sizeof(packet)));
        assert(packet.id < PRODUCERS);
        assert(packet.payload.sequence < RECORDS_PER_PRODUCER);
        assert(packet.payload.checksum ==
               (packet.id ^ packet.payload.sequence ^ 0xA5A55A5Au));
        assert(!seen[packet.id][packet.payload.sequence]);
        seen[packet.id][packet.payload.sequence] = true;
    }

    for (uint32_t i = 0; i < PRODUCERS; i++) {
        void* result = NULL;
        assert(pthread_join(producers[i], &result) == 0);
        assert(result == NULL);
    }
    for (uint32_t i = 0; i < PRODUCERS; i++) {
        for (uint32_t j = 0; j < RECORDS_PER_PRODUCER; j++) assert(seen[i][j]);
    }
    assert(RingBuffer_getHead(&concurrentRing) ==
           PRODUCERS * RECORDS_PER_PRODUCER * RECORD_SIZE);
    assert(RingBuffer_getTail(&concurrentRing) ==
           PRODUCERS * RECORDS_PER_PRODUCER * RECORD_SIZE);
    assert(pthread_mutex_destroy(&concurrentRing.writeMutex) == 0);

    puts("ring_buffer_writev: PASS");
    return 0;
}
