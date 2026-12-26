# 实验报告

## 实验基本信息

| 项目 | 内容 |
|------|------|
| **实验名称** | Lab 6: 进程调度 |
| **小组成员** | 2513871-吴君瑶、2514108-闫子浚、2513273-陈睿鹏 |
| **完成日期** | 2026-12-23 |

### 小组分工

| 成员 | 负责的练习/模块 |
|------|----------------|
| 2513871-吴君瑶 | lab2～lab5 必要代码回填；功能模块一任务一、任务二；RR、Stride 实现与调度框架统稿 |
| 2514108-闫子浚 | FIFO、SJF、优先级 RR、HRRN 四种扩展调度器；schedbench 任务设计和定量对比 |
| 2513273-陈睿鹏 | 简化 CFS；七种调度器编译运行、make grade 回归、日志与截图整理 |

实验报告由全组共同完成：吴君瑶负责框架、RR、Stride 和整体统稿；闫子浚负责 Challenge 1 的算法与测试分析；陈睿鹏负责 CFS、回归验证和截图；最后由三人共同校对。

---

## 一、实验目的

1. 理解进程状态、时间片、时钟中断与 `schedule()` 之间的关系；
2. 掌握用 `struct sched_class` 函数指针表组织调度器的方法；
3. 实现 Round-Robin，比较 lab5 在进程链表中顺序查找的方式与 lab6 的调度类接口。
4. 使用斜堆实现 Stride Scheduling，理解权重、pass、stride 与溢出比较；
5. 在统一框架下扩展 FIFO、SJF、优先级 RR、HRRN 和简化 CFS；
6. 通过真实 ucore 基准和 `make grade` 验证算法行为。

---

## 二、实验环境

| 项目 | 内容 |
|------|------|
| 主机环境 | Windows 11 + WSL2 Ubuntu |
| 交叉编译器 | `riscv64-unknown-elf-gcc` 10.2.0 |
| 模拟器 | QEMU 4.1.1（带 debug_info） |
| 构建工具 | GNU Make、`riscv64-unknown-elf-ld/objcopy/objdump` |
| 提交包目录 | 在 `code/` 下构建，`report/` 保存报告和提示词 |
| 评分与运行 | `make grade` 运行评分脚本，`make qemu` 单独启动模拟器 |

| 成员 | AI 编程工具 | 底层模型 | 备注 |
|------|------------|---------|------|
| 2513871-吴君瑶 | Codex、Claude Code | Codex、DeepSeek API | 使用 cc-switch 管理 API 配置 |
| 2514108-闫子浚 | Claude Code | Claude Code | |
| 2513273-陈睿鹏 | Claude Code | Claude Code | |

---

## 三、实验整体逻辑分析

### 3.1 本章节的逻辑主线

lab5 已经能让多个用户进程通过 `fork/exec/wait/exit` 运行，但它的调度逻辑直接写在 `kern/schedule/sched.c` 中，本质上是从全局进程链表查找下一个 `PROC_RUNNABLE` 进程。lab6 把“什么时候调度”和“选哪个进程运行”拆开：

```
时钟中断 / yield / wait / exit
             ↓
     need_resched 或主动调用 schedule()
             ↓
     通用调度框架 sched.c
       enqueue → pick_next → dequeue
             ↓
 struct sched_class 的函数指针
             ↓
 RR / Stride / FIFO / SJF / PriorityRR / HRRN / CFS
```

`sched.c` 持有运行队列 `rq` 和调度类指针 `sched_class`。框架决定何时调用调度接口，具体调度器决定采用哪种数据结构、如何分配时间片以及下一次运行谁。只切换已有调度策略时，时钟中断和 `schedule()` 的调用顺序保持一致。

### 3.2 功能的逐步实现

1. 先回填 lab2～lab5 的物理内存、页表、进程、系统调用和 trapframe 代码，否则 lab6 无法启动用户程序；
2. 在 `alloc_proc()` 中初始化 lab6 新增的调度字段，使进程入队前 `rq/run_link/time_slice/lab6_run_pool/lab6_stride/lab6_priority` 都有确定值；
3. 在时钟中断中调用 `sched_class_proc_tick(current)`，由当前调度类决定是否消耗完时间片并设置 `need_resched`；
4. 实现 RR，先用最简单链表策略验证调度框架的 `init/enqueue/dequeue/pick_next/proc_tick` 五个接口；
5. 实现 Stride，通过斜堆选择累计值最小的进程。每次选中后的增量与权重近似成反比。
6. 在框架下继续实现 FIFO、SJF、优先级 RR、HRRN，并加入 CFS，最后做七种算法的统一基准和回归。

---

## 四、实验内容与实现

[提示词与规格原文](prompt.md)与本报告一同提交。第 0～3 节对应回填和调度框架，第 4、5 节对应 RR 和 Stride，第 6、7 节对应两项扩展，第 8 节记录回归要求。各节先写任务目标，再列出可用接口、交付函数和可检查的状态约束。下文区分初版要求、代码检查与实际运行结果。

### 4.1 前序代码回填与 lab6 初始化

**负责人：2513871-吴君瑶**

lab6 骨架把前序实验实现留成“lab2/lab3/lab4/lab5 请补充”的注释，只保留函数外壳。本次回填了：

- 物理内存：`default_init/init_memmap/alloc_pages/free_pages`、`default_pmm_manager`、`page_init()`；
- 页表与 COW：`page_insert()`、`page_remove()`、`copy_range()`、`dup_mmap()`、`do_pgfault()`、`pgfault_num`；
- 进程：`alloc_proc()`、`proc_init()`、`kernel_thread()`、`do_fork()`、`copy_mm()`、`copy_thread()`、`do_wait()`、`do_exit()`、`do_yield()`、`do_kill()`、`load_icode()`、`do_execve()`、`kernel_execve()`；
- 上下文与陷入：`switch_to`、`__alltraps`、`RESTORE_ALL`、`exception_handler()`；
- 系统调用：`syscall()` 及 `sys_exit/fork/wait/exec/yield/kill/getpid/putc/pgdir`。

这里不是把 lab5 目录整体覆盖过来，而是逐项填到 lab6 的新结构里。例如 lab5 的 `struct proc_struct` 没有 `rq/run_link/time_slice/lab6_run_pool/lab6_stride/lab6_priority`，`wakeup_proc()` 也不会把新进程加入运行队列；这些差异必须保留 lab6 版本。

### 4.2 功能模块一·任务一：更新 `alloc_proc()`

**负责人：2513871-吴君瑶**

需要实现：

```c
static struct proc_struct *alloc_proc(void);
```

在保留 lab4/lab5 原有 PCB 字段初始化后，新增：

```c
proc->rq = NULL;
list_init(&(proc->run_link));
proc->time_slice = 0;
skew_heap_init(&(proc->lab6_run_pool));
proc->lab6_stride = 0;
proc->lab6_priority = 1;
```

`rq=NULL` 表示进程尚未进入任何运行队列；`list_init` 保证链表节点自环；`skew_heap_init` 把三个斜堆指针清空；`time_slice=0` 让第一次入队时由调度类赋予完整时间片；`lab6_stride=0` 是新进程起始虚拟时间；优先级默认 1，syscall 设置 0 时也统一按 1 处理，避免除以 0。

**设计依据**　见 [prompt.md](prompt.md) 第 1 节。初始化只能建立独立、合法的节点。新进程何时进入就绪队列由后续的 `wakeup_proc()` 决定。

第一次整合时，旧代码只初始化到 `cptr/optr/yptr`，新进程第一次调用 `skew_heap_insert` 或链表操作就会使用未初始化指针。补齐这 6 项后，RR 和 Stride 的单元测试均通过。

### 4.3 功能模块一·任务二：更新时钟中断

**负责人：2513871-吴君瑶**

`interrupt_handler()` 从 lab5 的“时钟中断直接把 `current->need_resched` 置 1”改成“把节拍交给当前调度类”：

```c
case IRQ_S_TIMER:
    clock_set_next_event();
    ticks++;
    if (current != NULL)
        sched_class_proc_tick(current);
    ...
    break;
```

`sched_class_proc_tick()` 对 idleproc 直接置 `need_resched=1`，对其他进程调用 `sched_class->proc_tick(rq, proc)`。RR/Stride 的 `proc_tick` 把正数 `time_slice` 减一，减到 0 才置 `need_resched=1`；因此 trap 返回用户态前检查 `need_resched` 并调用 `schedule()`，完成被动抢占。时钟事件始终重新设置，否则下一次时钟中断不会到来。

**设计依据**　见 [prompt.md](prompt.md) 第 2 节。检查时要同时满足时钟持续触发、启动阶段不解引用空指针、策略代码留在调度类中三个条件。

**遇到的问题：** 初版在每 100 ticks 调用一次骨架中的 `print_ticks()` 时，`priority` 程序需要约 2000 ms，第一个 100 ticks（约 1 秒）就会输出 `End of Test`，`make grade` 因缺少 `all user-mode processes have quit.` 只得 30/60。在指定的时钟中断填写区将调用条件改为 `ticks >= 3 * TICK_NUM`，保留原有 `print_ticks()` 后，正常程序完成，grade 变为 60/60。正常非 grade 构建不打印周期 tick，避免用户字符输出被内核对齐打断。

### 4.4 功能模块一·任务三：理解调度器框架

**负责人：2513871-吴君瑶**

#### （1）`struct sched_class` 各函数指针

| 成员 | 调用或读取时机 | 作用 |
|------|----------|------|
| `name` | 启动打印、测试断言 | 标识当前算法 |
| `init(rq)` | `sched_init()` | 初始化运行队列和内部计数器 |
| `enqueue(rq, proc)` | `wakeup_proc()`、当前进程仍可运行时 `schedule()` | 把 runnable 进程放入队列并初始化时间片/堆键 |
| `dequeue(rq, proc)` | `pick_next` 选到进程后 | 移除已选节点，并同步 `rq`、`proc_num`。正在运行的进程已离队，阻塞时无需再次移除 |
| `pick_next(rq)` | `schedule()` | 按策略选下一个进程，空队列返回 NULL |
| `proc_tick(rq, proc)` | 当前进程存在且不是空闲进程时，每个时钟节拍调用 | 依据策略计时，必要时置 `need_resched` |
| `update(rq, proc)` | 扩展预留，仅在显式调用队列更新接口时生效 | 允许按需重排。原版设置当前进程权重的函数不调用此接口 |

使用函数指针相当于在 C 中模拟“接口 + 实现”。`schedule()` 不需要知道队列是链表还是斜堆，也不需要写 `if (policy == RR) ...`；新增算法只要提供同一组函数即可。

#### （2）`run_queue` 的差异

lab5 只有全局进程链表和简单运行状态；lab6 的 `run_queue` 为：

```c
struct run_queue {
    list_entry_t run_list;
    unsigned int proc_num;
    int max_time_slice;
    skew_heap_entry_t *lab6_run_pool;
};
```

`run_list` 适合 RR/FIFO/SJF/HRRN 按到达顺序或扫描选择；`lab6_run_pool` 适合 Stride/CFS 每次取最小 stride/vruntime。两种容器同时保留是为了让同一个框架承载不同复杂度的策略；具体调度器只使用其中需要的一种，`proc_num` 统一记录运行队列长度。

#### （3）`sched_init`、`wakeup_proc`、`schedule` 的变化

- `sched_init()`：初始化 timer_list，选择 `sched_class`，令 `rq=&__rq`，设置 `max_time_slice`，调用 `sched_class->init(rq)`；
- `wakeup_proc()`：除将进程改为 `PROC_RUNNABLE`、清 `wait_state` 外，如果 `proc != current`，调用 `sched_class_enqueue(proc)`，保证被唤醒进程真正进入运行队列；
- `schedule()`：清 `current->need_resched`；若当前进程仍 runnable 则先入队；调用 `pick_next`，若选中则从队列 dequeue；空队列选 idleproc；必要时 `proc_run(next)` 切换上下文。

#### （4）启动到绑定调度类

`kern_init()` 先后完成 `cons_init → dtb_init → pmm_init → pic_init → idt_init → vmm_init → sched_init → proc_init → clock_init → intr_enable`，最后进入 `cpu_idle()`。编译时设 `LAB6_SCHED=1`，`sched_init()` 就将 `sched_class` 指向 RR 的 `default_sched_class`。提交版默认值为 4，直接指向 `stride_sched_class`。两种情况下都通过 `sched_class->init(rq)` 初始化队列。随后 `proc_init()` 创建空闲进程和 init 线程，只有后者通过唤醒路径进入就绪队列。

#### （5）一次时钟中断到进程切换的流程

下图按 `trap.c`、`sched.c` 和 `proc.c` 的实际分支绘制。时钟中断可以发生在内核态或用户态，两条路径检查调度请求的位置不同。

```mermaid
flowchart TD
    A["时钟中断 → trap → trap_dispatch → interrupt_handler"] --> B["重设时钟，ticks 加 1"]
    B --> C{"current 存在？"}
    C -->|否| END1["返回被打断的代码"]
    C -->|是| D{"sched_class_proc_tick：空闲进程？"}
    D -->|是| E["设置 need_resched"]
    D -->|否| F["调用调度类 proc_tick，按策略更新计时与调度标记"]
    E --> G{"陷入前是用户态？"}
    F --> G
    G -->|否| H["返回内核，空闲循环另行检查 need_resched"]
    H -->|空闲循环收到请求| S
    G -->|是| J{"PF_EXITING 已设置？"}
    J -->|是| K["do_exit 清理进程并请求调度"]
    K --> S
    J -->|否| L{"need_resched 已设置？"}
    L -->|否| Z["恢复用户现场并执行 sret"]
    L -->|是| S["schedule：保存并关闭中断，清空当前调度请求"]
    S --> M{"当前进程可运行且不是 idleproc？"}
    M -->|是| N["enqueue 当前进程"]
    M -->|否| O["pick_next 选择下一进程"]
    N --> O
    O --> P{"选到进程？"}
    P -->|是| Q["dequeue 移除选中节点"]
    P -->|否| R["next 取 idleproc"]
    Q --> T["next 的 runs 加 1"]
    R --> T
    T --> U{"next 与 current 不同？"}
    U -->|否| V["恢复中断状态，返回调用处"]
    U -->|是| W["proc_run：切换地址空间和内核上下文"]
    W -->|原进程日后再次运行时| V
    V -->|用户态返回路径| Z
```

`need_resched` 记录尚未处理的调度请求。时间片耗尽或 `do_yield()` 都能设置它。`do_kill()` 给目标进程设置 `PF_EXITING`，若其等待可中断，还会将其唤醒。用户态陷入的返回路径先处理退出标志，再检查调度请求。进程阻塞或退出时也能直接调用 `schedule()`。

运行队列为空时，调度器选择 `idleproc`。如果队列里只有刚刚重新入队的当前进程，调度器选中它后仍会更新 `runs`，但跳过 `proc_run()`。因此调度次数可以多于真正的上下文切换次数。

#### （6）切换算法需要改什么

1. 在独立文件实现五个（或六个）函数；
2. 定义 `struct sched_class xxx_sched_class`；
3. 在 `default_sched.h` 声明；
4. 在 `sched_init()` 修改 `sched_class` 指向，或通过本题的 `LAB6_SCHED` 编译宏选择。

切换已有调度类只需改变编译选项。若新增策略需要用户程序传递额外参数，还要单独设计参数接口。

### 4.5 功能模块二：Round-Robin

**负责人：2513871-吴君瑶**

#### 实现

`RR_init` 建立空链表，将 `proc_num` 置零，清空斜堆指针并设置最大时间片。入队时，`RR_enqueue` 忽略已在本队列中的节点，保留合法的剩余时间片，将非正或超过上限的时间片重置为上限。`list_add_before` 在链表哨兵前插入节点，完成尾插，同时记录所属队列并增加计数。

出队时，`RR_dequeue` 只处理属于本队列的进程，使用 `list_del_init` 摘下节点并恢复自环，随后清空队列指针、减少计数。`RR_pick_next` 用 `list_next` 取队首，空队列返回 `NULL`。每个时钟节拍由 `RR_proc_tick` 扣减正数时间片，归零时请求调度。空闲进程由框架过滤，不会进入 RR 队列。

**完整提示词与验收依据**　见 [prompt.md](prompt.md) 第 4 节。原规格覆盖队列一致性、空闲进程和时间片耗尽。复查时补充了超长时间片这一输入边界，以免异常值让一个进程连续运行过久。

#### lab5 与 lab6 必须修改的函数

最典型的是 `schedule()`。lab5 的 `schedule()` 从全局 `proc_list` 中逐个查找下一个 runnable 进程，选择顺序受进程在全局链表中位置的影响；lab6 的 `schedule()` 改为调用 `sched_class_enqueue/pick_next/dequeue`。如果保留 lab5 写法，新的 RR/Stride 类完全不会被使用，`max_time_slice`、`run_link`、`lab6_run_pool` 也失去意义。另一个变化是 `wakeup_proc()`：lab6 会把被唤醒且不是 current 的进程立即 enqueue，否则它会一直“runnable 但不在运行队列中”，永远选不到。

#### 测试现象与分析

官方 `make grade` 中的 RR 单元测试在独立 `run_queue` 上验证了 init、enqueue、pick_next、tick、dequeue，输出：

```
[Test RR Scheduler] PASS
```

初版 QEMU 对照测试中，RR 下 `priority.c` 的五个子进程累计工作量约为 528000～612000，`sched result: 1 1 1 1 1`。即便设置了不同的权重，各任务仍获得近似相等的执行机会。整数输出会隐藏小幅差异，比较时也要查看原始 `acc`。

RR 的优点是实现简单、等待时间可预测、不会饿死；缺点是忽略优先级，且时间片大小敏感。时间片过大时退化为 FIFO，交互响应变差；时间片过小时上下文切换开销增大，但抢占更及时。若要支持优先级 RR，提示词应增加“每次选择最高优先级，较高优先级内部轮转，时间片可随权重调整”；当前实现是单核全局 rq，不支持多核，若要多核需为每 CPU 配置独立 rq、CPU affinity、负载均衡和锁。

### 4.6 功能模块三：Stride Scheduling

**负责人：2513871-吴君瑶**

#### 实现与斜堆

`stride_enqueue` 用 `skew_heap_insert` 按累计值 `lab6_stride` 插入进程。`stride_pick_next` 取堆顶并给它加上此次步长，框架紧接着调用 `stride_dequeue` 移除该节点，再由 `skew_heap_init` 清空节点链接。运行期间由 `proc_tick` 处理时间片。斜堆取最小值只需查看根节点，插入和删除根的摊还代价为 O(log n)。

**完整提示词与验收依据**　见 [prompt.md](prompt.md) 第 5 节。我们把初始规格逐条对照生成的代码，再针对整数运算补充边界检查。

| 规格 | 代码检查 | 结论与限制 |
|---|---|---|
| 从最小累计值开始调度 | 斜堆比较器先比较累计值，再用 PID 打破平局 | 空堆返回 `NULL`，由框架选择空闲进程 |
| 保持队列状态一致 | 入队记录 `proc->rq` 并增加 `proc_num`，出队清空所属队列和节点并减少计数 | 重复入队不重复计数 |
| 用权重计算步长 | 权重 0 按 1 处理，`pass = max(1, BIG_STRIDE / weight)` | 初版在权重大于 `0x7fffffff` 时商为零。修订后累计值仍前进，但极大权重之间可能无法区分 |
| 处理无符号回绕 | 对无符号差值转为 `int32_t` 后判断符号 | 正确性依赖下文的半范围条件 |
| 接入框架 | `stride_sched_class` 绑定五个标准回调，时间片耗尽时设置调度标志 | 默认选择 Stride，超出上限的时间片在入队时修正 |

上表说明代码如何满足约束。评分脚本覆盖常规接口，不能仅凭满分推断所有边界输入都已运行验证。

#### 溢出处理

先假设就绪进程集合固定、所有进程持续竞争 CPU、初始累计值相同，且没有额外重置。先在不回绕的整数上分析。令当前最小值为 `m`，最大步长为 `P`。初始差值为零。若所有值都在区间 `[m, m+P]` 中，一次调度只把最小值增加一个不超过 `P` 的步长，更新后的所有值仍在该区间内。因此任意两个累计值之差的绝对值始终不超过 `P`。

本实现取 `BIG_STRIDE = 0x7fffffffU`，故 `P < 2^31`。在当前 RISC-V 工具链上，先做 32 位无符号减法，再将差值解释为有符号数，便可在回绕后判断先后。例如 `0x00000002 - 0xfffffffe` 的无符号结果为 4，对应前者在回绕后领先 4。

新进程从零开始或长期睡眠后携旧值重新入队，都可能打破上述条件。要推广到这两种情形，需要维护可比较的虚拟时间基准，在入队时重新对齐。保留原有的 `lab6_set_priority()` 后，修改权重只影响后续步长，不清零历史累计值。当前证明只适用于满足半范围约束的情形。

#### 为什么 CPU 时间与优先级成正比

设进程 i 被选中 `N_i` 次，固定步长为 `p_i`。在上述假设下，任意两个进程的 `N_i × p_i` 与 `N_j × p_j` 相差最多一个最大步长。随着调度次数增长，这个有界误差占累计值的比例趋近零，因此长期选择次数之比趋近 `p_j / p_i`。当权重适中、整除误差较小时，`p_i ≈ BIG_STRIDE / weight_i`，所以选择次数之比接近权重之比。若每次都用完等长时间片，累计 CPU 时间也近似按权重分配。频繁阻塞、主动让出或步长取整到 1 时，需要分别考察实际 CPU 用量。

#### 运行结果

初版 QEMU 记录中，RR 下 `priority.c` 输出 `1 1 1 1 1`，Stride 下输出 `1 2 3 3 4`。程序用第一个进程的 `acc` 作基准，将各进程的累计工作量比值取整。这个结果反映了有限时间内的分配趋势，精确比例还会受到启动顺序、计时粒度和整数舍入的影响。

### 4.7 扩展练习 Challenge 1：其他基本调度算法

**负责人：2514108-闫子浚**

在 `kern/schedule/challenge_sched.c` 中实现四种调度器，并把它们都接到 `struct sched_class`：

1. **FIFO**：非抢占，队尾入队、队首运行，时间片视为无穷大，只有阻塞、yield、exit 才切换；
2. **SJF**：把 `lab6_priority` 解释为预计运行时间，入队时按从小到大维护有序链表，时间片无穷大；
3. **优先级 RR**：每次扫描链表选最高 priority，同优先级按链表顺序轮转，时间片随 priority 增大；
4. **HRRN**：非抢占，按时钟节拍计算进程从入队到本次选择的等待时长，比较响应比 `(wait + burst) / burst`，选择响应比最大的进程。

初版 HRRN 每轮选择只将等待计数加一，不能区分等待长任务和短任务的差别。修订版用 `lab6_stride` 保存入队时的 `ticks` 低 32 位，选取进程时用无符号减法得到等待节拍数。等待时长小于 2^32 个节拍时，跨越一次计数器回绕也能计算。预计服务时间同样用节拍表示。比较两个响应比时消去公共项 1，使用 64 位整数计算 `waitA × burstB` 和 `waitB × burstA`，相等时保留先入队的进程。SJF 和 HRRN 都需要预计服务时间，本实验复用 `lab6_priority` 传递估计值，父进程在 `fork` 前调用 `lab6_set_next_priority`。详见 [prompt.md](prompt.md) 第 6 节及修订说明。

#### 定量基准

在同一台主机上串行启动 QEMU。每个场景分别运行七种策略，每种策略独立启动三次，每次四个 CPU 密集型任务。任务编号按创建顺序从 0 到 3。每单位工作量执行 800 万次整数迭代。

| 场景 | 权重（任务 0 至 3） | 工作量（任务 0 至 3） | 检验内容 |
|---|---|---|---|
| A | 1、1、1、1 | 6、8、2、4 | 同级轮转和短任务响应 |
| B | 6、8、2、4 | 5、5、5、5 | 固定工作量，观察权重作用 |
| C | 2、8、2、8 | 8、2、6、4 | 先创建任务 0 和 1，父进程回收任务 1 后才创建 2 和 3 |

SJF 和 HRRN 将预计服务节拍作为调度参数，其他策略收到表中权重。场景 C 按事件释放任务，后两项实际到达时间随策略变化。因此场景 C 适合分析批次内行为，不能直接视作固定到达时刻的对照实验。

- 在 fork 前记录到达时刻，到子进程进入工作函数的间隔为响应时间。周转时间从到达到计算结束，不包括之后的日志和回收。
- 内核时间分辨率为 10 ms。每轮先单独运行 8 单位工作量，得到校准时间 T。预计服务时间为 T × 工作量 / 8，四舍五入到毫秒。SJF 和 HRRN 再将它换算为至少 1 个 tick。
- 估算等待时间取响应时间与“周转时间减预计服务时间”中的较大值。校准速度变化、调度开销和计时粒度都会带来偏差。此值没有逐次统计实际驻留就绪队列的时长。
- 下表时间单位均为 ms，每格为三轮共 12 个任务的算术均值。顺序仅展示第一轮。详见[原始数据](results/metrics.csv)。

![场景 A 平均响应与周转时间](images/comparison.svg)

#### 场景 A　同权重，工作量不同

| 调度器 | 平均响应 | 平均周转 | 平均等待（估算） | 首轮完成顺序 |
|---|---:|---:|---:|---|
| RR | 75.0 | 498.3 | 341.8 | 2 → 3 → 0 → 1 |
| FIFO | 300.0 | 456.7 | 300.8 | 0 → 1 → 2 → 3 |
| SJF | 176.7 | 335.8 | 179.9 | 2 → 3 → 0 → 1 |
| Stride | 75.0 | 497.5 | 339.0 | 2 → 3 → 0 → 1 |
| 优先级 RR | 75.0 | 509.2 | 348.7 | 2 → 3 → 0 → 1 |
| HRRN | 217.5 | 373.3 | 218.5 | 0 → 2 → 3 → 1 |
| 简化 CFS | 75.0 | 502.5 | 344.0 | 2 → 3 → 0 → 1 |

#### 场景 B　同工作量，权重不同

| 调度器 | 平均响应 | 平均周转 | 平均等待（估算） | 首轮完成顺序 |
|---|---:|---:|---:|---|
| RR | 75.0 | 635.0 | 474.3 | 0 → 1 → 2 → 3 |
| FIFO | 259.2 | 417.5 | 260.8 | 0 → 1 → 2 → 3 |
| SJF | 251.7 | 408.3 | 255.0 | 0 → 1 → 2 → 3 |
| Stride | 75.0 | 561.7 | 401.0 | 1 → 0 → 3 → 2 |
| 优先级 RR | 252.5 | 409.2 | 254.3 | 1 → 0 → 3 → 2 |
| HRRN | 254.2 | 411.7 | 256.7 | 0 → 1 → 2 → 3 |
| 简化 CFS | 75.0 | 537.5 | 372.8 | 1 → 0 → 3 → 2 |

#### 场景 C　分批到达，权重与长度交叉

| 调度器 | 平均响应 | 平均周转 | 平均等待（估算） | 首轮完成顺序 |
|---|---:|---:|---:|---|
| RR | 50.0 | 380.0 | 221.5 | 1 → 0 → 3 → 2 |
| FIFO | 117.5 | 276.7 | 119.5 | 0 → 1 → 2 → 3 |
| SJF | 136.7 | 296.7 | 140.6 | 1 → 3 → 2 → 0 |
| Stride | 25.0 | 359.2 | 202.4 | 1 → 3 → 2 → 0 |
| 优先级 RR | 53.3 | 211.7 | 54.3 | 1 → 0 → 3 → 2 |
| HRRN | 115.8 | 271.7 | 115.8 | 0 → 1 → 2 → 3 |
| 简化 CFS | 25.0 | 355.8 | 200.9 | 1 → 3 → 2 → 0 |

#### 结果解读与适用场景

场景 A 中，RR 的平均响应时间为 75.0 ms，FIFO 为 300.0 ms。RR 每 5 个 tick 提供一次轮换机会，适合需要尽早响应的交互任务。FIFO 适合长度接近的批处理，长任务排在前面时，后续短任务需要等待。SJF 的平均周转时间为 335.8 ms，适合能估算运行时间的批处理，持续进入的短任务可能延迟长任务。

HRRN 在等待时间相同时按队列顺序打破平局，之后比较等待时间与预计服务时间的比值。场景 A 首轮先执行任务 0，再选较短的任务 2。该策略适用于有服务时间估计、希望兼顾长任务等待的批处理。

场景 B 中，优先级 RR 先运行高权重任务。场景 A 的权重相同，优先级 RR 的平均响应为 75.0 ms，可与普通 RR 对照。静态优先级适合有明确服务等级的任务，连续高优先级负载仍可能造成饥饿。有限的四个任务不能证明无饥饿。

Stride 和简化 CFS 适合多个持续运行的任务按权重分享 CPU。场景 B 可观察相同工作量的完成先后，具体份额还要结合第 5.2 节固定时长测试判断。场景 C 中，任务 2、3 的响应与周转从各自到达时刻开始计算，避免把尚未创建的时间算成排队时间。

---

### 4.8 扩展练习 Challenge 2：简化 CFS

**负责人：2513273-陈睿鹏**

完整 Linux CFS 使用红黑树、nice 权重表、调度周期/最小粒度、组调度等机制。本题在 ucore 限制下实现“主体思想版 CFS”：

- `lab6_stride` 复用为 `vruntime`；
- `lab6_priority` 直接作为正整数权重（0 按 1）；
- `lab6_run_pool` 组成按 vruntime 最小的斜堆；
- 每个时钟 tick 增加 `max(1, 1024 / weight)`。权重越大，虚拟时间通常增长越慢。对大权重，整数除法会让多个不同权重映射到同一增量。
- `cfs_min_vruntime` 单调推进；新唤醒/落后进程入队时把 vruntime 提升到 min，避免睡眠越久补偿越多；
- 比较同 Stride 使用有符号差值处理 uint32_t 回绕；
- enqueue 给每个任务最多 5 ticks，proc_tick 归零时置 `need_resched`。

**设计与修订**　[初版提示词](prompt.md) 第 7 节允许极大权重的增量为零。如果这样的进程一直可运行，其虚拟时间就可能停滞。因此修订版为增量设置下限 1。与 Stride 每次选中时增加一次步长相比，简化 CFS 按实际经历的时钟节拍记账，进程提前阻塞时两者对执行时间的计量方式不同。

需要明确：本题没有实现 Linux 的 nice-to-weight 表、红黑树、sched_latency、min_granularity、组调度、NUMA/多核负载均衡，因此称为简化 CFS，而不是完整 Linux CFS。

---

## 五、测试与验证

### 5.1 官方回归

从交付版 code 复制到 WSL 临时目录运行 `make grade`，未调整评分脚本或断言。[本次评分输出](results/grade.log)如下。

```text
lab6 injection complete
priority:                (3.3s)
  -check result:                               -RR Scheduler:                             OK
  -Stride Scheduler:                         OK
OK
  -check output:                             OK
Total Score: 60/60
```

### 5.2 固定时长的 priority 对照

| 策略及日志 | 权重 1 至 5 的累计工作量 acc | 程序取整结果 |
|---|---|---|
| [RR](results/1-0-1.log) | 596000、600000、604000、604000、512000 | 1 1 1 1 1 |
| [Stride](results/4-0-1.log) | 208000、440000、592000、744000、892000 | 1 2 3 4 4 |
| [简化 CFS](results/7-0-1.log) | 212000、392000、596000、744000、984000 | 1 2 3 4 5 |

RR 的累计工作量较接近。Stride 与简化 CFS 的累计工作量随权重上升。有限测试时长、首次调度和退出先后都会影响整数比值，因此同时列出原始计数。

### 5.3 边界与复现

[独立边界测试](../checks/boundary.c)在临时构建中用链接器包装调度初始化入口，创建独立队列与模拟进程。RR、Stride 和简化 CFS 的空队列、重复入队、过长时间片检查通过。最大 32 位权重下 Stride 和简化 CFS 的累计值均前进 1。另查了 Stride 零权重归一和跨回绕比较，见[实测日志](results/boundary.log)。这些附加断言独立于官方评分。

[批量脚本](../verify.py)使用独立构建目录，逐一运行基准及 priority。日志命名为“策略编号-场景编号-轮次.log”。策略 1 至 7 依次为 RR、FIFO、SJF、Stride、优先级 RR、HRRN、简化 CFS。场景 1 至 3 对应 A 至 C，0 为 priority。例如[场景 A 的首轮 HRRN](results/6-1-1.log)。日志末尾的 `init check memory pass.` 来自 initproc 主动调用的 panic，用于标记检查结束。

初版的四张运行记录图保存在 images 中，仅作历史对照。新结果以本节和第 4.7 节链接的日志为准。

---

## 六、实验总结与收获

### 对操作系统的理解

1. **调度框架与策略分离**：OS 原理中的“调度策略与机制分离”对应 `sched.c` 管流程、`sched_class` 管策略；本实验用函数指针表实现，降低了新增算法对 trap/proc 的侵入。
2. **时间片与抢占**：原理中的时间片轮转对应时钟中断 → proc_tick → need_resched → schedule 的闭环；中断处理本身不切换，只设置标志，在安全点切换。
3. **Stride 与虚拟时间**：原理中的比例公平对应按权重反比分配步长；整数回绕不是“忽略溢出”，而是利用有界差值的环形比较。
4. **等待队列与响应比**：SJF/HRRN 说明 burst 信息、平均等待与饥饿之间的权衡；优先级 RR 说明静态优先级可能造成低优先级饥饿。

OS 原理中很重要但本实验没有完整覆盖的内容包括：多核 SMP 调度与负载均衡、实时调度/优先级反转与优先级继承、完整的 CFS 组调度和带宽控制、NUMA 亲和性、CPU 配额/容器 cgroup、节能调频（DVFS）、公平性统计与跨 CPU 调度延迟测量。本实验的 rq 是单核全局队列，没有锁竞争与迁移。

### AI 协作开发的经验

1. 提示词必须明确**布局和状态不变量**。只说“实现 RR”容易漏掉 `proc->rq`、`proc_num` 或重复入队；列出字段约束后一次测试通过。
2. 要区分“骨架已有行为”和“本实验必须改的行为”。lab6 的 DEBUG_GRADE 提前终止看似不在练习列表中，但会直接让 grade 缺最后两行，必须根据运行日志定位。
3. 对 Stride 这类看似直接的算法，真正难点是回绕、权重为 0、斜堆节点重入和测试时的动态优先级；让 AI 解释每一步的可证明不变量比盯代码更有效。
4. 扩展调度器必须用真实 ucore 运行数据验证。只做用户态小样例无法覆盖时间片、trapframe、fork/wait 和定时器中断的交互。
5. 将权重和工作量拆开后，可以分别判断优先级和作业长度的影响。单看总耗时容易掩盖交互任务首次获得 CPU 的差别。
