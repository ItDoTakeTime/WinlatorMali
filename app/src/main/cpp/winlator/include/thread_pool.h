#ifndef WINLATOR_THREAD_POOL_H
#define WINLATOR_THREAD_POOL_H

#include <stdbool.h>
#include <stdint.h>
#include <stdlib.h>
#include <pthread.h>

typedef struct ThreadPool_Task {
    void (*func)(void* param);
    void* param;
    struct ThreadPool_Task* next;
} ThreadPool_Task;

typedef struct ThreadPool {
    unsigned int numThreads;
    unsigned int numThreadsWorking;
    bool running;
    pthread_mutex_t taskMutex;
    pthread_cond_t taskCond;
    pthread_cond_t threadIdleCond;
    ThreadPool_Task* firstTask;
    ThreadPool_Task* lastTask;
} ThreadPool;

static inline ThreadPool_Task* ThreadPool_getTask(ThreadPool* threadPool) {
    if (!threadPool || !threadPool->firstTask) return NULL;

    ThreadPool_Task* task = threadPool->firstTask;
    threadPool->firstTask = task->next;
    if (!threadPool->firstTask) threadPool->lastTask = NULL;
    return task;
}

static inline void* threadPoolWorker(void* param) {
    ThreadPool* threadPool = param;

    for (;;) {
        pthread_mutex_lock(&threadPool->taskMutex);
        while (!threadPool->firstTask && threadPool->running) {
            pthread_cond_wait(&threadPool->taskCond, &threadPool->taskMutex);
        }

        if (!threadPool->running) {
            threadPool->numThreads--;
            pthread_cond_broadcast(&threadPool->threadIdleCond);
            pthread_mutex_unlock(&threadPool->taskMutex);
            return NULL;
        }

        ThreadPool_Task* task = ThreadPool_getTask(threadPool);
        if (task) threadPool->numThreadsWorking++;
        pthread_mutex_unlock(&threadPool->taskMutex);

        if (task) {
            task->func(task->param);
            free(task);
        }

        pthread_mutex_lock(&threadPool->taskMutex);
        if (task) threadPool->numThreadsWorking--;
        if (!threadPool->firstTask && threadPool->numThreadsWorking == 0) {
            pthread_cond_broadcast(&threadPool->threadIdleCond);
        }
        pthread_mutex_unlock(&threadPool->taskMutex);
    }
}

static inline ThreadPool* ThreadPool_init(int numThreads) {
    if (numThreads <= 0) return NULL;

    ThreadPool* threadPool = calloc(1, sizeof(ThreadPool));
    if (!threadPool) return NULL;

    if (pthread_mutex_init(&threadPool->taskMutex, NULL) != 0) {
        free(threadPool);
        return NULL;
    }
    if (pthread_cond_init(&threadPool->taskCond, NULL) != 0) {
        pthread_mutex_destroy(&threadPool->taskMutex);
        free(threadPool);
        return NULL;
    }
    if (pthread_cond_init(&threadPool->threadIdleCond, NULL) != 0) {
        pthread_cond_destroy(&threadPool->taskCond);
        pthread_mutex_destroy(&threadPool->taskMutex);
        free(threadPool);
        return NULL;
    }

    threadPool->running = true;
    pthread_mutex_lock(&threadPool->taskMutex);
    for (int i = 0; i < numThreads; i++) {
        pthread_t thread;
        if (pthread_create(&thread, NULL, threadPoolWorker, threadPool) != 0) break;
        threadPool->numThreads++;
        pthread_detach(thread);
    }
    pthread_mutex_unlock(&threadPool->taskMutex);

    if (threadPool->numThreads == 0) {
        threadPool->running = false;
        pthread_cond_destroy(&threadPool->threadIdleCond);
        pthread_cond_destroy(&threadPool->taskCond);
        pthread_mutex_destroy(&threadPool->taskMutex);
        free(threadPool);
        return NULL;
    }
    return threadPool;
}

static inline void ThreadPool_run(ThreadPool* threadPool, void (*func)(void*), void* param) {
    if (!threadPool || !func) return;

    ThreadPool_Task* task = malloc(sizeof(ThreadPool_Task));
    if (!task) {
        func(param);
        return;
    }
    task->func = func;
    task->param = param;
    task->next = NULL;

    pthread_mutex_lock(&threadPool->taskMutex);
    if (!threadPool->running) {
        pthread_mutex_unlock(&threadPool->taskMutex);
        free(task);
        return;
    }

    if (threadPool->lastTask) threadPool->lastTask->next = task;
    else threadPool->firstTask = task;
    threadPool->lastTask = task;

    pthread_cond_signal(&threadPool->taskCond);
    pthread_mutex_unlock(&threadPool->taskMutex);
}

static inline void ThreadPool_wait(ThreadPool* threadPool) {
    if (!threadPool) return;

    pthread_mutex_lock(&threadPool->taskMutex);
    while (threadPool->firstTask || threadPool->numThreadsWorking > 0) {
        pthread_cond_wait(&threadPool->threadIdleCond, &threadPool->taskMutex);
    }
    pthread_mutex_unlock(&threadPool->taskMutex);
}

static inline void ThreadPool_destroy(ThreadPool* threadPool) {
    if (!threadPool) return;

    pthread_mutex_lock(&threadPool->taskMutex);
    ThreadPool_Task* curr = threadPool->firstTask;
    while (curr) {
        ThreadPool_Task* next = curr->next;
        free(curr);
        curr = next;
    }
    threadPool->firstTask = NULL;
    threadPool->lastTask = NULL;
    threadPool->running = false;
    pthread_cond_broadcast(&threadPool->taskCond);
    while (threadPool->numThreads > 0) {
        pthread_cond_wait(&threadPool->threadIdleCond, &threadPool->taskMutex);
    }
    pthread_mutex_unlock(&threadPool->taskMutex);

    pthread_mutex_destroy(&threadPool->taskMutex);
    pthread_cond_destroy(&threadPool->taskCond);
    pthread_cond_destroy(&threadPool->threadIdleCond);
    free(threadPool);
}

#endif
