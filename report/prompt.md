# lab4 提示词汇总

> 本文件按实验指导书要求的四段式结构（[PROMPT] / [RELY] / [GUARANTEE] / [SPECIFICATION]）记录 lab4 使用的提示词。

---

## 零、复用 lab2 / lab3 的提示词

lab4 依赖实验 2/3。`kern/mm/pmm.c` 的 `//lab2` 位置直接使用 lab2 中已经验证过的 `page_init()`；`kern/trap/trap.c` 与 `trapentry.S` 的 `//lab3` 位置直接使用 lab3 的 `RESTORE_ALL`、`__alltraps`、`interrupt_handler()`、`exception_handler()`，不重新设计提示词。

---

## 一、功能模块一：虚拟内存页操作

````markdown
[PROMPT]
**任务**：修改 kern/mm/pmm.c，实现 page_insert() 与 page_remove()，完成线性地址到物理页的映射建立与撤销。

**操作要求**：你必须在项目中修改实际文件，而不是只展示代码。只能补全 `LAB4 function1` 标记处，不得修改 get_pte()、tlb_invalidate() 等已有函数。

**输出要求**：直接修改文件，保证 `make` 通过，并使 `test_lab4_pmm_basic()` 通过。

[RELY]
pte_t *get_pte(pde_t *pgdir, uintptr_t la, bool create);
void tlb_invalidate(pde_t *pgdir, uintptr_t la);
struct Page *pte2page(pte_t pte);
int page_ref_inc(struct Page *page);
int page_ref_dec(struct Page *page);
int page_ref(struct Page *page);
void set_page_ref(struct Page *page, int val);
void free_page(struct Page *page);
pte_t pte_create(uintptr_t ppn, int type);
#define PTE_V / PTE_R / PTE_W / PTE_U
#define E_NO_MEM 4

[GUARANTEE]
int page_insert(pde_t *pgdir, struct Page *page, uintptr_t la, uint32_t perm);
void page_remove(pde_t *pgdir, uintptr_t la);

[SPECIFICATION]
## page_insert
**Pre-Condition**: pgdir 是页目录，page 是待映射的物理页，la 是线性地址。
**Post-Condition**: la 稳定映射到 page，权限为 perm；page 的引用计数正确；TLB 已失效。

  **Case 1**: get_pte(...,1) 返回 NULL（内存不足），返回 -E_NO_MEM，不改变任何映射。
  **Case 2**: la 原来映射到同一 page，引用计数只加一次（不能重复加）。
  **Case 3**: la 原来映射到其他 page，先撤销旧映射并减少旧页引用计数，再建立新映射。
  **Case 4**: la 原本未映射，直接写入页表项并增加引用计数。

**Requirements**: 页表项必须包含 PTE_V；更新后调用 tlb_invalidate(pgdir, la)。

## page_remove
**Pre-Condition**: pgdir 是页目录，la 是线性地址。
**Post-Condition**: 若存在有效映射，则清除页表项、减少物理页引用计数，引用计数为 0 时释放页面，并使 TLB 失效。

  **Case 1**: la 没有有效映射（get_pte 返回 NULL 或 PTE_V 为 0），安静返回，不报错。
  **Case 2**: 存在有效映射，执行删除与引用计数维护。

**Requirements**: page_remove 必须幂等，重复调用不能重复释放。
````

---

## 二、功能模块二：进程创建与初始化

````markdown
[PROMPT]
**任务**：修改 kern/process/proc.c，实现 alloc_proc、proc_init、kernel_thread、do_fork、copy_thread、copy_mm，使系统能够创建 idleproc 和 initproc。

**操作要求**：你必须在项目中修改实际文件，而不是只展示代码。只能补全 `LAB4 function2` 标记处，不得修改 struct proc_struct、get_pid、setup_kstack 等已有接口。

**输出要求**：保证 `make` 通过，并使 `test_lab4_process_create()` 通过。

[RELY]
struct proc_struct { state, pid, runs, kstack, need_resched,
                     parent, mm, context, tf, pgdir, flags, name,
                     list_link, hash_link };
struct context { ra, sp, s0..s11 };
struct trapframe { gpr, status, epc, badvaddr, cause };
proc_list / hash_list / idleproc / initproc / current / nr_process
kmalloc / kfree / memset / memcpy
alloc_pages / free_pages / page2kva / kva2page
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
## alloc_proc
**Post-Condition**: 返回一块清零且字段合法的 PCB：state=PROC_UNINIT、pid=-1、kstack=0、need_resched=0、parent=NULL、mm=NULL、context 全 0、tf=NULL、pgdir=boot_pgdir_pa、flags=0、name 全 0。

## proc_init
**Post-Condition**: proc_list 与 hash_list 初始化；idleproc 的 pid=0、state=PROC_RUNNABLE、kstack=bootstack、need_resched=1、name="idle"；current=idleproc；通过 kernel_thread 创建 initproc，pid=1、name="init"、parent=idleproc。

## kernel_thread
**Post-Condition**: 构造 trapframe 模板：gpr.s0=fn、gpr.s1=arg、epc=kernel_thread_entry、status 设置 SPP/SPIE 并清除 SIE；调用 do_fork(clone_flags|CLONE_VM, 0, &tf)。

## do_fork
**Post-Condition**: 依次 alloc_proc、setup_kstack、copy_mm、copy_thread、分配 pid、加入 hash_list 与 proc_list、wakeup_proc，返回新 pid；任一步失败要释放已占用资源。

## copy_thread
**Post-Condition**: 在新内核栈顶放置 trapframe；tf->gpr.sp = (esp==0)? tf : esp；context.ra=forkret；context.sp=tf。

## copy_mm
**Post-Condition**: 当前实验为内核线程，current->mm 为 NULL，故 proc->mm=NULL 并返回 0；非 NULL 情况返回错误。

**Requirements**: PCB 的字段顺序、链表挂接顺序和错误清理必须一致；不得修改已有辅助函数。
````

---

## 三、功能模块三：进程调度

````markdown
[PROMPT]
**任务**：修改 kern/schedule/sched.c、kern/process/proc.c、kern/process/switch.S，实现 cpu_idle、schedule、proc_run、switch_to。

**操作要求**：你必须在项目中修改实际文件，而不是只展示代码。只补全 `LAB4 function3` 标记处，不得修改 proc_list、struct context、proc_run 的签名。

**输出要求**：保证 `make` 通过，并使 `test_lab4_schedule()` 通过。

[RELY]
struct proc_struct / struct context
proc_list / current / idleproc / need_resched / runs / PROC_RUNNABLE
list_next / le2proc
local_intr_save / local_intr_restore
write_csr(satp, ...) / RISCV_PGSHIFT / flush_tlb
boot_pgdir_pa / proc->pgdir
forkret / forkrets / __trapret

[GUARANTEE]
void cpu_idle(void);
void schedule(void);
void proc_run(struct proc_struct *proc);
void switch_to(struct context *from, struct context *to);

[SPECIFICATION]
## cpu_idle
**Post-Condition**: 无限循环；current->need_resched 为真时调用 schedule()。

## schedule
**Post-Condition**: 在关中断临界区内：current->need_resched=0；从 current 的下一个位置（idleproc 则从链表头）查找第一个 PROC_RUNNABLE；找不到则选 idleproc；runs++；若 next != current 则 proc_run(next)。

## proc_run
**Post-Condition**: 在关中断临界区内：current=proc；写 satp 切换到 proc->pgdir（Sv39 模式位 + PPN）；flush_tlb；switch_to(&prev->context, &proc->context)。

## switch_to
**Post-Condition**: 保存 from 的 ra、sp、s0~s11 到 struct context；从 to 恢复 ra、sp、s0~s11；ret 返回。

**Requirements**: 调度与切换必须在关中断临界区内完成；satp 必须使用 Sv39 格式，不能使用 lsatp()。
````

---

## 四、扩展练习（无代码，报告回答）

1. `local_intr_save/local_intr_restore` 如何实现开关中断；
2. `get_pte()` 两段相似代码与 Sv32/Sv39/Sv48 的关系；
3. `get_pte()` 查找与分配是否应拆开。

答案在报告“扩展练习”的一节里面。
