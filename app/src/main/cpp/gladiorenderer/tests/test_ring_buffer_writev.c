#include <assert.h>
#include <stdatomic.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>

#include "ring_buffer.h"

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

    assert(RingBuffer_writev(&ring, NULL, 0, NULL, 0));
    assert(!RingBuffer_writev(&ring, NULL, 1, payload, sizeof(payload)));
    assert(!RingBuffer_writev(&ring, header, sizeof(header), payload, sizeof(storage)));
    assert(!RingBuffer_writev(&ring, header, UINT32_MAX, payload, 1));
    assert(RingBuffer_getTail(&ring) == 13u);

    puts("ring_buffer_writev: PASS");
    return 0;
}
