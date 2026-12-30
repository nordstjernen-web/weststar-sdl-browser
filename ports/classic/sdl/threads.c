/* SPDX-License-Identifier: GPL-3.0-or-later */
#include "thread/SDL_systhread.h"
#include "SDL_mutex.h"
#include "SDL_timer.h"
#include "thread_manager.h"

static pascal void *run_thread(void *param)
{
    SDL_RunThread(param);
    /* SDL may already have freed a detached thread here. */
    return NULL;
}

int SDL_SYS_CreateThread(SDL_Thread *thread)
{
    size_t stack = thread->stacksize ? thread->stacksize : 256 * 1024;
    if (stack > INT32_MAX)
        return SDL_SetError("Thread stack too large");

    OSErr err = NewThread(kCooperativeThread, run_thread, thread, (Size)stack,
                          0, NULL, &thread->handle);
    if (err)
        return SDL_SetError("NewThread failed (%d)", (int)err);
    thread->threadid = thread->handle;
    return 0;
}

SDL_threadID SDL_ThreadID(void)
{
    ThreadID id;
    return GetCurrentThread(&id) ? 0 : id;
}

void SDL_SYS_SetupThread(const char *name)
{
    (void)name;
}

int SDL_SYS_SetThreadPriority(SDL_ThreadPriority priority)
{
    (void)priority;
    return SDL_Unsupported();
}

void SDL_SYS_WaitThread(SDL_Thread *thread)
{
    while (SDL_AtomicGet(&thread->state) == SDL_THREAD_STATE_ALIVE)
        YieldToAnyThread();
}

void SDL_SYS_DetachThread(SDL_Thread *thread)
{
    /* No separate native join handle. Let the entry function return. */
    (void)thread;
}

/* Cooperative workers switch only at a yield. Keep the count check and
 * update together, with no yield between them. */
struct SDL_semaphore {
    Uint32 count;
};

SDL_sem *SDL_CreateSemaphore(Uint32 count)
{
    SDL_sem *sem = SDL_malloc(sizeof(*sem));
    if (!sem) {
        SDL_OutOfMemory();
        return NULL;
    }
    sem->count = count;
    return sem;
}

void SDL_DestroySemaphore(SDL_sem *sem)
{
    SDL_free(sem);
}

int SDL_SemWaitTimeout(SDL_sem *sem, Uint32 ms)
{
    if (!sem)
        return SDL_InvalidParamError("sem");
    if (!sem->count) {
        if (!ms)
            return SDL_MUTEX_TIMEDOUT;
        Uint64 start = SDL_GetTicks64();
        do {
            YieldToAnyThread();
            if (!sem->count && ms != SDL_MUTEX_MAXWAIT &&
                SDL_GetTicks64() - start >= ms)
                return SDL_MUTEX_TIMEDOUT;
        } while (!sem->count);
    }
    --sem->count;
    return 0;
}

int SDL_SemTryWait(SDL_sem *sem)
{
    return SDL_SemWaitTimeout(sem, 0);
}

int SDL_SemWait(SDL_sem *sem)
{
    return SDL_SemWaitTimeout(sem, SDL_MUTEX_MAXWAIT);
}

Uint32 SDL_SemValue(SDL_sem *sem)
{
    return sem ? sem->count : 0;
}

int SDL_SemPost(SDL_sem *sem)
{
    if (!sem)
        return SDL_InvalidParamError("sem");
    if (sem->count == UINT32_MAX)
        return SDL_SetError("Semaphore overflow");
    ++sem->count;
    return 0;
}
