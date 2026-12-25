/* Parts of the title's main thread run on the machine's other cores.
 *
 * A batch is a function every worker calls once; it takes pieces of the work until none are
 * left. The thread that starts a batch takes pieces itself and never waits for a worker that
 * has not begun, so a phone with no core to spare loses only the cost of waking. */
#ifndef MM3_JOBS_H
#define MM3_JOBS_H
#include <stdint.h>

#define MM3_JOB_WORKERS 4
typedef struct Mm3JobWorker {
    int index;
    uint32_t stack;         /* top of a guest stack of its own */
} Mm3JobWorker;
typedef void (*Mm3JobFunction)(void *context, const Mm3JobWorker *worker);

/* Workers there are; starts them the first time. 0: no spare cores, or MM3_JOBS=0. */
int mm3_jobs_workers(void);
/* Hands a batch out. `context` must stay valid until mm3_jobs_end has returned. */
void mm3_jobs_begin(Mm3JobFunction function, void *context);
/* No worker enters the batch any more; waits for those inside. */
void mm3_jobs_end(void);
/* One round of a short wait for a piece a worker is on. */
void mm3_jobs_pause(unsigned round);
#endif
