# lab5 提示词汇总

## 系统调用模块

````markdown
[PROMPT]
实现 exception_handler 的 CAUSE_USER_ECALL 分支、syscall() 与 sys_*。
[RELY]
current->tf、a0=系统调用号、a1~a5=参数、do_* 接口。
[GUARANTEE]
syscall(); sys_exit/fork/wait/exec/yield/kill/getpid/putc/pgdir。
[SPECIFICATION]
ecall 时 epc+=4；按编号查表；参数从 tf 取；返回值写回 a0；非法编号返回 -E_INVAL。
````

## 第一个用户进程

````markdown
[PROMPT]
实现 init_main、user_main、kernel_execve、do_execve、load_icode。
[RELY]
ELF 头、mm_map、pgdir_alloc_page、USTACKTOP、trapframe。
[GUARANTEE]
上述函数。
[SPECIFICATION]
解析 ELF；按 PGOFF 复制段；映射 p_memsz（含 BSS）并清零；建立用户栈；
设置 epc=e_entry、sp=USTACKTOP、SPP=0；do_execve 回收旧 mm；kernel_execve 跳 __trapret。
````

## 进程复制

````markdown
[PROMPT]
实现 do_fork、copy_mm、copy_thread、dup_mmap、copy_range。
[RELY]
mm_struct、vma_struct、page_insert、page_ref。
[GUARANTEE]
上述函数。
[SPECIFICATION]
fork 复制地址空间；用户子进程保留用户 sp 且 a0=0；内核线程 sp=tf；COW 共享时清 PTE_W。
````

## 进程控制

````markdown
[PROMPT]
实现 do_exit、do_yield、do_kill、do_wait。
[RELY]
PF_EXITING、PROC_ZOMBIE、WT_CHILD、schedule。
[GUARANTEE]
上述函数。
[SPECIFICATION]
exit 回收 mm、置僵尸、唤醒父进程、托管子进程；yield 置 need_resched；kill 置 PF_EXITING；wait 回收僵尸并返回退出码。
````

## COW

````markdown
[PROMPT]
实现写时复制。
[RELY]
copy_range(share)、do_pgfault、PTE_W、page_ref。
[GUARANTEE]
do_pgfault、copy_range 共享路径。
[SPECIFICATION]
fork 共享只读页；写缺页时引用计数>1 复制新页，==1 恢复写权限；更新 TLB。
````

## GDB 分支任务

````markdown
[PROMPT]
用 GDB 观察用户 ecall 进入 syscall 的现场。
[RELY]
riscv64-unknown-elf-gdb、bin/kernel、make debug。
[GUARANTEE]
断点 syscall，读取 cause/epc/a0 和调用栈。
[SPECIFICATION]
set remotetimeout unlimited；target remote :1234；break syscall；continue；
cause=0x8 表示 USER_ECALL，a0 为系统调用号。
````
