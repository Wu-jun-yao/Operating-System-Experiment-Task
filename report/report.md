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
3. 实现 Round-Robin，并比较 lab5 的固定 FIFO 实现与 lab6 的调度框架；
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
| 代码目录 | `~/oslab/labcodes/lab6` |
| 评分入口 | `make grade` / `make qemu` |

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

通用框架只保存全局运行队列 `rq` 和当前调度类指针 `sched_class`。调度类负责维护自己的队列结构、时间片和选择规则；新增算法不需要改 trap、syscall 或 `schedule()` 主流程。

### 3.2 功能的逐步实现

1. 先回填 lab2～lab5 的物理内存、页表、进程、系统调用和 trapframe 代码，否则 lab6 无法启动用户程序；
2. 在 `alloc_proc()` 中初始化 lab6 新增的调度字段，使进程入队前 `rq/run_link/time_slice/lab6_run_pool/lab6_stride/lab6_priority` 都有确定值；
3. 在时钟中断中调用 `sched_class_proc_tick(current)`，由当前调度类决定是否消耗完时间片并设置 `need_resched`；
4. 实现 RR，先用最简单链表策略验证调度框架的 `init/enqueue/dequeue/pick_next/proc_tick` 五个接口；
5. 实现 Stride，把运行队列由链表换成斜堆，并用 `BIG_STRIDE/priority` 让 CPU 份额与权重成正比；
6. 在框架下继续实现 FIFO、SJF、优先级 RR、HRRN，并加入 CFS，最后做七种算法的统一基准和回归。

---

## 四、实验内容与实现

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

**最终提示词：**

```markdown
[PROMPT]
请在 kern/process/proc.c 中补全 alloc_proc()。保留 lab4/lab5 的 PCB 初始化，并为 rq、run_link、time_slice、lab6_run_pool、lab6_stride、lab6_priority 设置确定初值。
[RELY]
kmalloc、struct proc_struct、list_init、skew_heap_init。
[GUARANTEE]
static struct proc_struct *alloc_proc(void)。
[SPECIFICATION]
rq=NULL；list_init(&run_link)；time_slice=0；skew_heap_init(&lab6_run_pool)；lab6_stride=0；lab6_priority=1；不能删除旧字段初始化，也不能在 alloc_proc 中入队。
```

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

**最终提示词：**

```markdown
[PROMPT]
请更新 kern/trap/trap.c 的 interrupt_handler()。保留其他中断分支；IRQ_S_TIMER 中重设下一次时钟事件、ticks++，并在 current 非空时调用 sched_class_proc_tick(current)。
[RELY]
clock_set_next_event、ticks、current、sched_class_proc_tick。
[GUARANTEE]
void interrupt_handler(struct trapframe *tf)。
[SPECIFICATION]
不要在中断函数里直接实现 RR/Stride；必须通过统一调度类节拍接口；clock_set_next_event 必须保留；DEBUG_GRADE 的 EOT 放在 300 ticks，避免 priority 的 2 秒运行被第一个 100 ticks 提前打断。
```

**遇到的问题：** 直接沿用骨架中的 `#ifdef DEBUG_GRADE panic(...)` 时，`priority` 程序需要约 2000 ms，第一个 100 ticks（约 1 秒）就会输出 `End of Test`，`make grade` 因缺少 `all user-mode processes have quit.` 只得 30/60。将调试结束条件改为 `ticks >= 3 * TICK_NUM` 后，正常程序完成，grade 变为 60/60。正常非 grade 构建不打印周期 tick，避免用户字符输出被内核对齐打断。

### 4.4 功能模块一·任务三：理解调度器框架

**负责人：2513871-吴君瑶**

#### （1）`struct sched_class` 各函数指针

| 指针 | 调用时机 | 作用 |
|------|----------|------|
| `name` | 启动打印、测试断言 | 标识当前算法 |
| `init(rq)` | `sched_init()` | 初始化运行队列和内部计数器 |
| `enqueue(rq, proc)` | `wakeup_proc()`、当前进程仍可运行时 `schedule()` | 把 runnable 进程放入队列并初始化时间片/堆键 |
| `dequeue(rq, proc)` | 选中下一进程后、主动退出/睡眠前 | 从队列移除并同步 `rq`、`proc_num` |
| `pick_next(rq)` | `schedule()` | 按策略选下一个进程，空队列返回 NULL |
| `proc_tick(rq, proc)` | 每次时钟中断 | 消耗时间片，必要时置 `need_resched` |
| `update(rq, proc)` | Challenge 动态改优先级且进程仍在队列 | 重新维护有序结构，标准 RR/Stride 不使用 |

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

`kern_init` 的顺序是 `pmm_init → idt_init → vmm_init → sched_init → proc_init → clock_init → intr_enable → cpu_idle`。`sched_init` 中 `sched_class=&default_sched_class`（最终默认改为 `stride_sched_class`），随后调用其 `init`。`proc_init` 创建 idleproc/initproc 后，`wakeup_proc` 通过 `sched_class->enqueue` 入队。由此 `default_sched_class` 的函数指针表与框架绑定，之后所有调度点都调用同一套指针。

#### （5）一次时钟中断到进程切换的流程

```
QEMU timer
  → trapentry.S: SAVE_ALL → trap(tf)
      → interrupt_handler(tf)
          → clock_set_next_event()
          → ticks++
          → sched_class_proc_tick(current)
              → class->proc_tick(rq, current)
                  → time_slice--
                  → time_slice == 0 ? current->need_resched = 1
      → trap() 发现来自用户态且 need_resched
          → schedule()
              → 当前 runnable 则 class->enqueue(current)
              → class->pick_next(rq)
              → class->dequeue(next)
              → proc_run(next)
                  → 写 satp、flush_tlb、switch_to
  → 日后再次被选中时从 switch_to 返回，恢复 trapframe → sret
```

`need_resched` 是“请求调度”的标志，而不是“已经切换”。它在时钟 tick 或 `yield/kill` 等路径设置；真正切换发生在 `schedule()` 中。这样中断处理可以尽量短，并把所有切换集中到安全点。

#### （6）切换算法需要改什么

1. 在独立文件实现五个（或六个）函数；
2. 定义 `struct sched_class xxx_sched_class`；
3. 在 `default_sched.h` 声明；
4. 在 `sched_init()` 修改 `sched_class` 指向，或通过本题的 `LAB6_SCHED` 编译宏选择。

这就是解耦的好处：trap、proc、syscall 均无需改动。

### 4.5 功能模块二：Round-Robin

**负责人：2513871-吴君瑶**

#### 实现

`RR_init` 初始化空链表、`proc_num=0`、`max_time_slice=MAX_TIME_SLICE`；`RR_enqueue` 拒绝重复入队，在 `time_slice<=0` 时补满时间片，并用 `list_add_before(&rq->run_list, &proc->run_link)` 尾插；`RR_dequeue` 只移除属于当前 rq 的节点并清空 `proc->rq`；`RR_pick_next` 取链表头；`RR_proc_tick` 每次减 1，归零时置 `need_resched`。

**完整提示词（与 prompt.md 一致）：**

```markdown
[PROMPT]
请在 kern/schedule/default_sched.c 的 lab6 function2 位置实现完整的 Round-Robin 调度模块，并通过 default_sched_class 接入框架。保持 run_list、proc_num、rq 指针和时间片一致，处理空队列、重复入队、无效时间片边界。
[RELY]
struct sched_class、struct run_queue、struct proc_struct、list_init/list_add_before/list_del_init/list_next/list_empty、le2proc、assert、MAX_TIME_SLICE。
[GUARANTEE]
RR_init、RR_enqueue、RR_dequeue、RR_pick_next、RR_proc_tick、default_sched_class。
[SPECIFICATION]
init 建立空链表并设 proc_num=0、max_time_slice=MAX_TIME_SLICE；enqueue 只接受未入队进程，time_slice<=0 时设为 max_time_slice，尾插；dequeue 只移除当前 rq 节点并清 rq、proc_num--；pick_next 返回队首，空队列返回 NULL；proc_tick 正数减一，减到 0 才置 need_resched=1；name 为 RR_scheduler；不修改测试函数。
```

#### lab5 与 lab6 必须修改的函数

最典型的是 `schedule()`。lab5 的 `schedule()` 从全局 `proc_list` 中逐个查找下一个 runnable 进程，相当于固定 FIFO；lab6 的 `schedule()` 改为调用 `sched_class_enqueue/pick_next/dequeue`。如果保留 lab5 写法，新的 RR/Stride 类完全不会被使用，`max_time_slice`、`run_link`、`lab6_run_pool` 也失去意义。另一个变化是 `wakeup_proc()`：lab6 会把被唤醒且不是 current 的进程立即 enqueue，否则它会一直“runnable 但不在运行队列中”，永远选不到。

#### 测试现象与分析

官方 `make grade` 中的 RR 单元测试在独立 `run_queue` 上验证了 init、enqueue、pick_next、tick、dequeue，输出：

```
[Test RR Scheduler] PASS
```

RR 下 `priority.c` 的五个子进程累计工作量约为 528000～612000，`sched result: 1 1 1 1 1`，说明优先级被忽略、CPU 份额近似相等。`schedbench` 中四个任务依次开始、均匀推进，工作量 2、4、6、8 的进程按工作量从小到大完成，总时间约 760 ms。

RR 的优点是实现简单、等待时间可预测、不会饿死；缺点是忽略优先级，且时间片大小敏感。时间片过大时退化为 FIFO，交互响应变差；时间片过小时上下文切换开销增大，但抢占更及时。若要支持优先级 RR，提示词应增加“每次选择最高优先级，较高优先级内部轮转，时间片可随权重调整”；当前实现是单核全局 rq，不支持多核，若要多核需为每 CPU 配置独立 rq、CPU affinity、负载均衡和锁。

### 4.6 功能模块三：Stride Scheduling

**负责人：2513871-吴君瑶**

#### 实现与斜堆

每个进程有权重 `lab6_priority` 和步长 `pass=BIG_STRIDE/priority`。`stride_enqueue` 用 `skew_heap_insert` 按当前 `lab6_stride` 插入；`stride_pick_next` 取堆顶最小者，并执行 `proc->lab6_stride += pass`；`stride_dequeue` 用 `skew_heap_remove` 移除；`proc_tick` 处理时间片。斜堆每次只需操作根和合并左右子树，避免每次调度都 O(n) 扫描。

**完整提示词：**

```markdown
[PROMPT]
请在 kern/schedule/default_sched_stride.c 的 lab6 function3 位置实现 Stride Scheduling，并用 skew_heap 维护最小 stride 优先队列，最后定义 stride_sched_class。正确处理 priority=0、time_slice、uint32_t 回绕和 proc_num/rq/lab6_run_pool 一致性。
[RELY]
skew_heap_init/insert/remove、compare_f、lab6_run_pool/lab6_stride/lab6_priority、time_slice、need_resched、MAX_TIME_SLICE。
[GUARANTEE]
proc_stride_comp_f、stride_init、stride_enqueue、stride_dequeue、stride_pick_next、stride_proc_tick、stride_sched_class。
[SPECIFICATION]
pass=BIG_STRIDE/priority，priority 为 0 按 1；BIG_STRIDE=0x7fffffff；比较函数用 int32_t(a-b) 符号处理回绕，平局按 pid；pick_next 取堆顶并加 pass；enqueue/dequeue 维护斜堆与 proc_num；proc_tick 减时间片并在 0 时置 need_resched；name=stride_scheduler。
```

#### 溢出处理

设所有可运行进程当前 stride 最小值/最大值为 `Smin/Smax`，最大步长为 `Pmax`。初始差为 0。一次调度只把最小值增加 `p<=Pmax`，其余值不变，因此新的最大值与新的最小值之差仍不超过 `Pmax`。若 `priority>=1`，`Pmax<=BIG_STRIDE`。ucore 用 `uint32_t`，只要取 `BIG_STRIDE<=0x7fffffff`，任意两 stride 的差都在有符号 32 位范围内，`(int32_t)(a-b)` 的正负就仍然符合环形计数器的真实先后关系。因此本实现取 `0x7fffffffU`。

#### 为什么 CPU 时间与优先级成正比

在一段很长时间内，每个进程每次被调度都把 stride 抬高自身 pass `C/priority`。稳定状态下各进程的 stride 会围绕同一公平水平上下波动，因此被调度次数 `N_i` 满足 `N_i * C/priority_i ≈ 常数`，即 `N_i ∝ priority_i`。每个时间片长度近似相同，所以累计 CPU 时间也与 priority 成正比。

#### 运行结果

RR 下 `priority.c` 的结果是 `1 1 1 1 1`；改为 Stride 后，五个子进程累计 acc 约为 220000、456000、576000、768000、928000，输出 `sched result: 1 2 3 3 4`。它不是数学上的 1:2:3:4:5，但随权重单调增加，与指导书示例的整数取整现象一致。`schedbench` 中四个任务的工作量/权重分别都是 6/6、8/8、2/2、4/4=1，完成时刻集中在 620～730 ms，说明高权重任务多做的工作与它获得的 CPU 份额匹配。

### 4.7 扩展练习 Challenge 1：其他基本调度算法

**负责人：2514108-闫子浚**

在 `kern/schedule/challenge_sched.c` 中实现四种调度器，并把它们都接到 `struct sched_class`：

1. **FIFO**：非抢占，队尾入队、队首运行，时间片视为无穷大，只有阻塞、yield、exit 才切换；
2. **SJF**：把 `lab6_priority` 解释为预计运行时间，入队时按从小到大维护有序链表，时间片无穷大；
3. **优先级 RR**：每次扫描链表选最高 priority，同优先级按链表顺序轮转，时间片随 priority 增大；
4. **HRRN**：把 priority 解释为预计 burst，用 `lab6_stride` 充当离散等待轮数，响应比 `(wait+burst)/burst`，用 64 位交叉乘法比较，非抢占。

为避免浮点与溢出，HRRN 比较 `(w1+b1)*b2` 与 `(w2+b2)*b1`；SJF/HRRN 的理论前提是用户能提供 burst 估计，因此本题通过 `lab6_set_next_priority` 在 fork 前传入估计值。普通 `fork` 不继承父进程优先级，保持 `alloc_proc` 的默认 1。

#### 定量基准

`user/schedbench.c` 启动 4 个任务，参数为：

| 任务（fork 顺序） | priority / burst | 设计目的 |
|------|------------------|----------|
| job0 | 6 / 6 | 最早到达且较长 |
| job1 | 8 / 8 | 最高权重、最长 |
| job2 | 2 / 2 | 最短、最低权重 |
| job3 | 4 / 4 | 中间任务 |

父进程先以极大优先级把所有子任务创建完，再进入 wait，因此四个任务同时处于 runnable。一次代表性运行结果如下（时间单位为 gettime_msec 的 ms，随宿主机略有波动）：

| 调度器 | 首次运行顺序 | 完成顺序 | 总时间 | 观察 |
|--------|--------------|----------|--------|------|
| FIFO | job0→job1→job2→job3 | 0→1→2→3 | 740 | 完全按到达顺序，先到先服务 |
| SJF | job2→job3→job0→job1 | 2→3→0→1 | 730 | 按估计/实际 burst 2,4,6,8 升序 |
| 优先级 RR | job1→job0→job3→job2 | 1→0→3→2 | 740 | 按 priority 8,6,4,2 降序，低优先级等待 |
| HRRN | job0→job2→job3→job1 | 0→2→3→1 | 730 | 先来先服务起步，随后短任务响应比高 |
| RR | 0→1→2→3 开始 | 2→3→0→1 | 760 | 等速推进，工作量小的先完成 |
| Stride | 0→1→2→3 开始 | 3→0→2→1 | 740 | work/priority 都为 1，完成时刻接近 |
| CFS | 0→1→2→3 开始 | 0→2→3→1 | 730 | vruntime 按权重增长，完成时刻 580～720 |

适用范围：FIFO 适合批处理且任务长度相近；SJF 平均等待时间最优但需要可靠 burst 预测，长作业可能饥饿；优先级 RR 适合有明确等级且同级公平的场景；HRRN 兼顾等待时间与运行时间，避免长作业无限饥饿；RR 适合交互式分时；Stride/CFS 适合按权重分配份额。

### 4.8 扩展练习 Challenge 2：简化 CFS

**负责人：2513273-陈睿鹏**

完整 Linux CFS 使用红黑树、nice 权重表、调度周期/最小粒度、组调度等机制。本题在 ucore 限制下实现“主体思想版 CFS”：

- `lab6_stride` 复用为 `vruntime`；
- `lab6_priority` 直接作为正整数权重（0 按 1）；
- `lab6_run_pool` 组成按 vruntime 最小的斜堆；
- 每个时钟 tick 执行 `vruntime += 1024/weight`，权重越大增长越慢，从而被选择得更频繁；
- `cfs_min_vruntime` 单调推进；新唤醒/落后进程入队时把 vruntime 提升到 min，避免睡眠越久补偿越多；
- 比较同 Stride 使用有符号差值处理 uint32_t 回绕；
- enqueue 给每个任务最多 5 ticks，proc_tick 归零时置 `need_resched`。

**完整提示词：**

```markdown
[PROMPT]
请在 ucore 调度器框架下实现简化 CFS。用 lab6_stride 保存 vruntime，用 lab6_priority 作为权重，用 lab6_run_pool 组成按 vruntime 排序的斜堆；每次 tick 按权重增加当前 vruntime，pick_next 选最小者。处理回绕、priority=0、空队列、唤醒补偿和状态一致性。
[RELY]
skew_heap、proc_struct、time_slice、need_resched、MAX_TIME_SLICE、run_queue.lab6_run_pool。
[GUARANTEE]
cfs_init、cfs_enqueue、cfs_dequeue、cfs_pick_next、cfs_proc_tick、cfs_sched_class，并可用 LAB6_SCHED=7 选择。
[SPECIFICATION]
CFS_WEIGHT_SCALE=1024；priority 0 按 1；每 tick 加 1024/weight（整除 0 保持 0）；用 int32_t(a-b)<0 处理回绕；enqueue 将落后于 min_vruntime 的值提升到 min；pick_next 推进 min_vruntime；proc_tick 时间片归零置 need_resched；name=cfs_scheduler。
```

测试中，`priority.c` 的五个子进程 acc 约为 224000、376000、608000、768000、940000，输出 `sched result: 1 2 3 3 4`，随权重单调增长；`schedbench` 中 job0/1/2/3 的 work/weight 都为 1，完成时刻 580、720、660、700 ms，全部集中在 580～720 ms。与 Stride 在同一基准下 620～730 ms 的结果相近，但两者内部机制不同：Stride 在**每次选中进程时一次性加 pass**，CFS 在**每个时间 tick 按权重累积 vruntime**，并维护 min_vruntime 限制睡眠补偿。

需要明确：本题没有实现 Linux 的 nice-to-weight 表、红黑树、sched_latency、min_granularity、组调度、NUMA/多核负载均衡，因此称为简化 CFS，而不是完整 Linux CFS。

---

## 五、测试与验证

### 5.1 官方回归

![make grade 60/60](images/01_make_grade.png)

关键输出：

```
lab6 injection complete
priority:                (3.3s)
  -check result:                               -RR Scheduler:                             OK
  -Stride Scheduler:                         OK
OK
  -check output:                             OK
Total Score: 60/60
```

### 5.2 RR / Stride / CFS 的 priority 对照

![priority 调度比例对照](images/02_priority_compare.png)

- RR：`sched result: 1 1 1 1 1`，acc 约 528000～612000；
- Stride：`sched result: 1 2 3 3 4`，acc 随 priority 单调增加；
- CFS：`sched result: 1 2 3 3 4`，acc 随 priority 单调增加。

### 5.3 Challenge 1 任务顺序对照

![四种基本调度器的任务顺序](images/03_schedbench_policies.png)

FIFO 按到达顺序；SJF 选最短任务；优先级 RR 从最高 priority 开始；HRRN 第一轮选最早到达，随后按响应比动态调整。具体数值见 4.7 节表格。

### 5.4 Stride / CFS 加权基准

![Stride 与 CFS 加权基准](images/04_weighted_compare.png)

Stride 和 CFS 下所有任务的 work/weight 相同，完成时间都落在约 0.6～0.75 秒区间，没有出现 FIFO/SJF 那种一个任务完全结束后才启动下一个的现象。

---

## 六、实验总结与收获

### 对操作系统的理解

1. **调度框架与策略分离**：OS 原理中的“调度策略与机制分离”对应 `sched.c` 管流程、`sched_class` 管策略；本实验用函数指针表实现，降低了新增算法对 trap/proc 的侵入。
2. **时间片与抢占**：原理中的时间片轮转对应时钟中断 → proc_tick → need_resched → schedule 的闭环；中断处理本身不切换，只设置标志，在安全点切换。
3. **Stride 与虚拟时间**：原理中的比例公平对应 pass=BIG_STRIDE/priority；整数回绕不是“忽略溢出”，而是利用有界差值的环形比较。
4. **等待队列与响应比**：SJF/HRRN 说明 burst 信息、平均等待与饥饿之间的权衡；优先级 RR 说明静态优先级可能造成低优先级饥饿。

OS 原理中很重要但本实验没有完整覆盖的内容包括：多核 SMP 调度与负载均衡、实时调度/优先级反转与优先级继承、完整的 CFS 组调度和带宽控制、NUMA 亲和性、CPU 配额/容器 cgroup、节能调频（DVFS）、公平性统计与调度延迟测量。本实验的 rq 是单核全局队列，没有锁竞争与迁移。

### AI 协作开发的经验

1. 提示词必须明确**布局和状态不变量**。只说“实现 RR”容易漏掉 `proc->rq`、`proc_num` 或重复入队；列出字段约束后一次测试通过。
2. 要区分“骨架已有行为”和“本实验必须改的行为”。lab6 的 DEBUG_GRADE 提前终止看似不在练习列表中，但会直接让 grade 缺最后两行，必须根据运行日志定位。
3. 对 Stride 这类看似直接的算法，真正难点是回绕、权重为 0、斜堆节点重入和测试时的动态优先级；让 AI 解释每一步的可证明不变量比盯代码更有效。
4. 扩展调度器必须用真实 ucore 运行数据验证。只做用户态小样例无法覆盖时间片、trapframe、fork/wait 和定时器中断的交互。
5. 同一份测试任务集比“每个算法各写一套题目”更有说服力。schedbench 保持工作量相同、只改变策略，直接从开始顺序、完成顺序和总周转时间看出差异。
