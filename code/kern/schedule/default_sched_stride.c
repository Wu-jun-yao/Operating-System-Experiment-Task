#include <defs.h>
#include <list.h>
#include <proc.h>
#include <assert.h>
#include <default_sched.h>
#include <stdio.h>

// lab6 function3 2513871：Stride Scheduling + 斜堆优先队列
#define BIG_STRIDE 0x7fffffffU

static int
proc_stride_comp_f(void *a, void *b)
{
    struct proc_struct *pa = le2proc(a, lab6_run_pool);
    struct proc_struct *pb = le2proc(b, lab6_run_pool);
    // 用有符号差值比较回绕后的 uint32_t；差值绝对值不超过 BIG_STRIDE。
    int32_t delta = (int32_t)(pa->lab6_stride - pb->lab6_stride);
    if (delta < 0)
    {
        return -1;
    }
    if (delta > 0)
    {
        return 1;
    }
    return (pa->pid < pb->pid) ? -1 : 1;
}

static void
stride_init(struct run_queue *rq)
{
    list_init(&(rq->run_list));
    rq->lab6_run_pool = NULL;
    rq->proc_num = 0;
    rq->max_time_slice = MAX_TIME_SLICE;
}

static void
stride_enqueue(struct run_queue *rq, struct proc_struct *proc)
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
    if (rq->max_time_slice <= 0)
    {
        rq->max_time_slice = MAX_TIME_SLICE;
    }
    if (proc->time_slice <= 0 || proc->time_slice > rq->max_time_slice)
    {
        proc->time_slice = rq->max_time_slice;
    }
    proc->rq = rq;
    rq->lab6_run_pool = skew_heap_insert(rq->lab6_run_pool,
                                         &(proc->lab6_run_pool),
                                         proc_stride_comp_f);
    rq->proc_num++;
}

static void
stride_dequeue(struct run_queue *rq, struct proc_struct *proc)
{
    assert(rq != NULL && proc != NULL);
    if (proc->rq != rq)
    {
        return;
    }
    rq->lab6_run_pool = skew_heap_remove(rq->lab6_run_pool,
                                         &(proc->lab6_run_pool),
                                         proc_stride_comp_f);
    skew_heap_init(&(proc->lab6_run_pool));
    proc->rq = NULL;
    assert(rq->proc_num > 0);
    rq->proc_num--;
}

static struct proc_struct *
stride_pick_next(struct run_queue *rq)
{
    if (rq->lab6_run_pool == NULL)
    {
        return NULL;
    }
    struct proc_struct *proc = le2proc(rq->lab6_run_pool, lab6_run_pool);
    if (proc->lab6_priority == 0)
    {
        proc->lab6_priority = 1;
    }
    uint32_t pass = BIG_STRIDE / proc->lab6_priority;
    /* Keep progress even when priority exceeds BIG_STRIDE. */
    proc->lab6_stride += (pass == 0) ? 1U : pass;
    return proc;
}

static void
stride_proc_tick(struct run_queue *rq, struct proc_struct *proc)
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

struct sched_class stride_sched_class = {
    .name = "stride_scheduler",
    .init = stride_init,
    .enqueue = stride_enqueue,
    .dequeue = stride_dequeue,
    .pick_next = stride_pick_next,
    .proc_tick = stride_proc_tick,
    .update = NULL,
};
