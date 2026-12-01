#include <jni.h>
#include <sys/epoll.h>
#include <sys/poll.h>
#include <sys/socket.h>
#include <sys/types.h>
#include <sys/eventfd.h>
#include <sys/un.h>
#include <unistd.h>
#include <string.h>
#include <errno.h>
#include <malloc.h>
#include <jni.h>
#include <android/log.h>

#define printf(...) __android_log_print(ANDROID_LOG_DEBUG, "System.out", __VA_ARGS__);
#define MAX_EVENTS 10
#define MAX_FDS 32

static char *get_direct_buffer_region(JNIEnv *env, jobject buffer, jint offset, jint length) {
    if (offset < 0 || length < 0) return NULL;

    char *base = (*env)->GetDirectBufferAddress(env, buffer);
    jlong capacity = (*env)->GetDirectBufferCapacity(env, buffer);
    if (base == NULL || capacity < 0 || (jlong) offset > capacity ||
        (jlong) length > capacity - (jlong) offset) return NULL;

    return base + offset;
}

JNIEXPORT jint JNICALL
Java_com_winlator_cmod_xconnector_XConnectorEpoll_createAFUnixSocket(JNIEnv *env, jobject obj,
                                                                jstring path) {
    int fd = socket(AF_UNIX, SOCK_STREAM, 0);
    if (fd < 0) return -1;

    int sockBufSize = 2 * 1024 * 1024;
    setsockopt(fd, SOL_SOCKET, SO_RCVBUF, &sockBufSize, sizeof(sockBufSize));
    setsockopt(fd, SOL_SOCKET, SO_SNDBUF, &sockBufSize, sizeof(sockBufSize));

    struct sockaddr_un serverAddr;
    memset(&serverAddr, 0, sizeof(serverAddr));
    serverAddr.sun_family = AF_LOCAL;

    const char *pathPtr = (*env)->GetStringUTFChars(env, path, 0);
    if (pathPtr == NULL) {
        close(fd);
        return -1;
    }

    size_t pathLength = strlen(pathPtr);
    if (pathLength == 0 || pathLength >= sizeof(serverAddr.sun_path)) {
        (*env)->ReleaseStringUTFChars(env, path, pathPtr);
        close(fd);
        return -1;
    }

    int addrLength = (int) (sizeof(sa_family_t) + pathLength + 1);
    memcpy(serverAddr.sun_path, pathPtr, pathLength + 1);
    (*env)->ReleaseStringUTFChars(env, path, pathPtr);

    unlink(serverAddr.sun_path);
    if (bind(fd, (struct sockaddr*) &serverAddr, addrLength) < 0) goto error;
    if (listen(fd, MAX_EVENTS) < 0) goto error;

    return fd;
    error:
    close(fd);
    return -1;
}

JNIEXPORT jint JNICALL
Java_com_winlator_cmod_xconnector_XConnectorEpoll_createEpollFd(JNIEnv *env, jobject obj) {
    return epoll_create(MAX_EVENTS);
}

JNIEXPORT void JNICALL
Java_com_winlator_cmod_xconnector_XConnectorEpoll_closeFd(JNIEnv *env, jobject obj, jint fd) {
    close(fd);
}

JNIEXPORT jboolean JNICALL
Java_com_winlator_cmod_xconnector_XConnectorEpoll_doEpollIndefinitely(JNIEnv *env, jobject obj,
                                                                 jint epollFd, jint serverFd,
                                                                 jboolean addClientToEpoll) {
    jclass cls = (*env)->GetObjectClass(env, obj);
    if (cls == NULL) return JNI_FALSE;
    jmethodID handleNewConnection = (*env)->GetMethodID(env, cls, "handleNewConnection", "(I)V");
    if (handleNewConnection == NULL) return JNI_FALSE;
    jmethodID handleExistingConnection = (*env)->GetMethodID(env, cls, "handleExistingConnection", "(I)V");
    if (handleExistingConnection == NULL) return JNI_FALSE;

    struct epoll_event events[MAX_EVENTS];
    int numFds;
    do {
        numFds = epoll_wait(epollFd, events, MAX_EVENTS, -1);
    } while (numFds < 0 && errno == EINTR);
    if (numFds < 0) return JNI_FALSE;
    if ((*env)->ExceptionCheck(env)) return JNI_FALSE;

    for (int i = 0; i < numFds; i++) {
        if (events[i].data.fd == serverFd) {
            if (events[i].events & (EPOLLHUP | EPOLLERR)) return JNI_FALSE;

            int clientFd;
            do {
                clientFd = accept(serverFd, NULL, NULL);
            } while (clientFd < 0 && errno == EINTR);
            if (clientFd >= 0) {
                int sockBufSize = 2 * 1024 * 1024;
                setsockopt(clientFd, SOL_SOCKET, SO_RCVBUF, &sockBufSize, sizeof(sockBufSize));
                setsockopt(clientFd, SOL_SOCKET, SO_SNDBUF, &sockBufSize, sizeof(sockBufSize));
                if (addClientToEpoll) {
                    struct epoll_event event;
                    event.data.fd = clientFd;
                    event.events = EPOLLIN;
#ifdef EPOLLRDHUP
                    event.events |= EPOLLRDHUP;
#endif

                    if (epoll_ctl(epollFd, EPOLL_CTL_ADD, clientFd, &event) >= 0) {
                        (*env)->CallVoidMethod(env, obj, handleNewConnection, clientFd);
                        if ((*env)->ExceptionCheck(env)) return JNI_FALSE;
                    }
                    else close(clientFd);
                }
                else {
                    (*env)->CallVoidMethod(env, obj, handleNewConnection, clientFd);
                    if ((*env)->ExceptionCheck(env)) return JNI_FALSE;
                }
            }
        }
        else if (events[i].events & (EPOLLIN | EPOLLHUP | EPOLLERR
#ifdef EPOLLRDHUP
                                     | EPOLLRDHUP
#endif
                                     )) {
            (*env)->CallVoidMethod(env, obj, handleExistingConnection, events[i].data.fd);
            if ((*env)->ExceptionCheck(env)) return JNI_FALSE;
        }
    }

    return numFds >= 0;
}

JNIEXPORT jboolean JNICALL
Java_com_winlator_cmod_xconnector_XConnectorEpoll_addFdToEpoll(JNIEnv *env, jobject obj,
                                                          jint epollFd,
                                                          jint fd) {
    struct epoll_event event;
    event.data.fd = fd;
    event.events = EPOLLIN;
    if (epoll_ctl(epollFd, EPOLL_CTL_ADD, fd, &event) < 0) return JNI_FALSE;
    return JNI_TRUE;
}

JNIEXPORT void JNICALL
Java_com_winlator_cmod_xconnector_XConnectorEpoll_removeFdFromEpoll(JNIEnv *env, jobject obj,
                                                               jint epollFd, jint fd) {
    epoll_ctl(epollFd, EPOLL_CTL_DEL, fd, NULL);
}

JNIEXPORT jint JNICALL
Java_com_winlator_cmod_xconnector_ClientSocket_read(JNIEnv *env, jobject obj, jint fd, jobject data,
                                               jint offset, jint length) {
    char *dataAddr = get_direct_buffer_region(env, data, offset, length);
    if (dataAddr == NULL) return -1;

    ssize_t result;
    do {
        result = read(fd, dataAddr, (size_t) length);
    } while (result < 0 && errno == EINTR);

    return (jint) result;
}

JNIEXPORT jint JNICALL
Java_com_winlator_cmod_xconnector_ClientSocket_write(JNIEnv *env, jobject obj, jint fd, jobject data,
                                                jint offset, jint length) {
    char *dataAddr = get_direct_buffer_region(env, data, offset, length);
    if (dataAddr == NULL) return -1;

    ssize_t result;
    do {
        result = send(fd, dataAddr, (size_t) length, MSG_NOSIGNAL);
        if (result < 0 && errno == ENOTSOCK) {
            do {
                result = write(fd, dataAddr, (size_t) length);
            } while (result < 0 && errno == EINTR);
            break;
        }
    } while (result < 0 && errno == EINTR);

    return (jint) result;
}

JNIEXPORT jint JNICALL
Java_com_winlator_cmod_xconnector_XConnectorEpoll_createEventFd(JNIEnv *env, jobject obj) {
    return eventfd(0, EFD_NONBLOCK);
}

JNIEXPORT jint JNICALL
Java_com_winlator_cmod_xconnector_ClientSocket_recvAncillaryMsg(JNIEnv *env, jobject obj, jint clientFd, jobject data,
                                                           jint offset, jint length) {
    char *dataAddr = get_direct_buffer_region(env, data, offset, length);
    if (dataAddr == NULL) return -1;

    struct iovec iovmsg = {.iov_base = dataAddr, .iov_len = (size_t) length};
    union {
        struct cmsghdr align;
        unsigned char bytes[CMSG_SPACE(MAX_FDS * sizeof(int))];
    } ctrlmsg;

    struct msghdr msg = {
        .msg_name = NULL,
        .msg_namelen = 0,
        .msg_iov = &iovmsg,
        .msg_iovlen = 1,
        .msg_control = ctrlmsg.bytes,
        .msg_controllen = sizeof(ctrlmsg.bytes)
    };

    ssize_t recvResult;
    do {
        msg.msg_controllen = sizeof(ctrlmsg.bytes);
        msg.msg_flags = 0;
        recvResult = recvmsg(clientFd, &msg, 0);
    } while (recvResult < 0 && errno == EINTR);

    int size = (int) recvResult;
    int receivedFds[MAX_FDS];
    int receivedCount = 0;
    int invalidControl = (msg.msg_flags & MSG_CTRUNC) != 0;

    if (size >= 0) {
        struct cmsghdr *cmsg;
        for (cmsg = CMSG_FIRSTHDR(&msg); cmsg; cmsg = CMSG_NXTHDR(&msg, cmsg)) {
            if (cmsg->cmsg_level != SOL_SOCKET || cmsg->cmsg_type != SCM_RIGHTS) continue;

            if (cmsg->cmsg_len < CMSG_LEN(0) ||
                cmsg->cmsg_len > msg.msg_controllen) {
                invalidControl = 1;
                continue;
            }

            size_t payloadSize = cmsg->cmsg_len - CMSG_LEN(0);
            if (payloadSize % sizeof(int) != 0) invalidControl = 1;

            size_t numFds = payloadSize / sizeof(int);
            int *fds = (int*) CMSG_DATA(cmsg);
            for (size_t i = 0; i < numFds; i++) {
                if (receivedCount < MAX_FDS) receivedFds[receivedCount++] = fds[i];
                else {
                    close(fds[i]);
                    invalidControl = 1;
                }
            }
        }

        if (invalidControl) {
            for (int i = 0; i < receivedCount; i++) close(receivedFds[i]);
            return -1;
        }

        if (receivedCount > 0) {
            jclass cls = (*env)->GetObjectClass(env, obj);
            jmethodID addAncillaryFd = cls == NULL ? NULL :
                    (*env)->GetMethodID(env, cls, "addAncillaryFd", "(I)V");
            if (addAncillaryFd == NULL) {
                for (int i = 0; i < receivedCount; i++) close(receivedFds[i]);
                return -1;
            }

            int i;
            for (i = 0; i < receivedCount; i++) {
                (*env)->CallVoidMethod(env, obj, addAncillaryFd, receivedFds[i]);
                if ((*env)->ExceptionCheck(env)) {
                    close(receivedFds[i]);
                    for (int j = i + 1; j < receivedCount; j++) close(receivedFds[j]);
                    return -1;
                }
            }
        }
    }
    return size;
}

JNIEXPORT jint JNICALL
Java_com_winlator_cmod_xconnector_ClientSocket_sendAncillaryMsg(JNIEnv *env, jobject obj, jint clientFd,
                                                           jobject data, jint offset, jint length, jint ancillaryFd) {
    char *dataAddr = get_direct_buffer_region(env, data, offset, length);
    if (dataAddr == NULL) return -1;

    struct iovec iovmsg = {.iov_base = dataAddr, .iov_len = (size_t) length};
    union {
        struct cmsghdr align;
        unsigned char bytes[CMSG_SPACE(sizeof(int))];
    } ctrlmsg;

    struct msghdr msg = {
        .msg_name = NULL,
        .msg_namelen = 0,
        .msg_iov = &iovmsg,
        .msg_iovlen = 1,
        .msg_flags = 0,
        .msg_control = ctrlmsg.bytes,
        .msg_controllen = sizeof(ctrlmsg.bytes)
    };

    struct cmsghdr *cmsg = CMSG_FIRSTHDR(&msg);
    cmsg->cmsg_level = SOL_SOCKET;
    cmsg->cmsg_type = SCM_RIGHTS;
    cmsg->cmsg_len = CMSG_LEN(sizeof(int));
    ((int*)CMSG_DATA(cmsg))[0] = ancillaryFd;

    ssize_t result;
    do {
        result = sendmsg(clientFd, &msg, MSG_NOSIGNAL);
    } while (result < 0 && errno == EINTR);

    return (jint) result;
}

JNIEXPORT jboolean JNICALL
Java_com_winlator_cmod_xconnector_XConnectorEpoll_waitForSocketRead(JNIEnv *env, jobject obj, jint clientFd, jint shutdownFd) {
    struct pollfd pfds[2];
    pfds[0].fd = clientFd;
    pfds[0].events = POLLIN;

    pfds[1].fd = shutdownFd;
    pfds[1].events = POLLIN;

    int res;
    do {
        res = poll(pfds, 2, -1);
    } while (res < 0 && errno == EINTR);
    if (res < 0 || (pfds[1].revents & (POLLIN | POLLERR | POLLHUP | POLLNVAL))) return JNI_FALSE;

    if (pfds[0].revents & (POLLIN | POLLERR | POLLHUP | POLLNVAL)) {
        jclass cls = (*env)->GetObjectClass(env, obj);
        if (cls == NULL) return JNI_FALSE;
        jmethodID handleExistingConnection = (*env)->GetMethodID(env, cls, "handleExistingConnection", "(I)V");
        if (handleExistingConnection == NULL) return JNI_FALSE;
        (*env)->CallVoidMethod(env, obj, handleExistingConnection, clientFd);
        if ((*env)->ExceptionCheck(env)) return JNI_FALSE;
    }
    return JNI_TRUE;
}

JNIEXPORT jintArray JNICALL
Java_com_winlator_cmod_xconnector_XConnectorEpoll_pollEpollEvents(JNIEnv *env, jobject obj,
                                                             jint epollFd, jint maxEvents) {
    if (maxEvents <= 0 || maxEvents > MAX_EVENTS) return NULL;

    struct epoll_event events[MAX_EVENTS];
    int numFds;
    do {
        numFds = epoll_wait(epollFd, events, maxEvents, -1);
    } while (numFds < 0 && errno == EINTR);
    if (numFds < 0) return NULL;

    jintArray result = (*env)->NewIntArray(env, numFds);
    if (result == NULL) return NULL;
    if (numFds == 0) return result;

    jint *r = (*env)->GetIntArrayElements(env, result, NULL);
    if (r == NULL) return NULL;

    for (int i = 0; i < numFds; i++) {
        r[i] = events[i].data.fd;
    }

    (*env)->ReleaseIntArrayElements(env, result, r, 0);
    return result;
}
