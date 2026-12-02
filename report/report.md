# 实验报告

## 实验基本信息

| 项目 | 内容 |
|------|------|
| **实验名称** | Lab 5: 用户进程 |
| **小组成员** | 2513871-吴君瑶、2514108-闫子浚、2513273-陈睿鹏 |
| **完成日期** | 2026-12-02 |

### 小组分工

| 成员 | 负责的练习/模块 |
|------|----------------|
| 2513871-吴君瑶 | 系统调用、第一个用户进程、COW、报告统稿 |
| 2514108-闫子浚 | 进程复制（fork/copy_mm/dup_mmap/copy_range）、扩展分析 |
| 2513273-陈睿鹏 | 进程退出/让出/终止、GDB 分支任务、测试与截图 |

## 一、实验目的

1. 理解用户态通过 `ecall` 进入内核、再由 `sret` 返回的完整闭环；
2. 理解 ELF 用户程序的加载、页表建立和用户栈配置；
3. 掌握 `fork` 复制地址空间、`wait` 回收子进程、`exit` 释放资源的机制；
4. 实现并验证 Copy-on-Write；
5. 使用 GDB 观察用户 `ecall` 的现场。

## 二、实验环境

| 项目 | 内容 |
|------|------|
| 主机环境 | Windows 11 + WSL2 Ubuntu |
| 交叉编译器 | riscv64-unknown-elf-gcc 10.2.0 |
| 调试器 | riscv64-unknown-elf-gdb 10.1.0 |
| 模拟器 | QEMU 4.1.1 |

## 三、整体逻辑线

```
kern_init → pmm_init → idt_init → vmm_init → proc_init
  → idleproc → initproc → user_main
  → kernel_execve → do_execve → load_icode
  → sret 进入用户态
用户程序 → ecall → __alltraps → trap → exception_handler
  → syscall → sys_* → do_* → 返回用户态
fork → copy_mm → dup_mmap → copy_range(COW 共享只读)
写缺页 → do_pgfault → 复制页/恢复写权限
```

## 四、实验内容

### 1. 系统调用

- `exception_handler` 识别 `CAUSE_USER_ECALL`，`epc += 4` 后调用 `syscall()`；
- `syscall()` 从 `current->tf` 取 `a0` 作为系统调用号，`a1~a5` 作为参数；
- 各 `sys_*` 调用 `do_exit/do_fork/do_wait/do_execve/do_yield/do_kill` 等内核入口；
- 返回值写回 `tf->gpr.a0`。

### 2. 第一个用户进程

- `proc_init` 创建 idleproc（pid 0、bootstack、need_resched=1）；
- `kernel_thread(init_main)` 创建 initproc（pid 1）；
- `init_main` 创建 `user_main`，并 `do_wait(0,NULL)` 等待用户进程；
- `user_main` 通过 `KERNEL_EXECVE2(TEST, TESTSTART, TESTSIZE)` 选择用户程序；
- `kernel_execve` 调用 `do_execve` 后，把 `sp` 设为当前 trapframe 并跳 `__trapret`，由 `sret` 进入 U 态；
- `load_icode` 解析 ELF，`mm_map` 建立 VMA，按页复制段内容，映射用户栈，设置 `epc=e_entry`、`sp=USTACKTOP`、`SPP=0`。

关键修复：用户程序入口 `0x800020` 非页对齐，复制段内容时必须加 `PGOFF(to)`；`p_filesz==0` 的 BSS LOAD 段也必须映射并清零。

### 3. 复制用户进程

- `do_fork`：alloc_proc → setup_kstack → copy_mm → copy_thread → get_pid/hash/set_links → wakeup；
- `copy_mm`：`CLONE_VM` 共享 mm，否则 `mm_create/setup_pgdir/dup_mmap`；
- `copy_thread`：复制 trapframe；用户 fork 保留子进程用户 sp，`a0=0`；内核线程 sp=tf；
- `dup_mmap`：按 VMA 调用 `copy_range`。

### 4. 进程退出/让出/终止

- `do_exit`：释放 mm（引用计数为 0 时 exit_mmap/put_pgdir/mm_destroy），置 ZOMBIE，唤醒父进程，把子进程托管给 initproc，最后 schedule；
- `do_yield`：`need_resched=1`；
- `do_kill`：置 `PF_EXITING`，用户态下一次 Trap 后由 `trap()` 调用 `do_exit(-E_KILLED)`。

### 5. COW（扩展）

- fork 时 `copy_range(..., share=true)`：父子 PTE 指向同一物理页，去掉 `PTE_W`，引用计数增加；
- 写只读页触发 `CAUSE_STORE_PAGE_FAULT`；
- `do_pgfault`：
  - 引用计数 == 1：直接恢复 `PTE_W`；
  - 引用计数 > 1：分配新页、复制内容、父/子各自映射可写页，旧页引用计数减一。

COW 测试：

```
child cow_global=200
parent cow_global=100
cow pass.
```

### 6. 分支任务：GDB 调试 ecall

```
Breakpoint 1, syscall () at kern/syscall/syscall.c:96
$1 = 0x8        cause = CAUSE_USER_ECALL
$2 = 0x800108   epc = ecall 指令地址
$3 = 0x1e       a0 = 30 = SYS_putc
```

调用栈：`syscall → exception_handler → trap_dispatch → trap → __alltraps`。

调试使用：

```gdb
set remotetimeout unlimited
target remote localhost:1234
break syscall
continue
print/x current->tf->cause
print/x current->tf->epc
```

## 五、测试与验证

![make grade 130/130](images/01_make_grade.png)

```
Total Score: 130/130
```

通过项包括：PMM、Process Create、Syscall、Process Control、badsegment、divzero、softint、faultread、faultreadkernel、hello、testbss、pgdir、yield、badarg、exit、spin、forktest。

![COW 测试](images/02_cow_test.png)

```
child cow_global=200
parent cow_global=100
cow pass.
```

![GDB 调试 ecall](images/03_gdb_ecall.png)

GDB 命中 `syscall`：`cause=0x8`、`epc=0x8000a6`、`a0=0x2`（SYS_fork），调用栈为 `syscall → exception_handler → trap_dispatch → trap → __alltraps`。

## 六、实验总结

1. 用户态与内核态的边界由 `ecall/sret`、trapframe 和 `sscratch` 共同维护；
2. `fork` 必须同时复制地址空间和执行现场，子进程返回 0，父进程返回 pid；
3. `load_icode` 的页内偏移和 BSS 段是最容易出错的细节；
4. COW 的核心是“只读共享 + 写缺页复制”，引用计数决定是否需要复制；
5. 时钟中断设置 `need_resched` 才能让用户死循环被抢占，kill 才能生效。
