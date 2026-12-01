#ifndef GLADIO_GL_BUFFER_H
#define GLADIO_GL_BUFFER_H

#include "gladio.h"

typedef struct GLBuffer {
    GLuint id;
    int size;
    void* mappedData;
    unsigned int references;
    bool deleted;
} GLBuffer;

extern bool GLBuffer_isTargetValid(GLenum target);
extern GLBuffer* GLBuffer_getBound(GLenum target);
extern bool GLBuffer_bind(GLenum target, GLuint id);
extern int GLBuffer_allocateMemory(GLBuffer* buffer, int size);
extern bool GLBuffer_retain(GLBuffer* buffer);
extern void GLBuffer_release(GLBuffer* buffer);
extern void GLBuffer_delete(GLuint id);
extern void GLBuffer_onDestroy(GLClientState* clientState);

#endif