#include <defs.h>
#include <list.h>
#include <proc.h>
#include <assert.h>
#include <default_sched.h>
#include <clock.h>

/*
 * Challenge 1: FIFO, SJF, priority-aware RR, and HRRN.
 * Challenge 2: a CFS-style virtual-runtime scheduler.
 *
 * FIFO/SJF/HRRN are intentionally non-preemptive: their time slice is set to
 * a very large value and proc_tick does not request rescheduling.  SJF and
 * HRRN use lab6_priority as a user-supplied estimated burst in ticks (>= 1);
 * smaller values mean shorter expected jobs.  For Stride/CFS the same field
 * is a positive CPU weight.
 */
#define LAB6_INFINITE_SLICE 0x7fffffff
#define CFS_WEIGHT_SCALE 1024U

static void
list_enqueue_init(struct run_queue *rq, struct proc_struct *proc, int slice)
{
    assert(rq != NULL && proc != NULL);
    if (proc->rq == rq)
    {
        return;
    }
    assert(proc->rq == NULL);
    proc->rq = rq;
    proc->time_slice = slice;
    list_add_before(&(rq->run_list), &(proc->run_link));
    rq->proc_num++;
}

static void
list_dequeue_common(struct run_queue *rq, struct proc_struct *proc)
{
    assert(rq != NULL && proc != NULL);
    if (proc->rq != rq)
    {
        return;
    }
    list_del_init(&(proc->run_link));
    proc->rq = NULL;
    assert(rq->proc_num > 0);
    rq->proc_num--;
}

/* ------------------------------ FIFO ------------------------------ */
static void fifo_init(struct run_queue *rq)
{
    list_init(&(rq->run_list));
    rq->proc_num = 0;
    rq->max_time_slice = MAX_TIME_SLICE;
    rq->lab6_run_pool = NULL;
}

static void fifo_enqueue(struct run_queue *rq, struct proc_struct *proc)
{
    list_enqueue_init(rq, proc, LAB6_INFINITE_SLICE);
}

static void fifo_dequeue(struct run_queue *rq, struct proc_struct *proc)
{
    list_dequeue_common(rq, proc);
}

static struct proc_struct *fifo_pick_next(struct run_queue *rq)
{
    if (list_empty(&(rq->run_list)))
    {
        return NULL;
    }
    return le2proc(list_next(&(rq->run_list)), run_link);
}

static void fifo_proc_tick(struct run_queue *rq, struct proc_struct *proc)
{
    (void)rq;
    (void)proc;
    /* Non-preemptive: a running job leaves CPU only by block/yield/exit. */
}

struct sched_class fifo_sched_class = {
    .name = "fifo_scheduler",
    .init = fifo_init,
    .enqueue = fifo_enqueue,
    .dequeue = fifo_dequeue,
    .pick_next = fifo_pick_next,
    .proc_tick = fifo_proc_tick,
    .update = NULL,
};

/* -------------------------- SJF (estimated) ------------------------ */
static void sjf_init(struct run_queue *rq)
{
    list_init(&(rq->run_list));
    rq->proc_num = 0;
    rq->max_time_slice = MAX_TIME_SLICE;
    rq->lab6_run_pool = NULL;
}

static void sjf_insert_sorted(struct run_queue *rq, struct proc_struct *proc)
{
    list_entry_t *le = &(rq->run_list);
    uint32_t burst = (proc->lab6_priority == 0) ? 1 : proc->lab6_priority;
    while ((le = list_next(le)) != &(rq->run_list))
    {
        struct proc_struct *p = le2proc(le, run_link);
        uint32_t pburst = (p->lab6_priority == 0) ? 1 : p->lab6_priority;
        if (burst < pburst)
        {
            list_add_before(le, &(proc->run_link));
            return;
        }
    }
    list_add_before(&(rq->run_list), &(proc->run_link));
}

static void sjf_enqueue(struct run_queue *rq, struct proc_struct *proc)
{
    assert(rq != NULL && proc != NULL);
    if (proc->rq == rq)
    {
        return;
    }
    assert(proc->rq == NULL);
    if (proc->lab6_priority == 0)
    {
        proc->lab6_priority = 1;
    }
    proc->time_slice = LAB6_INFINITE_SLICE;
    proc->rq = rq;
    sjf_insert_sorted(rq, proc);
    rq->proc_num++;
}

static void sjf_dequeue(struct run_queue *rq, struct proc_struct *proc)
{
    list_dequeue_common(rq, proc);
}

static struct proc_struct *sjf_pick_next(struct run_queue *rq)
{
    if (list_empty(&(rq->run_list)))
    {
        return NULL;
    }
    return le2proc(list_next(&(rq->run_list)), run_link);
}

static void sjf_proc_tick(struct run_queue *rq, struct proc_struct *proc)
{
    (void)rq;
    (void)proc;
}

static void sjf_update(struct run_queue *rq, struct proc_struct *proc)
{
    if (proc->rq != rq)
    {
        return;
    }
    list_del_init(&(proc->run_link));
    sjf_insert_sorted(rq, proc);
}

struct sched_class sjf_sched_class = {
    .name = "sjf_scheduler",
    .init = sjf_init,
    .enqueue = sjf_enqueue,
    .dequeue = sjf_dequeue,
    .pick_next = sjf_pick_next,
    .proc_tick = sjf_proc_tick,
    .update = sjf_update,
};

/* ----------------------- Priority-aware RR ------------------------- */
static void prio_rr_init(struct run_queue *rq)
{
    list_init(&(rq->run_list));
    rq->proc_num = 0;
    rq->max_time_slice = MAX_TIME_SLICE;
    rq->lab6_run_pool = NULL;
}

static int prio_slice(struct run_queue *rq, struct proc_struct *proc)
{
    uint32_t p = (proc->lab6_priority == 0) ? 1 : proc->lab6_priority;
    uint64_t slice = (uint64_t)rq->max_time_slice * p;
    return (slice > 50) ? 50 : (int)slice;
}

static void prio_rr_enqueue(struct run_queue *rq, struct proc_struct *proc)
{
    list_enqueue_init(rq, proc, prio_slice(rq, proc));
}

static void prio_rr_dequeue(struct run_queue *rq, struct proc_struct *proc)
{
    list_dequeue_common(rq, proc);
}

static struct proc_struct *prio_rr_pick_next(struct run_queue *rq)
{
    if (list_empty(&(rq->run_list)))
    {
        return NULL;
    }
    struct proc_struct *best = NULL;
    list_entry_t *le = &(rq->run_list);
    while ((le = list_next(le)) != &(rq->run_list))
    {
        struct proc_struct *p = le2proc(le, run_link);
        uint32_t pp = (p->lab6_priority == 0) ? 1 : p->lab6_priority;
        uint32_t bp = (best == NULL)
                          ? 0
                          : ((best->lab6_priority == 0) ? 1
                                                       : best->lab6_priority);
        if (best == NULL || pp > bp)
        {
            best = p;
        }
    }
    return best;
}

static void prio_rr_proc_tick(struct run_queue *rq, struct proc_struct *proc)
{
    (void)rq;
    if (proc->time_slice > 0)
    {
        proc->time_slice--;
    }
    if (proc->time_slice == 0)
    {
        proc->need_resched = 1;
    }
}

struct sched_class prio_rr_sched_class = {
    .name = "priority_rr_scheduler",
    .init = prio_rr_init,
    .enqueue = prio_rr_enqueue,
    .dequeue = prio_rr_dequeue,
    .pick_next = prio_rr_pick_next,
    .proc_tick = prio_rr_proc_tick,
    .update = NULL,
};

/* ------------------------------ HRRN ------------------------------- */
static void hrrn_init(struct run_queue *rq)
{
    list_init(&(rq->run_list));
    rq->proc_num = 0;
    rq->max_time_slice = MAX_TIME_SLICE;
    rq->lab6_run_pool = NULL;
}

static void hrrn_enqueue(struct run_queue *rq, struct proc_struct *proc)
{
    assert(rq != NULL && proc != NULL);
    if (proc->rq == rq)
    {
        return;
    }
    assert(proc->rq == NULL);
    if (proc->lab6_priority == 0)
    {
        proc->lab6_priority = 1;
    }
    proc->lab6_stride = (uint32_t)ticks; /* time of entry into the ready queue */
    list_enqueue_init(rq, proc, LAB6_INFINITE_SLICE);
}

static void hrrn_dequeue(struct run_queue *rq, struct proc_struct *proc)
{
    list_dequeue_common(rq, proc);
}

static uint64_t hrrn_burst(struct proc_struct *p)
{
    return (p->lab6_priority == 0) ? 1 : p->lab6_priority;
}

static struct proc_struct *hrrn_pick_next(struct run_queue *rq)
{
    if (list_empty(&(rq->run_list)))
    {
        return NULL;
    }
    const uint32_t now = (uint32_t)ticks;
    struct proc_struct *best = NULL;
    list_entry_t *le = &(rq->run_list);
    while ((le = list_next(le)) != &(rq->run_list))
    {
        struct proc_struct *p = le2proc(le, run_link);
        if (best == NULL)
        {
            best = p;
            continue;
        }
        uint64_t pb = hrrn_burst(p), bb = hrrn_burst(best);
        /* Compare 1 + wait/burst without the common 1.  Unsigned
         * subtraction permits wrap for waits shorter than 2^32 ticks.
         * Each product of two 32-bit values fits in uint64_t. */
        uint32_t wait_p = now - p->lab6_stride;
        uint32_t wait_best = now - best->lab6_stride;
        uint64_t left = wait_p * bb;
        uint64_t right = wait_best * pb;
        if (left > right)
        {
            best = p;
        }
    }
    return best;
}

static void hrrn_proc_tick(struct run_queue *rq, struct proc_struct *proc)
{
    (void)rq;
    (void)proc;
}

struct sched_class hrrn_sched_class = {
    .name = "hrrn_scheduler",
    .init = hrrn_init,
    .enqueue = hrrn_enqueue,
    .dequeue = hrrn_dequeue,
    .pick_next = hrrn_pick_next,
    .proc_tick = hrrn_proc_tick,
    .update = NULL,
};

/* -------------------- CFS-style virtual runtime -------------------- */
static uint32_t cfs_min_vruntime;

static int cfs_before(uint32_t a, uint32_t b)
{
    return (int32_t)(a - b) < 0;
}

static int cfs_comp_f(void *a, void *b)
{
    struct proc_struct *pa = le2proc(a, lab6_run_pool);
    struct proc_struct *pb = le2proc(b, lab6_run_pool);
    if (cfs_before(pa->lab6_stride, pb->lab6_stride))
    {
        return -1;
    }
    if (cfs_before(pb->lab6_stride, pa->lab6_stride))
    {
        return 1;
    }
    return (pa->pid < pb->pid) ? -1 : 1;
}

static void cfs_init(struct run_queue *rq)
{
    list_init(&(rq->run_list));
    rq->proc_num = 0;
    rq->max_time_slice = MAX_TIME_SLICE;
    rq->lab6_run_pool = NULL;
    cfs_min_vruntime = 0;
}

static uint32_t cfs_weight(struct proc_struct *proc)
{
    return (proc->lab6_priority == 0) ? 1 : proc->lab6_priority;
}

static void cfs_enqueue(struct run_queue *rq, struct proc_struct *proc)
{
    assert(rq != NULL && proc != NULL);
    if (proc->rq == rq)
    {
        return;
    }
    assert(proc->rq == NULL);
    if (proc->lab6_priority == 0)
    {
        proc->lab6_priority = 1;
    }
    /* A woken task cannot bank an unbounded advantage over running tasks. */
    if (cfs_before(proc->lab6_stride, cfs_min_vruntime))
    {
        proc->lab6_stride = cfs_min_vruntime;
    }
    proc->time_slice = rq->max_time_slice;
    proc->rq = rq;
    rq->lab6_run_pool = skew_heap_insert(rq->lab6_run_pool,
                                         &(proc->lab6_run_pool),
                                         cfs_comp_f);
    rq->proc_num++;
}

static void cfs_dequeue(struct run_queue *rq, struct proc_struct *proc)
{
    assert(rq != NULL && proc != NULL);
    if (proc->rq != rq)
    {
        return;
    }
    rq->lab6_run_pool = skew_heap_remove(rq->lab6_run_pool,
                                         &(proc->lab6_run_pool),
                                         cfs_comp_f);
    skew_heap_init(&(proc->lab6_run_pool));
    proc->rq = NULL;
    assert(rq->proc_num > 0);
    rq->proc_num--;
}

static struct proc_struct *cfs_pick_next(struct run_queue *rq)
{
    if (rq->lab6_run_pool == NULL)
    {
        return NULL;
    }
    struct proc_struct *proc = le2proc(rq->lab6_run_pool, lab6_run_pool);
    if (cfs_before(cfs_min_vruntime, proc->lab6_stride))
    {
        cfs_min_vruntime = proc->lab6_stride;
    }
    return proc;
}

static void cfs_proc_tick(struct run_queue *rq, struct proc_struct *proc)
{
    (void)rq;
    uint32_t weight = cfs_weight(proc);
    uint32_t delta = CFS_WEIGHT_SCALE / weight;
    /* Clamp integer rounding at one tick of virtual progress. */
    proc->lab6_stride += (delta == 0) ? 1U : delta;
    if (proc->time_slice > 0)
    {
        proc->time_slice--;
    }
    if (proc->time_slice == 0)
    {
        proc->need_resched = 1;
    }
}

static void cfs_update(struct run_queue *rq, struct proc_struct *proc)
{
    /* The heap key is vruntime; weight only affects subsequent ticks. */
    if (proc->rq != rq)
    {
        return;
    }
    (void)proc;
}

struct sched_class cfs_sched_class = {
    .name = "cfs_scheduler",
    .init = cfs_init,
    .enqueue = cfs_enqueue,
    .dequeue = cfs_dequeue,
    .pick_next = cfs_pick_next,
    .proc_tick = cfs_proc_tick,
    .update = cfs_update,
};
