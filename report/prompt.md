# lab6 提示词汇总

本文件汇总 lab6 的实际任务提示词。提示词均采用“任务目标、可用依赖、需要交付的接口、约束与验收标准”的结构；前序实验代码只回填本实验运行所必需且已经验证过的实现，不在 lab6 中重复实现已经完成的扩展题。

## 0. 回填 lab2～lab5 的必要代码

```markdown
[PROMPT]
请阅读 lab6 骨架中带有“lab2/lab3/lab4/lab5 请补充”的位置，并结合桌面已完成的 lab2～lab5 代码，回填 lab6 编译和运行所必需的实现。保留 lab6 新增的调度框架代码，不要把 lab5 的旧调度器覆盖到 lab6。

[RELY]
kern/mm/default_pmm.c、pmm.c、vmm.c；kern/process/proc.c、switch.S；kern/trap/trap.c、trapentry.S；kern/syscall/syscall.c；sched.c 中的 lab4 标记。

[GUARANTEE]
default_pmm_manager 注册；page_init；page_insert/page_remove；copy_range；dup_mmap/do_pgfault；alloc_proc 及 lab4/lab5 进程管理函数；switch_to；trapframe 保存恢复；sys_* 和 syscall 分发表。

[SPECIFICATION]
不修改测试函数；保留所有 lab6 注释并把 YOUR CODE 替换为 2513871；原有初始化字段不能删除；所有旧函数接口必须与 lab6 头文件匹配；最终 make 编译成功。
```

## 1. 功能模块一·任务一：更新 alloc_proc

```markdown
[PROMPT]
请在 kern/process/proc.c 中补全 alloc_proc()。先保留 lab4/lab5 已有的 PCB 初始化，再按照 lab6 扩展后的 struct proc_struct，为调度器使用的 rq、run_link、time_slice、lab6_run_pool、lab6_stride、lab6_priority 设置确定的初始值。

[RELY]
kmalloc、struct proc_struct、list_init、skew_heap_init、PROC_UNINIT、默认时间片常量和后续 wakeup_proc/enqueue 约定。

[GUARANTEE]
static struct proc_struct *alloc_proc(void)。

[SPECIFICATION]
rq=NULL；list_init(&run_link)；time_slice=0；skew_heap_init(&lab6_run_pool)；lab6_stride=0；lab6_priority=1；保留 state、pid、runs、kstack、need_resched、parent、mm、context、tf、pgdir、flags、name、exit_code、wait_state、cptr/optr/yptr 等全部旧初始化；本函数不能把新进程加入运行队列。
```

## 2. 功能模块一·任务二：更新时钟中断

```markdown
[PROMPT]
请在 kern/trap/trap.c 中完成 interrupt_handler() 的 lab6 更新。保持 lab3 对软件中断、外部中断和未知中断的处理；在 IRQ_S_TIMER 分支中设置下一次时钟事件、增加 ticks，并通过当前调度类的统一节拍接口处理当前进程。

[RELY]
clock_set_next_event()、ticks、current、sched_class_proc_tick(struct proc_struct *)、print_ticks、原有 IRQ 常量和 print_trapframe。

[GUARANTEE]
void interrupt_handler(struct trapframe *tf)。

[SPECIFICATION]
定时器中断必须持续触发；current 非空时调用 sched_class_proc_tick(current)，不要在 trap.c 中写死 RR 或 Stride 的 time_slice 逻辑；idleproc 的 tick 由调度框架处理；DEBUG_GRADE 的自动结束点放在 300 ticks，保证 priority 程序约 2 秒可以完成后再输出 EOT。
```

## 3. 功能模块一·任务三：理解调度框架

```markdown
[PROMPT]
请结合 kern/schedule/sched.h、sched.c、default_sched.h 和 proc.h，解释 lab6 调度框架如何把通用调度流程与具体策略解耦。需要逐项说明 sched_class 的每个函数指针、run_queue 与 lab5 的差别、sched_init/wakeup_proc/schedule 的变化、default_sched_class 如何绑定、一次时钟中断到 schedule 的调用链，以及新增算法需要改哪些文件。

[RELY]
struct sched_class、struct run_queue、struct proc_struct、__rq、sched_class、proc_init、clock_init、cpu_idle。

[GUARANTEE]
报告中的 6 项分析以及流程图。

[SPECIFICATION]
必须区分“框架负责何时调度”和“调度类负责选谁运行”；说明函数指针的回调时机；说明链表用于 RR/FIFO/SJF 等顺序结构，斜堆用于 Stride/CFS 的最小键选择；不能只复述函数名。
```

## 4. 功能模块二：Round Robin 调度器

```markdown
[PROMPT]
请在 kern/schedule/default_sched.c 的 lab6 function2 位置实现完整的 Round-Robin 调度模块，并通过 default_sched_class 接入框架。请保持运行队列、进程节点、proc_num、rq 指针和时间片状态一致，处理空队列、重复入队、无效时间片和空闲进程等边界。

[RELY]
struct sched_class、struct run_queue、struct proc_struct、list_init/list_add_before/list_del_init/list_next/list_empty、le2proc、assert、MAX_TIME_SLICE。

[GUARANTEE]
RR_init、RR_enqueue、RR_dequeue、RR_pick_next、RR_proc_tick 以及 default_sched_class。

[SPECIFICATION]
init 建立空链表、proc_num=0、max_time_slice=MAX_TIME_SLICE、lab6_run_pool=NULL；enqueue 只接受未入队进程并把新进程或 time_slice<=0 的进程时间片设为 max_time_slice，然后尾插；dequeue 只移除属于当前 rq 的节点并清空 rq；pick_next 返回队首，空队列返回 NULL；proc_tick 将正时间片减一并仅在减到 0 时置 need_resched=1；class 名必须为 RR_scheduler。不要修改测试函数。
```

## 5. 功能模块三：Stride Scheduling

```markdown
[PROMPT]
请在 kern/schedule/default_sched_stride.c 的 lab6 function3 位置实现 Stride Scheduling，并用 lab6 提供的 skew_heap 接口维护最小 stride 优先队列，最后定义 stride_sched_class。要求正确处理优先级为 0、时间片耗尽、uint32_t 的 stride 回绕以及 proc_num/rq/lab6_run_pool 的一致性。

[RELY]
skew_heap_init/skew_heap_insert/skew_heap_remove、compare_f、struct proc_struct 的 lab6_run_pool/lab6_stride/lab6_priority、time_slice、need_resched、MAX_TIME_SLICE。

[GUARANTEE]
proc_stride_comp_f、stride_init、stride_enqueue、stride_dequeue、stride_pick_next、stride_proc_tick 和 stride_sched_class。

[SPECIFICATION]
pass=BIG_STRIDE/priority，priority 为 0 时按 1；BIG_STRIDE 取 0x7fffffff；比较函数必须用 int32_t(a-b) 的符号处理回绕，平局按 pid 保证确定性；pick_next 选择堆顶并把其 stride 加上 pass；enqueue/dequeue 正确维护斜堆和计数；proc_tick 与 RR 一样在时间片为 0 时置 need_resched；class 名必须为 stride_scheduler。
```

## 6. 扩展练习 Challenge 1：多种基本调度算法及定量测试

```markdown
[PROMPT]
请在 lab6 调度框架下继续实现 FIFO、SJF、带优先级的 RR、HRRN 四种基本调度器，并提供统一的编译时切换方式和有限任务基准。FIFO 必须是非抢占的到达顺序；SJF 和 HRRN 把 lab6_priority 解释为预计运行时间（越小表示越短）；优先级 RR 把 lab6_priority 解释为静态优先级，数值越大优先级越高，并给予更大的时间片；HRRN 用等待轮数和预计运行时间计算响应比。所有调度器都通过 struct sched_class 接入，不能修改通用 schedule() 的主流程。

[RELY]
list.h、struct run_queue、struct proc_struct、default_sched.h、skew_heap.h、user/libs/ulib.h、timer tick、gettime_msec。

[GUARANTEE]
fifo_sched_class、sjf_sched_class、prio_rr_sched_class、hrrn_sched_class；可选的 update 回调；user/schedbench.c；通过 LAB6_SCHED=1..7 选择 RR/FIFO/SJF/Stride/优先级RR/HRRN/CFS。

[SPECIFICATION]
FIFO：队尾入队、队首运行、无限时间片、不主动抢占；SJF：按预计运行时间升序维护链表，非抢占；优先级RR：每次选择最高优先级，按优先级得到 1 倍以上时间片，同优先级按链表顺序轮转；HRRN：响应比=(wait+burst)/burst，用 64 位交叉乘法避免浮点，非抢占；所有 dequeue 必须只操作属于本 rq 的进程并同步 proc_num；空队列 pick_next 返回 NULL。基准程序固定启动 4 个任务（priority/burst 分别为 6/6、8/8、2/2、4/4），输出首次运行时刻和完成周转时间，且所有任务应在任何子任务运行前完成入队。
```

### Challenge 1 测试提示词

```markdown
[PROMPT]
请为上述四种扩展调度器设计在真实 ucore 中可运行的定量测试，而不是只做 C 语言模型测试。测试应保证四个任务在调度开始前都已就绪，输出每个任务第一次获得 CPU 的时刻、完成时刻、完成顺序和总时间，并分别编译运行每个调度器。

[RELY]
fork/waitpid/exit、lab6_setpriority、gettime_msec、针对 Challenge 新增的 next-priority 与原子 putline 辅助接口。

[GUARANTEE]
user/schedbench.c；7 份 QEMU 运行日志；报告中的顺序和周转时间对比。

[SPECIFICATION]
同一任务集在 FIFO、SJF、优先级RR、HRRN、RR、Stride、CFS 下运行；每个 worker 做有限的确定性计算，不调用 yield，因此抢占型调度器必须依靠时钟片切换；至少比较开始顺序、完成顺序、总时间和归一化工作量/权重；时间数值允许随宿主机性能小幅波动。
```

## 7. 扩展练习 Challenge 2：CFS 调度器

```markdown
[PROMPT]
请在 ucore 调度器框架下实现一个简化的 Linux CFS。用 lab6_stride 保存虚拟运行时间 vruntime，用 lab6_priority 作为正整数权重，用 lab6_run_pool 作为按 vruntime 排序的斜堆节点；每次时钟 tick 按照权重为当前进程增加 vruntime，选择 vruntime 最小的可运行进程。请处理回绕、空队列、权重为 0、唤醒进程不能积累无限睡眠补偿以及运行队列状态一致性。

[RELY]
skew_heap、struct proc_struct、time_slice、need_resched、MAX_TIME_SLICE、rq->lab6_run_pool、rq->proc_num。

[GUARANTEE]
cfs_init、cfs_enqueue、cfs_dequeue、cfs_pick_next、cfs_proc_tick、cfs_sched_class，并可通过 LAB6_SCHED=7 选择。

[SPECIFICATION]
使用 CFS_WEIGHT_SCALE=1024；权重为 0 时按 1；每个 tick 增加 delta=CFS_WEIGHT_SCALE/weight（整除为 0 时保持 0，不人为改成 1，以支持基准父进程的极大权重）；用 int32_t(vruntime_a-vruntime_b)<0 判断回绕顺序；enqueue 时将落后于 cfs_min_vruntime 的 vruntime 提升到 min，避免睡眠进程积累补偿；pick_next 选择堆顶并单调推进 min_vruntime；proc_tick 递减时间片，归零时置 need_resched；class 名必须为 cfs_scheduler。
```

### CFS 测试提示词

```markdown
[PROMPT]
请分别用原有 priority.c 和新增 schedbench.c 验证 CFS：priority.c 的 5 个子进程权重为 1～5，运行约 2 秒，比较累计 acc 是否随权重递增；schedbench.c 使用工作量/权重之比接近的任务，检查完成时间是否接近。再与 RR 和 Stride 的同一份测试对比。

[RELY]
LAB6_SCHED=7、priority.c、schedbench.c、gettime_msec、lab6_setpriority。

[GUARANTEE]
priority_cfs 日志、sched7_cfs 日志、与 RR/Stride 的对照数据。

[SPECIFICATION]
记录 acc、sched result、总周转时间；注意 report 中必须说明这是简化 CFS：权重映射用 lab6_priority 线性代替 Linux nice 权重表，单核、无红黑树、无组调度和带宽控制，不宣称与完整 Linux CFS 完全一致。
```

## 8. 集成、回归与问题修复提示词

```markdown
[PROMPT]
请对 lab6 做最终回归：检查所有 YOUR CODE 标记已替换为学号 2513871，保持注释；编译无阻断错误；运行官方 make grade；运行 priority 在 RR/Stride/CFS 下的对照；运行 schedbench 在 1～7 七种调度器下的对照。如果失败，请根据日志定位并只修改必要代码。

[RELY]
Makefile、tools/inject.py、tools/grade.sh、QEMU 输出、各调度器源文件。

[GUARANTEE]
可复现的测试日志、make grade 满分、报告中的真实数据和截图。

[SPECIFICATION]
QEMU 必须使用带 debug_info 的 qemu-4.1.1；官方 grade 在 DEBUG_GRADE 下不能于首个 100 ticks 提前 panic，应允许 priority 跑完约 2 秒后在 300 ticks 输出 EOT；测试日志中不能有 user panic；时间数据以日志为准，不能照抄指导书示例。
```

## 9. 复查与修订说明

第 0～8 节保留初版提示词。以下是根据复查结果整理的修订说明，便于对照初版要求和最终代码。

- **修改范围**　以老师发布的骨架为基准，优先在指定填写位置和自建扩展文件中调整。保留原有评分脚本和测试判定。
- **时间片**　RR 和 Stride 入队时保留合法剩余时间片，修正非正或超过上限的值。
- **权重**　Stride 的每次步长和简化 CFS 的每 tick 增量至少为 1，避免整数除法让累计值长期停滞。这一修订取代第 7 节允许零增量的初版条件。
- **HRRN**　把等待轮数改为基于时钟节拍的等待量，避免长任务和短任务给等待计数带来相同影响。
- **验证**　从单组任务扩展到多种负载，区分作业长度与调度权重，结合逐任务记录分析响应及周转表现。评分脚本与扩展基准的覆盖范围分开说明。
