#include <stdint.h>
#include <aaudio/AAudio.h>
#include <jni.h>

#define WAIT_COMPLETION_TIMEOUT 100 * 1000000L

enum Format {U8, S16LE, S16BE, FLOATLE, FLOATBE};

static aaudio_format_t toAAudioFormat(int format) {
    switch (format) {
        case S16LE:
            return AAUDIO_FORMAT_PCM_I16;
        case FLOATLE:
            return AAUDIO_FORMAT_PCM_FLOAT;
        case U8:
        case S16BE:
        case FLOATBE:
        default:
            return AAUDIO_FORMAT_INVALID;
    }
}

static AAudioStream *aaudioCreate(int32_t format, int8_t channelCount, int32_t sampleRate, int32_t bufferSize) {
    aaudio_result_t result;
    AAudioStreamBuilder *builder;
    AAudioStream *stream;

    aaudio_format_t aaudioFormat = toAAudioFormat(format);
    if (aaudioFormat == AAUDIO_FORMAT_INVALID || channelCount < 1 || channelCount > 2 ||
        sampleRate < 8000 || sampleRate > 48000 || bufferSize <= 0) return NULL;

    result = AAudio_createStreamBuilder(&builder);
    if (result != AAUDIO_OK) return NULL;

    AAudioStreamBuilder_setPerformanceMode(builder, AAUDIO_PERFORMANCE_MODE_LOW_LATENCY);
    AAudioStreamBuilder_setFormat(builder, aaudioFormat);
    AAudioStreamBuilder_setChannelCount(builder, channelCount);
    AAudioStreamBuilder_setSampleRate(builder, sampleRate);

    result = AAudioStreamBuilder_openStream(builder, &stream);
    if (result != AAUDIO_OK) {
        AAudioStreamBuilder_delete(builder);
        return NULL;
    }

    if (AAudioStream_getFormat(stream) != aaudioFormat ||
        AAudioStream_getChannelCount(stream) != channelCount ||
        AAudioStream_getSampleRate(stream) != sampleRate) {
        AAudioStream_close(stream);
        AAudioStreamBuilder_delete(builder);
        return NULL;
    }

    if (bufferSize > 0) {
        aaudio_result_t configured = AAudioStream_setBufferSizeInFrames(stream, bufferSize);
        if (configured < 0) {
            AAudioStream_close(stream);
            AAudioStreamBuilder_delete(builder);
            return NULL;
        }
    }

    AAudioStreamBuilder_delete(builder);
    return stream;
}

static int aaudioWrite(AAudioStream *aaudioStream, void *buffer, int numFrames) {
    aaudio_result_t framesWritten = AAudioStream_write(aaudioStream, buffer, numFrames, WAIT_COMPLETION_TIMEOUT);
    return framesWritten;
}

static aaudio_result_t aaudioWaitForState(AAudioStream* stream,
        aaudio_stream_state_t transientState, aaudio_stream_state_t targetState) {
    aaudio_stream_state_t currentState = AAudioStream_getState(stream);
    if (currentState == targetState) return AAUDIO_OK;
    if (currentState != transientState) return AAUDIO_ERROR_INVALID_STATE;

    while (currentState == transientState) {
        aaudio_stream_state_t nextState = currentState;
        aaudio_result_t result = AAudioStream_waitForStateChange(
                stream, currentState, &nextState, WAIT_COMPLETION_TIMEOUT);
        if (result != AAUDIO_OK) return result;
        currentState = nextState;
    }
    return currentState == targetState ? AAUDIO_OK : AAUDIO_ERROR_INVALID_STATE;
}

static aaudio_result_t aaudioStart(AAudioStream* stream) {
    aaudio_result_t result = AAudioStream_requestStart(stream);
    if (result != AAUDIO_OK) return result;
    return aaudioWaitForState(stream, AAUDIO_STREAM_STATE_STARTING,
                              AAUDIO_STREAM_STATE_STARTED);
}

static aaudio_result_t aaudioStop(AAudioStream* stream) {
    aaudio_result_t result = AAudioStream_requestStop(stream);
    if (result != AAUDIO_OK) return result;
    return aaudioWaitForState(stream, AAUDIO_STREAM_STATE_STOPPING,
                              AAUDIO_STREAM_STATE_STOPPED);
}

static aaudio_result_t aaudioPause(AAudioStream* stream) {
    aaudio_result_t result = AAudioStream_requestPause(stream);
    if (result != AAUDIO_OK) return result;
    return aaudioWaitForState(stream, AAUDIO_STREAM_STATE_PAUSING,
                              AAUDIO_STREAM_STATE_PAUSED);
}

static aaudio_result_t aaudioFlush(AAudioStream* stream) {
    aaudio_result_t result = AAudioStream_requestFlush(stream);
    if (result != AAUDIO_OK) return result;
    return aaudioWaitForState(stream, AAUDIO_STREAM_STATE_FLUSHING,
                              AAUDIO_STREAM_STATE_FLUSHED);
}

JNIEXPORT jlong JNICALL
Java_com_winlator_cmod_alsaserver_ALSAClient_create(JNIEnv *env, jobject obj, jint format,
                                               jbyte channelCount, jint sampleRate, jint bufferSize) {
    return (jlong)aaudioCreate(format, channelCount, sampleRate, bufferSize);
}

JNIEXPORT jint JNICALL
Java_com_winlator_cmod_alsaserver_ALSAClient_write(JNIEnv *env, jobject obj, jlong streamPtr, jobject buffer,
                                              jint numFrames) {
    AAudioStream *aaudioStream = (AAudioStream*)streamPtr;
    if (!aaudioStream || !buffer || numFrames <= 0) return AAUDIO_ERROR_ILLEGAL_ARGUMENT;

    unsigned char *data = (unsigned char*)(*env)->GetDirectBufferAddress(env, buffer);
    jlong capacity = (*env)->GetDirectBufferCapacity(env, buffer);
    if (!data || capacity < 0) return AAUDIO_ERROR_INVALID_FORMAT;

    jclass bufferClass = (*env)->FindClass(env, "java/nio/Buffer");
    if (!bufferClass) return AAUDIO_ERROR_INTERNAL;
    jmethodID positionMethod = (*env)->GetMethodID(env, bufferClass, "position", "()I");
    if (!positionMethod) {
        (*env)->DeleteLocalRef(env, bufferClass);
        return AAUDIO_ERROR_INTERNAL;
    }
    jint position = (*env)->CallIntMethod(env, buffer, positionMethod);
    (*env)->DeleteLocalRef(env, bufferClass);
    if ((*env)->ExceptionCheck(env)) return AAUDIO_ERROR_INTERNAL;
    if (position < 0 || (jlong)position > capacity) return AAUDIO_ERROR_OUT_OF_RANGE;

    int32_t channelCount = AAudioStream_getChannelCount(aaudioStream);
    aaudio_format_t streamFormat = AAudioStream_getFormat(aaudioStream);
    int32_t bytesPerSample;
    switch (streamFormat) {
        case AAUDIO_FORMAT_PCM_I16:
            bytesPerSample = 2;
            break;
        case AAUDIO_FORMAT_PCM_FLOAT:
            bytesPerSample = 4;
            break;
        default:
            return AAUDIO_ERROR_INVALID_FORMAT;
    }
    if (channelCount <= 0 || channelCount > INT32_MAX / bytesPerSample)
        return AAUDIO_ERROR_INVALID_FORMAT;
    int32_t bytesPerFrame = channelCount * bytesPerSample;

    jlong requiredBytes = (jlong)numFrames * (jlong)bytesPerFrame;
    if (requiredBytes > capacity - position) return AAUDIO_ERROR_OUT_OF_RANGE;

    return aaudioWrite(aaudioStream, data + position, numFrames);
}

JNIEXPORT jboolean JNICALL
Java_com_winlator_cmod_alsaserver_ALSAClient_isDisconnected(JNIEnv *env, jobject obj, jlong streamPtr) {
    AAudioStream *aaudioStream = (AAudioStream*)streamPtr;
    if (!aaudioStream) return JNI_TRUE;
    return AAudioStream_getState(aaudioStream) == AAUDIO_STREAM_STATE_DISCONNECTED
            ? JNI_TRUE : JNI_FALSE;
}

JNIEXPORT jint JNICALL
Java_com_winlator_cmod_alsaserver_ALSAClient_start(JNIEnv *env, jobject obj, jlong streamPtr) {
    AAudioStream *aaudioStream = (AAudioStream*)streamPtr;
    if (!aaudioStream) return AAUDIO_ERROR_INVALID_HANDLE;
    return aaudioStart(aaudioStream);
}

JNIEXPORT jint JNICALL
Java_com_winlator_cmod_alsaserver_ALSAClient_stop(JNIEnv *env, jobject obj, jlong streamPtr) {
    AAudioStream *aaudioStream = (AAudioStream*)streamPtr;
    if (!aaudioStream) return AAUDIO_ERROR_INVALID_HANDLE;
    return aaudioStop(aaudioStream);
}

JNIEXPORT jint JNICALL
Java_com_winlator_cmod_alsaserver_ALSAClient_pause(JNIEnv *env, jobject obj, jlong streamPtr) {
    AAudioStream *aaudioStream = (AAudioStream*)streamPtr;
    if (!aaudioStream) return AAUDIO_ERROR_INVALID_HANDLE;
    return aaudioPause(aaudioStream);
}

JNIEXPORT jint JNICALL
Java_com_winlator_cmod_alsaserver_ALSAClient_flush(JNIEnv *env, jobject obj, jlong streamPtr) {
    AAudioStream *aaudioStream = (AAudioStream*)streamPtr;
    if (!aaudioStream) return AAUDIO_ERROR_INVALID_HANDLE;
    return aaudioFlush(aaudioStream);
}

JNIEXPORT void JNICALL
Java_com_winlator_cmod_alsaserver_ALSAClient_close(JNIEnv *env, jobject obj, jlong streamPtr) {
    AAudioStream *aaudioStream = (AAudioStream*)streamPtr;
    if (aaudioStream) AAudioStream_close(aaudioStream);
}