# lab3 提示词汇总

> 本文件按实验指导书要求的四段式结构（[PROMPT] / [RELY] / [GUARANTEE] / [SPECIFICATION]）记录 lab3 使用的提示词。

---

## 一、功能模块一：Trap 上下文恢复与 Trap 入口

````markdown
[PROMPT]
**任务**：修改 kern/trap/trapentry.S，补全 RESTORE_ALL 宏和 __alltraps 入口，使内核形成完整的“Trap 进入 → 保存上下文 → C 语言处理 → 恢复上下文 → sret 返回”闭环。

**操作要求**：你必须在项目中修改实际文件，而不是只展示代码。只能补全标有 `lab3 function1` 的位置，不得修改 SAVE_ALL、struct trapframe 和 trap() 的函数签名。

**输出要求**：直接修改文件，保证 `make` 可以通过编译，并在 QEMU 中能够正常处理断点异常并返回。

[RELY]
// libs/riscv.h
#define REGBYTES (1 << LOG_REGBYTES)   // 64 位下为 8
#define STORE sd
#define LOAD  ld

// kern/trap/trap.h
struct pushregs {
    uintptr_t zero, ra, sp, gp, tp;      // x0..x4
    uintptr_t t0, t1, t2;                // x5..x7
    uintptr_t s0, s1;                    // x8..x9
    uintptr_t a0..a7;                    // x10..x17
    uintptr_t s2..s11;                   // x18..x27
    uintptr_t t3..t6;                    // x28..x31
};
struct trapframe {
    struct pushregs gpr;   // 32 个通用寄存器
    uintptr_t status;      // 偏移 32*8
    uintptr_t epc;         // 偏移 33*8
    uintptr_t badvaddr;    // 偏移 34*8
    uintptr_t cause;       // 偏移 35*8
};

// 已提供的 SAVE_ALL 布局
// 0..31 : x0..x31
// 32    : sstatus
// 33    : sepc
// 34    : sbadaddr
// 35    : scause
// 特殊点：x2(sp) 保存的是进入 Trap 前的 sp，位置在 2*REGBYTES

// 可用的 C 接口与符号
void trap(struct trapframe *tf);
__trapret:
    RESTORE_ALL
    sret

[GUARANTEE]
必须实现或修改：
```asm
.macro RESTORE_ALL
    ...
.endm

__alltraps:
    SAVE_ALL
    ...
```

你可以根据需要添加：
- 宏内部的临时寄存器使用
- 必要的注释

[SPECIFICATION]
## RESTORE_ALL
**Pre-Condition**: sp 指向 SAVE_ALL 建立好的 trapframe，共 36 个 8 字节槽位。
**Post-Condition**: sstatus 与 sepc 从 trapframe 恢复；除 sp 外的通用寄存器恢复为 Trap 发生前的值；最后 sp 恢复为 Trap 发生前的值，随后由 __trapret 执行 sret。

  **Case 1**: 先用临时寄存器（如 t0）从 32*REGBYTES(sp) 读 sstatus 并写回 CSR，再从 33*REGBYTES(sp) 读 sepc。
  **Case 2**: 恢复 x1、x3..x31；x2(sp) 必须最后恢复，因为之前的 LOAD 都以 sp 为基址。
  **Case 3**: 不得恢复 x0（恒为 0），不得写只读的 sbadaddr。

**Requirements**:
- RESTORE_ALL 必须与 SAVE_ALL 的槽位一一对应；
- 不能假设所有寄存器恢复方式相同，尤其是 x2(sp)；
- RESTORE_ALL 内部不要执行 sret，sret 由 __trapret 统一执行。

## __alltraps
**Pre-Condition**: Trap 发生时 CPU 跳转到 stvec 指向的 __alltraps。
**Post-Condition**: SAVE_ALL 保存上下文后，把当前 trapframe 的地址按 RISC-V 调用约定放入 a0，调用 trap(tf)；trap 返回后 sp 仍指向同一个 trapframe，继续进入 __trapret。

  **Case 1**: 调用前执行 `mv a0, sp`，因为 sp 正是 trapframe 首地址。
  **Case 2**: 使用 `call trap`（jal）跳转，保证返回地址写入 ra；trap 返回后 ra 会被 RESTORE_ALL 覆盖为原值。

**Requirements**:
- 不修改 SAVE_ALL、struct trapframe、trap() 的签名；
- 调用 trap 前后 sp 必须保持一致。
````

---

## 二、功能模块二：中断与异常处理

````markdown
[PROMPT]
**任务**：修改 kern/trap/trap.c，实现 interrupt_handler() 与 exception_handler()，完成时钟中断、软件中断、非法指令异常、断点异常以及未知 Trap 的处理。

**操作要求**：你必须在项目中修改实际文件，而不是只展示代码。只能补全 `lab3 function2` 标记处，不得修改 trap_dispatch()、trap() 以及其它已有函数的签名。

**输出要求**：直接修改文件，保证 `make` 通过，并使 `make grade` 输出 100/100。

[RELY]
// kern/trap/trap.h
struct trapframe {
    struct pushregs gpr;
    uintptr_t status;
    uintptr_t epc;
    uintptr_t badvaddr;
    uintptr_t cause;
};

// libs/riscv.h
#define IRQ_S_SOFT   1
#define IRQ_S_TIMER  5
#define IRQ_S_EXT    9
#define CAUSE_ILLEGAL_INSTRUCTION 0x2
#define CAUSE_BREAKPOINT          0x3

// kern/driver/clock.h
extern volatile size_t ticks;
void clock_set_next_event(void);

// libs/sbi.h
void sbi_shutdown(void);

// kern/trap/trap.c 已有
#define TICK_NUM 100
static void print_ticks(void);
void print_trapframe(struct trapframe *tf);

[GUARANTEE]
必须实现或修改：
```c
void interrupt_handler(struct trapframe *tf);
void exception_handler(struct trapframe *tf);
```

你可以根据需要添加：
- static 辅助函数
- 模块内部宏（如 SHUTDOWN_AFTER）

[SPECIFICATION]
## interrupt_handler
**Pre-Condition**: tf->cause 的最高位为 1，表示中断；其余位为中断编号。
**Post-Condition**: 根据中断类型完成处理，返回后由统一 Trap 返回流程恢复上下文。

  **Case 1（IRQ_S_TIMER）**: 调用 clock_set_next_event() 设置下一次时钟事件；ticks 加一；当 ticks 是 TICK_NUM 的整数倍时调用 print_ticks()；累计输出达到 SHUTDOWN_AFTER 次后调用 sbi_shutdown()。
  **Case 2（IRQ_S_SOFT）**: 输出 `Supervisor software interrupt`。
  **Case 3（IRQ_S_EXT）**: 输出 `Supervisor external interrupt`。
  **Case 4（其它）**: 输出 `Unknown interrupt: cause <编号>`，并调用 print_trapframe(tf) 兜底。

**Requirements**:
- 必须先重新设置下一次时钟事件，否则只会收到一次时钟中断；
- ticks 每收到一次时钟中断必须且只能加一；
- 不得修改 trap_dispatch() 和 trap()。

## exception_handler
**Pre-Condition**: tf->cause 为异常编号，tf->epc 为触发异常的指令地址。
**Post-Condition**: 处理完异常后调整 tf->epc，使 sret 返回时不会重复执行同一条异常指令。

  **Case 1（CAUSE_ILLEGAL_INSTRUCTION）**: 输出 `Illegal instruction at 0x<epc>`；根据指令长度把 epc 增加 2 或 4。
  **Case 2（CAUSE_BREAKPOINT）**: 输出 `Breakpoint at 0x<epc>`；根据指令长度把 epc 增加 2 或 4。
  **Case 3（其它）**: 调用 print_trapframe(tf) 输出完整 Trap frame。

**Requirements**:
- 指令长度必须根据 RISC-V 编码判断：低 2 位为 0b11 表示 4 字节，否则为 2 字节压缩指令；
- 不得假定所有异常都固定增加 4；
- 不得修改函数签名。
````

---

## 三、lab2 代码移植

lab3 依赖 lab2。`kern/mm/pmm.c` 与 `kern/mm/best_fit_pmm.c` 中标有 `//lab2` 的位置，直接复用 lab2 已通过 20/20 的 `page_init()` 与 Best-Fit 实现，不重新设计提示词。
