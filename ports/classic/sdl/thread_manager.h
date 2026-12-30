/* SPDX-License-Identifier: GPL-3.0-or-later */
#ifndef WESTSTAR_THREAD_MANAGER_H
#define WESTSTAR_THREAD_MANAGER_H

#include <MacTypes.h>

/* PowerPC CFM declarations for the subset of ThreadsLib used by this port. */
typedef uint32_t ThreadID;
typedef pascal void *(*ThreadEntry)(void *);
enum { kCooperativeThread = 1 };

pascal OSErr NewThread(uint32_t style, ThreadEntry entry, void *param,
                       Size stack_size, uint32_t options, void **result,
                       ThreadID *id);
pascal OSErr GetCurrentThread(ThreadID *id);
pascal OSErr YieldToAnyThread(void);

#endif
