/* Extra test only. Link with --wrap=sched_init in a temporary build. */
#include <defs.h>
#include <assert.h>
#include <proc.h>
#include <default_sched.h>
#include <stdio.h>
#include <string.h>
void __real_sched_init(void);
static struct proc_struct a, b;
static struct run_queue q;
static void reset_task(struct proc_struct *p, int pid) {
    memset(p,0,sizeof(*p));
    list_init(&p->run_link);
    skew_heap_init(&p->lab6_run_pool);
    p->pid=pid;
    p->time_slice=MAX_TIME_SLICE+100;
    p->lab6_priority=0xffffffffU;
}
void __wrap_sched_init(void) {
    struct sched_class *classes[]={&default_sched_class,&stride_sched_class,&cfs_sched_class};
    for(int i=0;i<3;++i){
        struct sched_class *s=classes[i];
        s->init(&q);
        reset_task(&a,10);
        assert(!s->pick_next(&q));
        s->enqueue(&q,&a);
        s->enqueue(&q,&a);
        assert(q.proc_num==1 && a.time_slice==MAX_TIME_SLICE);
        assert(s->pick_next(&q)==&a);
        s->dequeue(&q,&a);
        s->proc_tick(&q,&a);
        if(i) assert(a.lab6_stride==1);
        assert(!q.proc_num && !a.rq);
        cprintf("BOUNDARY %s PASS\n",s->name);
    }
    struct sched_class *s=&stride_sched_class;
    s->init(&q);
    reset_task(&a,11); reset_task(&b,12);
    a.lab6_stride=0xfffffffeU;
    b.lab6_stride=2;
    b.lab6_priority=0;
    s->enqueue(&q,&b);
    s->enqueue(&q,&a);
    assert(b.lab6_priority==1 && s->pick_next(&q)==&a);
    s->dequeue(&q,&a);
    s->dequeue(&q,&b);
    cprintf("BOUNDARY wrap and zero weight PASS\n");
    __real_sched_init();
}
