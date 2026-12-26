#include <ulib.h>
#include <stdio.h>

// Challenge 1. Compile the user program and kernel with the same LAB6_SCHED.
#ifndef LAB6_SCHED
#define LAB6_SCHED 4
#endif
#ifndef BENCH_CASE
#define BENCH_CASE 1
#endif
#define WORK_PER_UNIT 8000000U
#define CAL_UNITS 8U
#define TICK_MS 10U
#define JOBS 4

struct job_desc {
    unsigned int priority;
    unsigned int burst;
};

static const struct job_desc jobs[JOBS] = {
#if BENCH_CASE == 1
    {1, 6}, {1, 8}, {1, 2}, {1, 4}, // Same weight, unequal work.
#elif BENCH_CASE == 2
    {6, 5}, {8, 5}, {2, 5}, {4, 5}, // Equal work, unequal weights.
#elif BENCH_CASE == 3
    {2, 8}, {8, 2}, {2, 6}, {8, 4}, // Release jobs 2 and 3 after job 1.
#else
#error "BENCH_CASE must be 1, 2 or 3"
#endif
};

static unsigned int epoch, calibration_ms;
static int pids[JOBS];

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

static unsigned int service_ms(int idx)
{
    return (calibration_ms * jobs[idx].burst + CAL_UNITS / 2) / CAL_UNITS;
}

static unsigned int scheduling_hint(int idx)
{
#if LAB6_SCHED == 3 || LAB6_SCHED == 6
    // SJF and HRRN interpret the field as estimated CPU service in ticks.
    unsigned int ticks = (service_ms(idx) + TICK_MS / 2) / TICK_MS;
    return ticks ? ticks : 1;
#else
    return jobs[idx].priority;
#endif
}

static void worker(int idx, unsigned int arrival)
{
    unsigned int begin = gettime_msec();
    spin_work(jobs[idx].burst);
    unsigned int turnaround = gettime_msec() - arrival;
    unsigned int response = begin - arrival;
    // No per-process CPU clock is exposed. Estimate from the solo run and
    // clamp to the initial queue delay, which is already observed.
    unsigned int elapsed = turnaround - response;
    unsigned int service = service_ms(idx);
    unsigned int wait_est = response + (elapsed > service ? elapsed - service : 0);
    char line[128];
    snprintf(line, sizeof(line),
             "BENCH case=%d job=%d prio=%u burst=%u arrival=%u response=%u turnaround=%u wait_est=%u",
             BENCH_CASE, idx, jobs[idx].priority, jobs[idx].burst,
             arrival - epoch, response, turnaround, wait_est);
    lab6_putline(line);
    exit(0);
}

static void reap(int idx)
{
    int code = -1;
    if (waitpid(pids[idx], &code) != 0 || code != 0)
    {
        panic("schedbench wait failed at job %d\n", idx);
    }
    pids[idx] = 0;
}

int main(void)
{
    char line[128];
    unsigned int start = gettime_msec();
    spin_work(CAL_UNITS);
    calibration_ms = gettime_msec() - start;
    assert(calibration_ms != 0);
    snprintf(line, sizeof(line),
             "schedbench begin case=%d sched=%d calibration_ms=%u units=%u",
             BENCH_CASE, LAB6_SCHED, calibration_ms, CAL_UNITS);
    lab6_putline(line);
    epoch = gettime_msec();
    for (int i = 0; i < JOBS; i++)
    {
#if BENCH_CASE == 3
        if (i == 2)
        {
            reap(1);
        }
#endif
        lab6_set_next_priority(scheduling_hint(i));
        // Timestamp just before fork. The resolution is one 10 ms tick.
        unsigned int arrival = gettime_msec();
        pids[i] = fork();
        if (pids[i] == 0)
        {
            worker(i, arrival);
        }
        if (pids[i] < 0)
        {
            for (int j = 0; j < i; j++)
            {
                if (pids[j] > 0)
                {
                    kill(pids[j]);
                }
            }
            panic("schedbench fork failed at job %d\n", i);
        }
    }
    for (int i = 0; i < JOBS; i++)
    {
        if (pids[i] > 0)
        {
            reap(i);
        }
    }
    snprintf(line, sizeof(line), "schedbench finished total=%u", gettime_msec() - epoch);
    lab6_putline(line);
    return 0;
}
