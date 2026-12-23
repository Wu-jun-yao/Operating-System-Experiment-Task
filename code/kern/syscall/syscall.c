#include <unistd.h>
#include <proc.h>
#include <syscall.h>
#include <trap.h>
#include <stdio.h>
#include <pmm.h>
#include <assert.h>
#include <clock.h>
#include <error.h>
#include <vmm.h>

// lab5 2513871：sys_* 函数前置声明
static int sys_exit(uint64_t arg[]);
static int sys_fork(uint64_t arg[]);
static int sys_wait(uint64_t arg[]);
static int sys_exec(uint64_t arg[]);
static int sys_yield(uint64_t arg[]);
static int sys_kill(uint64_t arg[]);
static int sys_getpid(uint64_t arg[]);
static int sys_putc(uint64_t arg[]);
static int sys_pgdir(uint64_t arg[]);
static int sys_lab6_putline(uint64_t arg[]);
static int sys_lab6_set_next_priority(uint64_t arg[]);


static int sys_gettime(uint64_t arg[]){
    return (int)ticks*10;
}
static int sys_lab6_set_priority(uint64_t arg[]){
    uint64_t priority = (uint64_t)arg[0];
    lab6_set_priority(priority);
    return 0;
}
static int sys_lab6_putline(uint64_t arg[]){
    const char *user = (const char *)arg[0];
    char line[128];
    if (user == NULL || current->mm == NULL)
    {
        return -E_INVAL;
    }
    int i;
    for (i = 0; i < (int)sizeof(line) - 1; i++)
    {
        if (!user_mem_check(current->mm, (uintptr_t)(user + i), 1, 0))
        {
            return -E_FAULT;
        }
        line[i] = user[i];
        if (line[i] == '\0')
        {
            break;
        }
    }
    line[sizeof(line) - 1] = '\0';
    cprintf("%s\n", line);
    return i;
}
static int sys_lab6_set_next_priority(uint64_t arg[]){
    lab6_set_next_priority((uint32_t)arg[0]);
    return 0;
}
static int (*syscalls[])(uint64_t arg[]) = {
    [SYS_exit]              sys_exit,
    [SYS_fork]              sys_fork,
    [SYS_wait]              sys_wait,
    [SYS_exec]              sys_exec,
    [SYS_yield]             sys_yield,
    [SYS_kill]              sys_kill,
    [SYS_getpid]            sys_getpid,
    [SYS_putc]              sys_putc,
    [SYS_pgdir]             sys_pgdir,
    [SYS_gettime]           sys_gettime,
    [SYS_lab6_set_priority]  sys_lab6_set_priority,
    [SYS_lab6_putline]       sys_lab6_putline,
    [SYS_lab6_set_next_priority] sys_lab6_set_next_priority,
};

#define NUM_SYSCALLS        ((sizeof(syscalls)) / (sizeof(syscalls[0])))

// lab5 function1 2513871（回填进程、内存和系统调用接口）

static int
sys_exit(uint64_t arg[])
{
    return do_exit((int)arg[0]);
}

static int
sys_fork(uint64_t arg[])
{
    struct trapframe *tf = current->tf;
    return do_fork(0, 0, tf);
}

static int
sys_wait(uint64_t arg[])
{
    return do_wait((int)arg[0], (int *)arg[1]);
}

static int
sys_exec(uint64_t arg[])
{
    return do_execve((const char *)arg[0], (size_t)arg[1],
                     (unsigned char *)arg[2], (size_t)arg[3]);
}

static int
sys_yield(uint64_t arg[])
{
    return do_yield();
}

static int
sys_kill(uint64_t arg[])
{
    return do_kill((int)arg[0]);
}

static int
sys_getpid(uint64_t arg[])
{
    return current->pid;
}

static int
sys_putc(uint64_t arg[])
{
    cputchar((int)arg[0]);
    return 0;
}

static int
sys_pgdir(uint64_t arg[])
{
    return 0;
}

void
syscall(void)
{
    struct trapframe *tf = current->tf;
    uint64_t num = tf->gpr.a0;
    if (num < NUM_SYSCALLS && syscalls[num] != NULL)
    {
        tf->gpr.a0 = syscalls[num]((uint64_t *)&(tf->gpr.a1));
    }
    else
    {
        tf->gpr.a0 = -E_INVAL;
    }
}


