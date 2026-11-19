# 实验报告

## 实验基本信息

| 项目 | 内容 |
|------|------|
| **实验名称** | Lab 4: 内核线程管理 |
| **小组成员** | 2513871-吴君瑶、2514108-闫子浚、2513273-陈睿鹏 |
| **完成日期** | 2026-11-19 |

### 小组分工

练习如何分工？

| 成员 | 负责的练习/模块 |
|------|----------------|
| 2513871-吴君瑶 | 功能模块一：`page_insert()` / `page_remove()`；功能模块二：进程创建；报告统稿、编译测试与截图 |
| 2514108-闫子浚 | 功能模块三：`schedule()` / `proc_run()`；扩展练习分析 |
| 2513273-陈睿鹏 | `switch_to()`、lab2/lab3 代码复用 |

实验报告如何分工？

本实验报告由全组共同完成：2513871-吴君瑶 负责 PMM 与进程创建部分及统稿、测试与截图；2514108-闫子浚 负责调度与扩展练习；2513273-陈睿鹏 负责上下文切换；最后由三人共同校对。

---

## 一、实验目的

本实验的主要目的是：

1. 掌握页表映射的建立与撤销，理解页表项、物理页引用计数和 TLB 三者的同步；
2. 掌握进程控制块（PCB）、内核栈、trapframe 的组织方式；
3. 理解 `kernel_thread → do_fork → copy_thread → forkret → forkrets → __trapret` 的首次运行链路；
4. 理解 FIFO/Round-Robin 调度和上下文切换的实现；
5. 通过扩展练习深入理解中断开关与多级页表。

---

## 二、实验环境

| 项目 | 内容 |
|------|------|
| 主机环境 | Windows 11 + WSL2（Ubuntu） |
| 交叉编译器 | `riscv64-unknown-elf-gcc` 10.2.0 |
| 调试器 | `riscv64-unknown-elf-gdb` 10.1.0 |
| 模拟器 | QEMU 4.1.1 |
| 目标机器 | QEMU Virt Machine（RV64ACDFIMSU） |
| 代码目录 | `~/oslab/labcodes/lab4` |

你们使用的 AI 工具

| 成员 | AI 编程工具 | 底层模型 | 备注 |
|------|------------|---------|------|
| 2513871-吴君瑶 | Claude Code、Codex | DeepSeek API、Codex | 使用 cc-switch 管理 API 配置 |
| 2514108-闫子浚 | Claude Code | Claude Code | |
| 2513273-陈睿鹏 | Claude Code | Claude Code | |

---

## 三、实验整体逻辑分析

### 3.1 本章节的逻辑主线

lab3 让内核能够处理中断和异常；lab4 要在此基础上**让内核拥有多个可运行的内核线程，并在它们之间切换**。

整体链路：

```
物理内存与页表（lab2/lab3）
        ↓
vmm_init：建立虚拟内存区域管理
        ↓
proc_init：把当前执行现场包装成 idleproc
        ↓
        └─ kernel_thread → do_fork → copy_thread → 创建 initproc
        ↓
clock_init / intr_enable
        ↓
cpu_idle：idleproc 发现 need_resched，调用 schedule
        ↓
schedule：从 proc_list 选一个 PROC_RUNNABLE 线程
        ↓
proc_run：切换 current、satp、上下文
        ↓
switch_to：保存/恢复 context
        ↓
initproc 第一次运行：forkret → forkrets → __trapret → kernel_thread_entry → init_main
```

### 3.2 功能的逐步实现

1. **虚拟内存页操作**：实现 `page_insert` / `page_remove`，维护页表项、引用计数和 TLB。
2. **PCB 与进程表**：`alloc_proc` 分配并清零 PCB；`proc_init` 初始化 `proc_list`、`hash_list`，创建 idleproc 与 initproc。
3. **线程创建**：`kernel_thread` 构造 trapframe 模板；`do_fork` 分配资源并登记；`copy_thread` 把 trapframe 放到新内核栈顶。
4. **首次运行链路**：`context.ra = forkret` → `forkrets(tf)` → `__trapret` → `kernel_thread_entry` → `fn(arg)`。
5. **调度**：`schedule` 选择下一个可运行线程；`proc_run` 切换 current、页表和上下文；`switch_to` 完成底层寄存器保存/恢复。

---

## 四、实验内容与实现

### 功能模块一：虚拟内存页操作

**负责人：** 2513871-吴君瑶

#### 1. page_insert

```c
int page_insert(pde_t *pgdir, struct Page *page, uintptr_t la, uint32_t perm)
{
    pte_t *ptep = get_pte(pgdir, la, 1);
    if (ptep == NULL)
        return -E_NO_MEM;

    page_ref_inc(page);

    if (*ptep & PTE_V)
    {
        struct Page *old = pte2page(*ptep);
        if (old == page)
            page_ref_dec(page);   // 同一页重映射，抵消多加的引用
        else
            page_remove(pgdir, la); // 先撤销旧映射
    }

    *ptep = pte_create(page2ppn(page), PTE_V | perm);
    tlb_invalidate(pgdir, la);
    return 0;
}
```

关键点：

- `get_pte(...,1)` 可能分配中间页表页，失败返回 NULL，此时必须返回 `-E_NO_MEM`，不能留下半完成映射；
- 先 `page_ref_inc(page)`；
- 如果原地址已映射到**同一个**物理页，要 `page_ref_dec` 抵消，不能重复计数；
- 如果映射到**其他**页，先 `page_remove` 撤销旧映射；
- 最后写入 PTE 并失效 TLB。

#### 2. page_remove

```c
void page_remove(pde_t *pgdir, uintptr_t la)
{
    pte_t *ptep = get_pte(pgdir, la, 0);
    if (ptep != NULL && (*ptep & PTE_V))
    {
        struct Page *page = pte2page(*ptep);
        page_ref_dec(page);
        if (page_ref(page) == 0)
            free_page(page);
        *ptep = 0;
        tlb_invalidate(pgdir, la);
    }
}
```

关键点：

- `create=0`，只查找不分配；
- 无映射时安静返回（幂等）；
- 引用计数降到 0 才真正释放物理页；
- 清除 PTE 并失效 TLB。

#### 3. 测试验证

`test_lab4_pmm_basic()` 覆盖：

- 映射 p1 → 检查 PTE、引用计数；
- 同一页重复映射 → 引用计数不重复增加、空闲页数不变；
- 不同页覆盖映射 → 旧页引用计数归零；
- 重复 `page_remove` → 不重复释放；
- 最终三个页引用计数都回到 0。

---

### 功能模块二：进程创建及初始化

**负责人：** 2513871-吴君瑶

#### 1. alloc_proc

```c
static struct proc_struct *
alloc_proc(void)
{
    struct proc_struct *proc = kmalloc(sizeof(struct proc_struct));
    if (proc != NULL)
    {
        proc->state = PROC_UNINIT;
        proc->pid = -1;
        proc->runs = 0;
        proc->kstack = 0;
        proc->need_resched = 0;
        proc->parent = NULL;
        proc->mm = NULL;
        memset(&(proc->context), 0, sizeof(struct context));
        proc->tf = NULL;
        proc->pgdir = boot_pgdir_pa;
        proc->flags = 0;
        memset(proc->name, 0, PROC_NAME_LEN + 1);
    }
    return proc;
}
```

PCB 必须处于安全空白状态，所有字段都要初始化，避免后续代码误用未初始化值。

#### 2. proc_init

```c
void proc_init(void)
{
    list_init(&proc_list);
    for (i = 0; i < HASH_LIST_SIZE; i++)
        list_init(hash_list + i);

    idleproc = alloc_proc();
    idleproc->pid = 0;
    idleproc->state = PROC_RUNNABLE;
    idleproc->kstack = (uintptr_t)bootstack;
    idleproc->need_resched = 1;
    set_proc_name(idleproc, "idle");
    nr_process++;

    current = idleproc;

    int pid = kernel_thread(init_main, "Hello world!!", 0);
    initproc = find_proc(pid);
    set_proc_name(initproc, "init");
}
```

![proc_init 实现](images/03_proc_code.png)

idleproc 不是 fork 出来的，而是直接复用当前执行现场：

- pid=0；
- kstack 使用启动阶段的 `bootstack`；
- `need_resched=1`，让 cpu_idle 尽快让出 CPU；
- 不设置 tf/context（因为当前就是它）。

initproc 通过 `kernel_thread` 创建，pid=1，parent=idleproc。

#### 3. kernel_thread

```c
int kernel_thread(int (*fn)(void *), void *arg, uint32_t clone_flags)
{
    struct trapframe tf;
    memset(&tf, 0, sizeof(struct trapframe));

    tf.gpr.s0 = (uintptr_t)fn;
    tf.gpr.s1 = (uintptr_t)arg;
    tf.status = (read_csr(sstatus) & ~SSTATUS_SIE) |
                SSTATUS_SPP | SSTATUS_SPIE;
    tf.epc = (uintptr_t)kernel_thread_entry;

    return do_fork(clone_flags | CLONE_VM, 0, &tf);
}
```

- `s0` 存函数入口，`s1` 存参数，供 `kernel_thread_entry` 使用；
- `epc` 指向 `kernel_thread_entry`；
- `status` 设置 SPP（返回 S 模式）、SPIE（返回后开中断），清除 SIE。

#### 4. do_fork

按七步完成：

1. `alloc_proc` 分配 PCB；
2. `setup_kstack` 分配内核栈；
3. `copy_mm` 处理地址空间；
4. `copy_thread` 设置 trapframe 与 context；
5. 分配 pid，加入 `hash_list` 与 `proc_list`；
6. `wakeup_proc` 置为 RUNNABLE；
7. 返回 pid。

前 3 步失败时依次释放内核栈、PCB，避免资源泄漏。

#### 5. copy_thread

```c
static void
copy_thread(struct proc_struct *proc, uintptr_t esp, struct trapframe *tf)
{
    proc->tf = (struct trapframe *)(proc->kstack + KSTACKSIZE) - 1;
    *(proc->tf) = *tf;
    proc->tf->gpr.sp = (esp == 0) ? (uintptr_t)proc->tf : esp;
    proc->context.ra = (uintptr_t)forkret;
    proc->context.sp = (uintptr_t)(proc->tf);
}
```

- trapframe 放在新内核栈顶；
- 内核线程 esp=0，sp 指向自己的 trapframe；
- context.ra=forkret，context.sp=tf，为首次运行做准备。

#### 6. copy_mm

```c
static int
copy_mm(uint32_t clone_flags, struct proc_struct *proc)
{
    if (current->mm == NULL)
    {
        proc->mm = NULL;
        return 0;
    }
    return -E_INVAL;
}
```

本实验创建的是内核线程，`current->mm == NULL`，因此不做用户地址空间复制。

---

### 功能模块三：进程调度

**负责人：** 2514108-闫子浚

#### 1. cpu_idle

```c
void cpu_idle(void)
{
    while (1)
    {
        if (current->need_resched)
            schedule();
    }
}
```

idleproc 在没有任何可运行线程时占住 CPU，并不断检查是否需要调度。

#### 2. schedule

```c
void schedule(void)
{
    bool intr_flag;
    list_entry_t *le, *last;
    struct proc_struct *next = NULL;

    local_intr_save(intr_flag);
    {
        current->need_resched = 0;
        last = (current == idleproc) ? &proc_list : &(current->list_link);
        le = last;
        do
        {
            if ((le = list_next(le)) != &proc_list)
            {
                next = le2proc(le, list_link);
                if (next->state == PROC_RUNNABLE)
                    break;
            }
        } while (le != last);

        if (next == NULL || next->state != PROC_RUNNABLE)
            next = idleproc;

        next->runs++;
        if (next != current)
            proc_run(next);
    }
    local_intr_restore(intr_flag);
}
```

- 调度在关中断临界区完成，保证 current/页表/上下文一致；
- idleproc 从链表头开始，普通线程从下一个位置开始，实现 Round-Robin；
- 找不到可运行线程时回到 idleproc。

#### 3. proc_run

```c
void proc_run(struct proc_struct *proc)
{
    if (proc == current) return;

    bool intr_flag;
    struct proc_struct *prev = current;

    local_intr_save(intr_flag);
    {
        current = proc;
        write_csr(satp, 0x8000000000000000 |
                            (proc->pgdir >> RISCV_PGSHIFT));
        flush_tlb();
        switch_to(&(prev->context), &(proc->context));
    }
    local_intr_restore(intr_flag);
}
```

- 更新 current；
- 写 satp 切换页表（Sv39 模式位 + PPN）；
- 刷新 TLB；
- `switch_to` 完成寄存器上下文迁移。

#### 4. switch_to

```asm
switch_to:
    sd ra, 0*8(a0)
    sd sp, 1*8(a0)
    sd s0, 2*8(a0)
    ...
    sd s11, 13*8(a0)

    ld ra, 0*8(a1)
    ld sp, 1*8(a1)
    ld s0, 2*8(a1)
    ...
    ld s11, 13*8(a1)
    ret
```

只保存/恢复被调用者保存寄存器（ra、sp、s0~s11），这正是 `struct context` 的内容。

#### 5. 首次运行链路

```
switch_to 恢复 context.ra = forkret
        ↓
forkret 调用 forkrets(current->tf)
        ↓
forkrets: sp = tf; j __trapret
        ↓
__trapret: RESTORE_ALL; sret
        ↓
sepc = kernel_thread_entry
        ↓
kernel_thread_entry:
    a0 = s1
    jalr s0
        ↓
fn(arg)
```

---

### lab2 / lab3 代码复用

按指导书要求，lab4 中：

- `kern/mm/pmm.c` 的 `//lab2` 位置直接使用 lab2 的 `page_init()`；
- `kern/mm` 使用 lab2 的 `default_pmm.c`、`best_fit_pmm.c/h`；
- `kern/trap/trap.c` 与 `trapentry.S` 的 `//lab3` 位置直接使用 lab3 的 `RESTORE_ALL`、`__alltraps`、`interrupt_handler()`、`exception_handler()`；
- lab4 只需补 `page_insert/page_remove`、进程创建和调度。

---

### 扩展练习

#### 1. `local_intr_save / local_intr_restore` 如何实现开关中断

```c
static inline bool __intr_save(void) {
    if (read_csr(sstatus) & SSTATUS_SIE) {
        intr_disable();
        return 1;
    }
    return 0;
}

static inline void __intr_restore(bool flag) {
    if (flag) intr_enable();
}

#define local_intr_save(x) do { x = __intr_save(); } while (0)
#define local_intr_restore(x) __intr_restore(x);
```

`__intr_save` 先读 `sstatus.SIE` 记录原状态，再关中断；`__intr_restore` 只在原状态为开时才重新打开。

这样做的原因是支持嵌套：如果外层已经关中断，内层恢复时不能无条件打开，否则会破坏外层临界区。

#### 2. `get_pte()` 两段相似代码与 Sv32/Sv39/Sv48

`get_pte()` 的两段代码分别处理 PDX1、PDX0 两级：

1. 用当前级索引定位页表项；
2. 检查 PTE_V；
3. 无效则分配页表页并写 PTE；
4. 用 PTE 中的物理页号进入下一级。

Sv32（2 级，每级 10 位）、Sv39（3 级，每级 9 位）、Sv48（4 级，每级 9 位）都是同一套多级页表算法，只是级数和索引位数不同，所以每一级的代码天然相似。若写成通用循环，可以把“级数”作为参数，逐级执行同样的步骤。

#### 3. `get_pte()` 查找与分配是否应拆开

**现状**：用 `create` 参数控制是否分配，把查找和分配合在一起。

**优点**：调用方便，`page_insert` 一步完成；对上层隐藏多级页表细节。

**缺点**：职责不单一；有副作用；失败处理复杂；只读路径必须显式传 `create=0`，容易误用；不利于单独测试。

**更好的设计**：拆成 `walk_pgdir()`（只查找）和 `alloc_pte()`（查找并分配），`page_insert` 调后者，`get_page` 调前者。

**结论**：拆开更清晰、更安全；当前 `create` 参数是一种折中。

---

## 五、提示词设计与 AI 协作过程

### 5.1 四段式框架

本实验继续使用 `[PROMPT]` / `[RELY]` / `[GUARANTEE]` / `[SPECIFICATION]`：

- `[PROMPT]`：目标文件、任务、操作约束、输出要求；
- `[RELY]`：相关结构体、宏、已有函数、全局变量；
- `[GUARANTEE]`：必须实现的函数签名；
- `[SPECIFICATION]`：Pre-Condition / Post-Condition + Case。

### 5.2 spec 是怎么写的

**页操作**：重点写清三种映射情况（未映射、同页重映射、不同页覆盖），以及幂等删除和 TLB 失效。

**进程创建**：重点写清 PCB 每个字段的初值、idleproc 的特殊性、do_fork 的七步与失败清理、copy_thread 的栈顶 trapframe 布局、首次运行链路。

**调度**：重点写清关中断临界区、Round-Robin 起点、idleproc 兜底、satp 切换必须使用 Sv39 格式。

### 5.3 功能模块一的完整 prompt

````markdown
[PROMPT]
**任务**：修改 kern/mm/pmm.c，实现 page_insert() 与 page_remove()。

**操作要求**：只能补全 `LAB4 function1` 标记处，不得修改 get_pte()、tlb_invalidate()。

**输出要求**：make 通过，test_lab4_pmm_basic() 通过。

[RELY]
pte_t *get_pte(pde_t *pgdir, uintptr_t la, bool create);
void tlb_invalidate(pde_t *pgdir, uintptr_t la);
struct Page *pte2page(pte_t pte);
page_ref_inc / page_ref_dec / page_ref / free_page
pte_create(ppn, type)
PTE_V / PTE_R / PTE_W / PTE_U
E_NO_MEM

[GUARANTEE]
int page_insert(pde_t *pgdir, struct Page *page, uintptr_t la, uint32_t perm);
void page_remove(pde_t *pgdir, uintptr_t la);

[SPECIFICATION]
page_insert:
  Case 1: get_pte 失败 → -E_NO_MEM；
  Case 2: 同页重映射 → 引用计数只加一次；
  Case 3: 不同页覆盖 → 先 page_remove 旧映射；
  Case 4: 未映射 → 写 PTE。
  最后设置 PTE_V|perm 并 tlb_invalidate。

page_remove:
  Case 1: 无映射 → 安静返回；
  Case 2: 有映射 → 减引用计数，为 0 时 free_page，清 PTE，失效 TLB。

Requirements: page_remove 必须幂等。
````

### 5.4 功能模块二的完整 prompt

````markdown
[PROMPT]
**任务**：修改 kern/process/proc.c，实现 alloc_proc、proc_init、kernel_thread、do_fork、copy_thread、copy_mm。

**操作要求**：只能补全 `LAB4 function2` 标记处，不得修改已有辅助函数。

**输出要求**：make 通过，test_lab4_process_create() 通过。

[RELY]
struct proc_struct / struct context / struct trapframe
proc_list / hash_list / idleproc / initproc / current / nr_process
kmalloc / kfree / memset
alloc_pages / free_pages
bootstack / boot_pgdir_pa
set_proc_name / find_proc / get_pid / wakeup_proc
list_init / list_add
kernel_thread_entry / forkret / forkrets
read_csr(sstatus) / SSTATUS_SPP / SSTATUS_SPIE / SSTATUS_SIE
KSTACKSIZE / CLONE_VM

[GUARANTEE]
static struct proc_struct *alloc_proc(void);
void proc_init(void);
int kernel_thread(int (*fn)(void *), void *arg, uint32_t clone_flags);
int do_fork(uint32_t clone_flags, uintptr_t stack, struct trapframe *tf);
static void copy_thread(struct proc_struct *proc, uintptr_t esp, struct trapframe *tf);
static int copy_mm(uint32_t clone_flags, struct proc_struct *proc);

[SPECIFICATION]
alloc_proc: state=UNINIT, pid=-1, 其余字段清零, pgdir=boot_pgdir_pa。
proc_init: 初始化链表；idleproc pid=0、RUNNABLE、kstack=bootstack、need_resched=1；
           current=idleproc；kernel_thread 创建 initproc，pid=1、name="init"。
kernel_thread: tf.gpr.s0=fn, s1=arg, epc=kernel_thread_entry,
               status 设 SPP/SPIE、清 SIE；do_fork(CLONE_VM,0,&tf)。
do_fork: alloc_proc → setup_kstack → copy_mm → copy_thread →
         get_pid/hash_proc/list_add → wakeup_proc → 返回 pid；失败清理。
copy_thread: tf 放在 kstack+KSTACKSIZE 下方；gpr.sp=tf；context.ra=forkret，
             context.sp=tf。
copy_mm: current->mm==NULL 时 proc->mm=NULL 返回 0。
````

### 5.5 功能模块三的完整 prompt

````markdown
[PROMPT]
**任务**：实现 cpu_idle、schedule、proc_run、switch_to。

**操作要求**：只能补全 `LAB4 function3` 标记处，不得修改签名。

**输出要求**：make 通过，test_lab4_schedule() 通过。

[RELY]
struct proc_struct / struct context
proc_list / current / idleproc / need_resched / runs / PROC_RUNNABLE
list_next / le2proc
local_intr_save / local_intr_restore
write_csr(satp) / RISCV_PGSHIFT / flush_tlb
forkret / forkrets / __trapret

[GUARANTEE]
void cpu_idle(void);
void schedule(void);
void proc_run(struct proc_struct *proc);
void switch_to(struct context *from, struct context *to);

[SPECIFICATION]
cpu_idle: while(1) { if (need_resched) schedule(); }
schedule: 关中断；need_resched=0；
          idleproc 从链表头、普通线程从下一个开始找 RUNNABLE；
          找不到选 idleproc；runs++；next != current 则 proc_run。
proc_run: 关中断；current=proc；写 satp（Sv39 + pgdir>>12）；flush_tlb；
          switch_to(prev, proc)。
switch_to: 保存/恢复 ra、sp、s0~s11。
````

### 5.6 生成过程中遇到的问题与解决

**问题 1：lab4 的 `default_pmm.c` 引用了不存在的 `best_fit_pmm.h`。**

lab4 包里的 `default_pmm.c` 有 `#include <best_fit_pmm.h>`，但 `kern/mm` 下没有这个头文件，直接编译会失败。按指导书“复用 lab2 代码”的要求，把 lab2 的 `best_fit_pmm.c/h` 复制进 lab4，并用 lab2 的完整 `default_pmm.c` 替换 lab4 中的半成品。

**问题 2：首次编译找不到交叉编译器。**

在非交互式 shell 中 `make` 没有加载 `~/.bashrc`，`riscv64-unknown-elf-gcc` 不在 PATH。使用会加载环境变量的 shell 或先 `source ~/.bashrc` 即可。

**问题 3：测试里的函数指针类型不一致。**

`test_lab4.c` 用 `void (*)(void *)` 调用 `kernel_thread(int (*)(void *), ...)`，编译器给出警告，但 ABI 上一致，不影响运行；这是测试框架自身的写法，不修改。

---

## 六、测试与验证

评分分三个用例：

### 测试一：PMM（10 分）

验证 `page_insert` / `page_remove`：

- 基本映射与引用计数；
- 同页重映射不重复计数；
- 不同页覆盖时旧页释放；
- 重复 `page_remove` 幂等；
- 空闲页数最终恢复。

结果：`[Test PMM] PASS`

### 测试二：进程创建（10 分）

在 `proc_init` 末尾注入，检查：

- `current == idleproc`；
- idleproc：pid=0、RUNNABLE、kstack=bootstack、parent/mm/tf 为 NULL、runs=0、flags=0、context.ra=0；
- initproc：pid=1、RUNNABLE、parent=idleproc、mm=NULL、context.ra/sp 非 0。

结果：`[Test Process Create] PASS`

### 测试三：调度（10 分）

在 `init_main` 入口创建两个测试线程，反复调度，检查两个线程都运行过；同时检查 initproc 输出：

```
this initproc, pid = 1, name = "init"
To U: "Hello world!!".
To U: "en.., Bye, Bye. :)"
```

结果：`[Test Schedule] PASS`

### 总评分

![make grade 评分结果](images/02_make_grade.png)

```
Total Score: 30/30
```

### 运行效果

![QEMU 运行输出](images/01_make_qemu.png)

---

## 七、实验总结与收获

### 对操作系统的理解

**1. 本实验中重要的知识点，及其与 OS 原理中知识点的对应关系**

1. **页表映射维护**，对应 OS 原理中的“虚拟内存管理”。原理上页表项、引用计数和 TLB 必须同步；本实验的 `page_insert/page_remove` 是最小实现。
2. **PCB 与进程表**，对应 OS 原理中的“进程控制块与进程队列”。`proc_list` 是就绪队列的基础，`hash_list` 用于按 pid 查找。
3. **内核栈与 trapframe**，对应 OS 原理中的“进程上下文”。每个线程有自己的内核栈，trapframe 保存首次运行现场。
4. **fork 与首次运行**，对应 OS 原理中的“进程创建”。`do_fork` 复制资源、登记 PCB、构造返回现场。
5. **调度与上下文切换**，对应 OS 原理中的“进程调度与上下文切换”。`schedule` 选线程，`proc_run` 切页表，`switch_to` 保存/恢复寄存器。

**2. OS 原理中重要、但在本实验中未对应上的知识点**

1. 用户态进程与特权级切换（本实验只有内核线程）；
2. 进程退出与资源回收（`do_exit` 仍是 panic）；
3. 进程等待、父子关系维护（`do_wait` 未实现）；
4. 时间片轮转与优先级调度（本实验是简单 FIFO/RR，没有时间片）；
5. 多核调度与 IPI；
6. 用户地址空间复制（`copy_mm` 仅占位）。

### AI 协作开发的经验

1. **复用前先确认依赖文件齐全**。lab4 的 `default_pmm.c` 引用了 `best_fit_pmm.h`，但包里没有；通过对照 lab2 成品才发现需要把 `best_fit_pmm.c/h` 一起带过来。
2. **spec 要写清资源的生命周期**。`page_insert` 的同页重映射、`do_fork` 的失败清理、`copy_thread` 的栈顶布局，都是容易漏掉的细节。
3. **用测试用例反推约束**。`test_lab4_process_create` 明确检查了 idleproc 的每个字段，提示词里就必须把字段初值写全。
4. **AI 负责写，人负责验证**。代码经过 `make`、`make qemu`、`make grade` 三重验证，最终 30/30。
