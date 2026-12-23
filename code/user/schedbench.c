#include <ulib.h>
#include <string.h>

// Four finite CPU jobs. Fork order is 0..3; priority and estimated burst are
// intentionally different so FIFO, SJF, priority RR and HRRN choose different
// first jobs while RR/Stride/CFS can be compared by runtime progress.
#define JOBS 4
#define WORK_PER_UNIT 8000000U

struct job_desc {
    unsigned int priority;
    unsigned int burst;
};

static const struct job_desc jobs[JOBS] = {
    {6, 6}, // pid order: first forked
    {8, 8}, // highest priority/weight, longest job
    {2, 2}, // shortest job
    {4, 4},
};

static unsigned int epoch;
static int pids[JOBS];

static char *append_text(char *p, const char *s)
{
    while (*s)
    {
        *p++ = *s++;
    }
    return p;
}

static char *append_uint(char *p, unsigned int value)
{
    char tmp[12];
    int n = 0;
    if (value == 0)
    {
        *p++ = '0';
        return p;
    }
    while (value > 0)
    {
        tmp[n++] = (char)('0' + value % 10);
        value /= 10;
    }
    while (n > 0)
    {
        *p++ = tmp[--n];
    }
    return p;
}

static void spin_work(unsigned int units)
{
    volatile unsigned int x = 0x12345678U;
    unsigned int total = units * WORK_PER_UNIT;
    for (unsigned int i = 0; i < total; i++)
    {
        x = x * 1664525U + 1013904223U;
    }
    (void)x;
}

static void worker(int idx)
{
    unsigned int burst = jobs[idx].burst;
    unsigned int begin = gettime_msec();
    char line[128], *p;

    p = append_text(line, "bench start pid=");
    p = append_uint(p, (unsigned int)getpid());
    p = append_text(p, " job=");
    p = append_uint(p, (unsigned int)idx);
    p = append_text(p, " prio=");
    p = append_uint(p, jobs[idx].priority);
    p = append_text(p, " burst=");
    p = append_uint(p, burst);
    p = append_text(p, " at=");
    p = append_uint(p, begin - epoch);
    *p = 0;
    lab6_putline(line);

    spin_work(burst);
    unsigned int end = gettime_msec();

    p = append_text(line, "bench done  pid=");
    p = append_uint(p, (unsigned int)getpid());
    p = append_text(p, " job=");
    p = append_uint(p, (unsigned int)idx);
    p = append_text(p, " prio=");
    p = append_uint(p, jobs[idx].priority);
    p = append_text(p, " burst=");
    p = append_uint(p, burst);
    p = append_text(p, " turnaround=");
    p = append_uint(p, end - epoch);
    *p = 0;
    lab6_putline(line);
    exit((int)burst);
}

int main(void)
{
    memset(pids, 0, sizeof(pids));
    epoch = gettime_msec();

    char line[128], *p = append_text(line, "schedbench begin epoch=");
    p = append_uint(p, epoch);
    p = append_text(p, " jiffies=");
    p = append_uint(p, epoch / 10);
    *p = 0;
    lab6_putline(line);

    // Keep the parent out of the ready set while all jobs are being forked;
    // each child receives its own estimator/weight explicitly.
    lab6_setpriority(0xffffffffU);
    for (int i = 0; i < JOBS; i++)
    {
        lab6_set_next_priority(jobs[i].priority);
        pids[i] = fork();
        if (pids[i] == 0)
        {
            worker(i);
        }
        if (pids[i] < 0)
        {
            for (int j = 0; j < i; j++)
            {
                kill(pids[j]);
            }
            panic("schedbench fork failed at job %d\n", i);
        }
    }
    lab6_setpriority(1);

    for (int i = 0; i < JOBS; i++)
    {
        int code = 0;
        waitpid(pids[i], &code);
    }
    unsigned int finish = gettime_msec();
    p = append_text(line, "schedbench finished total=");
    p = append_uint(p, finish - epoch);
    *p = 0;
    lab6_putline(line);
    return 0;
}
