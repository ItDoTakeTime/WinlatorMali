#include "gl_buffer.h"
#include "gl_context.h"
#include "sysvshared_memory.h"
#include <limits.h>

static void GLBuffer_free(GLBuffer* buffer) {
    if (!buffer) return;
    if (buffer->mappedData) {
        munmap(buffer->mappedData, buffer->size);
        buffer->mappedData = NULL;
        buffer->size = 0;
    }
    MEMFREE(buffer);
}

bool GLBuffer_retain(GLBuffer* buffer) {
    if (!buffer || buffer->references == UINT_MAX) return false;
    buffer->references++;
    return true;
}

void GLBuffer_release(GLBuffer* buffer) {
    if (!buffer || buffer->references == 0) return;
    buffer->references--;
    if (buffer->deleted && buffer->references == 0) GLBuffer_free(buffer);
}

bool GLBuffer_isTargetValid(GLenum target) {
    switch (target) {
        case GL_ARRAY_BUFFER:
        case GL_ELEMENT_ARRAY_BUFFER:
        case GL_PIXEL_PACK_BUFFER:
        case GL_PIXEL_UNPACK_BUFFER:
        case GL_UNIFORM_BUFFER:
        case GL_TEXTURE_BUFFER:
        case GL_COPY_READ_BUFFER:
        case GL_COPY_WRITE_BUFFER:
        case GL_TRANSFORM_FEEDBACK_BUFFER:
        case GL_DRAW_INDIRECT_BUFFER:
        case GL_DISPATCH_INDIRECT_BUFFER:
        case GL_SHADER_STORAGE_BUFFER:
        case GL_ATOMIC_COUNTER_BUFFER:
            return true;
        default:
            return false;
    }
}

GLBuffer* GLBuffer_getBound(GLenum target) {
    if (!GLBuffer_isTargetValid(target)) return NULL;
    GLClientState* clientState = &currentRenderer->clientState;
    int index = indexOfGLTarget(target);
    if (index < 0 || index >= MAX_BUFFER_TARGETS) return NULL;
    return clientState->vao->buffer[index];
}

bool GLBuffer_bind(GLenum target, GLuint id) {
    if (!GLBuffer_isTargetValid(target)) return false;
    GLClientState* clientState = &currentRenderer->clientState;
    int index = indexOfGLTarget(target);
    if (index < 0 || index >= MAX_BUFFER_TARGETS) return false;

    GLX_CONTEXT_LOCK();
    GLBuffer* previous = clientState->vao->buffer[index];
    if (id == 0) {
        clientState->vao->buffer[index] = NULL;
        GLBuffer_release(previous);
        GLX_CONTEXT_UNLOCK();
        if (target != GL_PIXEL_UNPACK_BUFFER) glBindBuffer(target, id);
        return true;
    }

    GLBuffer* buffer = SparseArray_get(clientState->buffers, id);
    if (!buffer) {
        buffer = calloc(1, sizeof(GLBuffer));
        if (!buffer) {
            GLX_CONTEXT_UNLOCK();
            return false;
        }
        buffer->id = id;
        if (!SparseArray_tryPut(clientState->buffers, id, buffer)) {
            free(buffer);
            GLX_CONTEXT_UNLOCK();
            return false;
        }
    }
    if (previous != buffer) {
        if (!GLBuffer_retain(buffer)) {
            GLX_CONTEXT_UNLOCK();
            return false;
        }
        clientState->vao->buffer[index] = buffer;
        GLBuffer_release(previous);
    }
    GLX_CONTEXT_UNLOCK();
    if (target != GL_PIXEL_UNPACK_BUFFER) glBindBuffer(target, id);
    return true;
}

int GLBuffer_allocateMemory(GLBuffer* buffer, int size) {
    if (!buffer || size <= 0) return -1;

    int fd = ashmemCreateRegion("gl-buffer", size);
    if (fd < 0) return -1;

    void* mappedData = mmap(NULL, size, PROT_WRITE | PROT_READ, MAP_SHARED, fd, 0);
    if (mappedData == MAP_FAILED) {
        close(fd);
        return -1;
    }

    void* previousMapping = buffer->mappedData;
    int previousSize = buffer->size;
    buffer->mappedData = mappedData;
    buffer->size = size;
    if (previousMapping) munmap(previousMapping, previousSize);
    return fd;
}

void GLBuffer_delete(GLuint id) {
    GLClientState* clientState = &currentRenderer->clientState;
    GLX_CONTEXT_LOCK();
    GLBuffer* buffer = SparseArray_get(clientState->buffers, id);
    if (buffer) {
        unsigned int releasedReferences = 0;
        for (int i = 0; i < clientState->vertexArrays.size; i++) {
            GLVertexArrayObject* vbo = clientState->vertexArrays.entries[i].value;
            for (int j = 0; j < MAX_BUFFER_TARGETS; j++) {
                if (vbo->buffer[j] == buffer) {
                    vbo->buffer[j] = NULL;
                    releasedReferences++;
                }
            }
        }
        for (int i = 0; i < MAX_BUFFER_TARGETS; i++) {
            if (clientState->defaultVAO.buffer[i] == buffer) {
                clientState->defaultVAO.buffer[i] = NULL;
                releasedReferences++;
            }
        }

        buffer->deleted = true;
        if (releasedReferences <= buffer->references) {
            buffer->references -= releasedReferences;
        }
        SparseArray_remove(clientState->buffers, id);
        if (buffer->references == 0) GLBuffer_free(buffer);
    }
    glDeleteBuffers(1, &id);
    GLX_CONTEXT_UNLOCK();
}

void GLBuffer_onDestroy(GLClientState* clientState) {
    for (int i = clientState->buffers->size-1; i >= 0; i--) {
        GLBuffer* buffer = clientState->buffers->entries[i].value;
        buffer->deleted = true;
        if (buffer->references == 0) GLBuffer_free(buffer);
        SparseArray_removeAt(clientState->buffers, i);
    }
}