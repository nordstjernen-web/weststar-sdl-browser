/* SPDX-License-Identifier: GPL-3.0-or-later */
#include <SDL2/SDL_thread.h>
#include <SDL2/SDL_timer.h>
#include <SDL2/SDL_mutex.h>

static _Thread_local int local_value = 23;

struct exchange {
    SDL_mutex *lock;
    SDL_cond *done;
    SDL_TLSID tls;
    SDL_threadID worker;
    SDL_atomic_t started;
    int value;
};

static int calculate(void *data)
{
    struct exchange *job = data;
    job->worker = SDL_ThreadID();
    int local_ok = local_value == 23;
    local_value = 99;
    int isolated = !SDL_TLSGet(job->tls) &&
                   !SDL_TLSSet(job->tls, &job->worker, NULL);
    int result = SDL_TryLockMutex(job->lock);
    if (result == 0)
        SDL_UnlockMutex(job->lock);
    SDL_AtomicSet(&job->started, result == SDL_MUTEX_TIMEDOUT);
    SDL_LockMutex(job->lock);
    job->value *= 2;
    SDL_CondSignal(job->done);
    SDL_UnlockMutex(job->lock);
    SDL_Delay(0);  /* Give the parent a chance to join before returning. */
    return local_ok && isolated && SDL_TLSGet(job->tls) == &job->worker ? 17 : -1;
}

int weststar_thread_probe(void)
{
    struct exchange job = {0};
    SDL_threadID main_id = SDL_ThreadID();
    int ok = 0, status = -1;
    job.lock = SDL_CreateMutex();
    job.done = SDL_CreateCond();
    job.tls = SDL_TLSCreate();
    if (!main_id || !job.lock || !job.done || !job.tls ||
        SDL_TLSSet(job.tls, &main_id, NULL))
        goto cleanup;

    local_value = 44;
    SDL_LockMutex(job.lock);
    SDL_Thread *thread = SDL_CreateThread(calculate, "calculate", &job);
    if (thread) {
        Uint32 start = SDL_GetTicks();
        while (!SDL_AtomicGet(&job.started) && SDL_GetTicks() - start < 2000)
            SDL_Delay(0);
        job.value = 21;
        ok = SDL_AtomicGet(&job.started) &&
             !SDL_CondWaitTimeout(job.done, job.lock, 2000) &&
             job.worker && job.worker != main_id &&
             job.worker == SDL_GetThreadID(thread);
    }
    SDL_UnlockMutex(job.lock);
    if (thread)
        SDL_WaitThread(thread, &status);
    ok = ok && local_value == 44 && status == 17 && job.value == 42 &&
         SDL_TLSGet(job.tls) == &main_id;
    SDL_TLSSet(job.tls, NULL, NULL);

cleanup:
    SDL_DestroyCond(job.done);
    SDL_DestroyMutex(job.lock);
    return ok;
}
