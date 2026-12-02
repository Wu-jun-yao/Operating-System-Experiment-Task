#include <stdio.h>
#include <ulib.h>

int cow_global = 100;

int main(void)
{
    int pid = fork();
    if (pid == 0)
    {
        cow_global = 200;
        cprintf("child cow_global=%d\n", cow_global);
        exit(0);
    }
    waitpid(pid, NULL);
    cprintf("parent cow_global=%d\n", cow_global);
    cprintf(cow_global == 100 ? "cow pass.\n" : "cow fail.\n");
    return 0;
}
