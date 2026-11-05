# 实验报告

## 实验基本信息

| 项目 | 内容 |
|------|------|
| **实验名称** | Lab 3: 断，都可以断（中断与异常） |
| **小组成员** | 2513871-吴君瑶、2514108-闫子浚、2513273-陈睿鹏 |
| **完成日期** | 2026-11-05 |

### 小组分工

练习如何分工？

| 成员 | 负责的练习/模块 |
|------|----------------|
| 2513871-吴君瑶 | 功能模块一：`RESTORE_ALL` 与 `__alltraps`；报告统稿 |
| 2514108-闫子浚 | 功能模块二：`interrupt_handler()` 与 `exception_handler()` |
| 2513273-陈睿鹏 | lab2 代码移植、编译运行、评分验证与截图整理 |

实验报告如何分工？

本实验报告由全组共同完成：2513871-吴君瑶 负责 Trap 上下文部分与报告统稿；2514108-闫子浚 负责中断与异常处理部分；2513273-陈睿鹏 负责代码移植、测试与截图；最后由三人共同校对。

---

## 一、实验目的

本实验的主要目的是：

1. 理解 Trap 发生时处理器状态是如何被保存的，以及如何从 Trap frame 中恢复；
2. 掌握 RISC-V 的函数调用约定和 Trap 返回机制（`sret`）；
3. 理解中断与异常的分类方式，能够根据 `scause` 分发到不同的处理函数；
4. 掌握时钟中断的“重新设置下一次事件”机制，理解连续时钟中断的实现方式；
5. 掌握非法指令与断点异常的返回地址修正方法，避免重复执行异常指令。

---

## 二、实验环境

| 项目 | 内容 |
|------|------|
| 主机环境 | Windows 11 + WSL2（Ubuntu） |
| 交叉编译器 | `riscv64-unknown-elf-gcc` 10.2.0 |
| 调试器 | `riscv64-unknown-elf-gdb` 10.1.0 |
| 模拟器 | QEMU 4.1.1 |
| 目标机器 | QEMU Virt Machine（RV64ACDFIMSU） |
| 代码目录 | `~/oslab/labcodes/lab3` |

你们使用的 AI 工具

| 成员 | AI 编程工具 | 底层模型 | 备注 |
|------|------------|---------|------|
| 2513871-吴君瑶 | Claude Code、Codex | DeepSeek API、Codex | 使用 cc-switch 管理 API 配置 |
| 2514108-闫子浚 | Claude Code | Claude Code | |
| 2513273-陈睿鹏 | Claude Code | Claude Code | |

---

## 三、实验整体逻辑分析

### 2.1 本章节的逻辑主线

lab1 让内核能跑起来，lab2 让内核能管理物理内存。lab3 要解决的是：**当 CPU 被中断或异常打断时，内核如何保存现场、处理事件，再原样恢复现场继续执行。**

整章围绕一条闭环展开：

```
Trap 发生（中断/异常）
        ↓
CPU 跳到 stvec 指向的 __alltraps
        ↓
SAVE_ALL：把 32 个通用寄存器和 4 个 CSR 保存到内核栈上的 trapframe
        ↓
__alltraps 把 trapframe 地址作为参数调用 trap(tf)
        ↓
trap_dispatch：根据 cause 最高位区分中断/异常
        ↓
interrupt_handler / exception_handler 处理
        ↓
返回 __trapret
        ↓
RESTORE_ALL：从 trapframe 恢复寄存器和 CSR
        ↓
sret：回到被打断的指令继续执行
```

### 2.2 功能的逐步实现

1. **初始化 Trap 入口**：`idt_init()` 把 `sscratch` 置 0，把 `__alltraps` 的地址写入 `stvec`。
2. **建立 Trap frame**：`SAVE_ALL` 已经在框架中提供，负责把现场保存到栈上。
3. **恢复 Trap frame**：本实验补全 `RESTORE_ALL`，与 `SAVE_ALL` 严格对应。
4. **连接汇编与 C**：`__alltraps` 把 `sp`（trapframe 首地址）放进 `a0`，调用 `trap(tf)`。
5. **分类处理**：`trap_dispatch()` 根据 `cause` 最高位区分中断与异常。
6. **实现处理函数**：`interrupt_handler()` 处理时钟/软件/外部中断，`exception_handler()` 处理非法指令、断点及其他异常。
7. **时钟中断闭环**：每次时钟中断都重新设置下一次事件，`ticks` 累加，每 100 次输出一次 `100 ticks`。

---

## 四、实验内容与实现

### 功能模块一：Trap 上下文恢复与 Trap 入口

**负责人：** 2513871-吴君瑶

#### 1. Trap frame 布局

`struct trapframe` 共 36 个 8 字节槽位（288 字节）：

```
偏移 0*8   ~ 31*8   : x0 ~ x31
偏移 32*8           : sstatus
偏移 33*8           : sepc
偏移 34*8           : sbadaddr
偏移 35*8           : scause
```

`SAVE_ALL` 的实现要点：

1. `csrw sscratch, sp` 保存进入 Trap 前的 sp；
2. `addi sp, sp, -36*8` 在栈上开 trapframe；
3. 保存 x0、x1、x3~x31（**x2 不在这里保存**）；
4. `csrrw s0, sscratch, x0` 把旧 sp 取出放进 s0，同时把 sscratch 清零（用于判断递归异常）；
5. 保存 sstatus、sepc、sbadaddr、scause；
6. 把 s0 存到 `2*REGBYTES(sp)`，即 x2 的位置。

**关键点：x2(sp) 的保存方式与其他寄存器不同**，它是通过 sscratch 中转的，所以恢复时也必须单独处理。

#### 2. RESTORE_ALL 的实现

```asm
.macro RESTORE_ALL
    # 先恢复 sstatus / sepc
    LOAD t0, 32*REGBYTES(sp)
    csrw sstatus, t0
    LOAD t0, 33*REGBYTES(sp)
    csrw sepc, t0

    # 恢复 x1、x3~x31
    LOAD x1, 1*REGBYTES(sp)
    ...
    LOAD x31, 31*REGBYTES(sp)

    # x2(sp) 必须最后恢复
    LOAD x2, 2*REGBYTES(sp)
.endm
```

设计要点：

- 用 `t0` 作为 CSR 的临时中转；
- `sstatus`、`sepc` 必须先恢复；
- `x2` 必须放在最后，因为前面所有 `LOAD` 都以 `sp` 为基址，一旦先恢复 sp，就再也找不到 trapframe；
- 不恢复 `x0`（恒为 0），也不写只读的 `sbadaddr`。

#### 3. __alltraps 的实现

```asm
__alltraps:
    SAVE_ALL
    mv a0, sp
    call trap
```

- `SAVE_ALL` 之后，`sp` 正好指向 trapframe 的首地址；
- RISC-V 调用约定第一个参数放在 `a0`，所以 `mv a0, sp`；
- `call trap` 会把返回地址写入 `ra`；
- `trap()` 返回后，`sp` 仍然是 trapframe 首地址（被调用者负责保存/恢复 sp），于是自然落入 `__trapret`。

`__trapret` 执行 `RESTORE_ALL` 后，用 `sret` 返回，`sepc` 决定回到哪条指令。

![RESTORE_ALL 实现](images/03_trapentry_code.png)

---

### 功能模块二：中断与异常处理

**负责人：** 2514108-闫子浚

#### 1. 中断与异常的区分

`trap_dispatch()` 判断 `(intptr_t)tf->cause < 0`：

- 最高位为 1 → 负 → 中断 → `interrupt_handler()`
- 最高位为 0 → 正 → 异常 → `exception_handler()`

#### 2. interrupt_handler

```c
void interrupt_handler(struct trapframe *tf) {
    uintptr_t cause = tf->cause & ~((uintptr_t)1 << 63);

    switch (cause) {
    case IRQ_S_TIMER:
        clock_set_next_event();   // 必须先重新设置下一次
        ticks ++;
        if (ticks % TICK_NUM == 0) {
            print_ticks();
            if (ticks / TICK_NUM >= SHUTDOWN_AFTER) {
                sbi_shutdown();
            }
        }
        break;
    case IRQ_S_SOFT:
        cprintf("Supervisor software interrupt\n");
        break;
    case IRQ_S_EXT:
        cprintf("Supervisor external interrupt\n");
        break;
    default:
        cprintf("Unknown interrupt: cause %d\n", (int)cause);
        print_trapframe(tf);
        break;
    }
}
```

关键点：

- **必须重新设置下一次时钟事件**，否则 OpenSBI 只触发一次，内核只收到一个 tick；
- `ticks` 每收到一次时钟中断加一；
- 每 `TICK_NUM = 100` 次输出一行 `100 ticks`；
- 累计 10 次输出（即 1000 个 tick）后调用 `sbi_shutdown()`。

#### 3. exception_handler

```c
static inline uintptr_t instruction_length(uintptr_t epc) {
    uint16_t insn = *(volatile uint16_t *)epc;
    return (insn & 0x3) == 0x3 ? 4 : 2;
}

void exception_handler(struct trapframe *tf) {
    switch (tf->cause) {
    case CAUSE_ILLEGAL_INSTRUCTION:
        cprintf("Illegal instruction at 0x%lx\n", tf->epc);
        tf->epc += instruction_length(tf->epc);
        break;
    case CAUSE_BREAKPOINT:
        cprintf("Breakpoint at 0x%lx\n", tf->epc);
        tf->epc += instruction_length(tf->epc);
        break;
    default:
        print_trapframe(tf);
        break;
    }
}
```

关键点：

- 异常返回前必须修正 `epc`，否则 `sret` 会再次执行同一条异常指令，形成死循环；
- RISC-V 指令可能是 4 字节，也可能是 2 字节压缩指令；通过低 2 位判断：
  - 低 2 位为 `0b11` → 4 字节；
  - 否则 → 2 字节。

---

### lab2 代码移植

lab3 依赖 lab2。`kern/mm/pmm.c` 中标有 `//lab2` 的位置补入了 lab2 的 `page_init()`，`kern/mm/best_fit_pmm.c` 中补入了 Best-Fit 实现，保证 lab3 能够完成物理内存初始化。

lab3 的运行日志中可以看到：

```
memory management: default_pmm_manager
physical memory map:
  memory: 0x0000000080000000, [0x0000000080000000, 0x0000000087ffffff].
check_alloc_page() succeeded!
```

---

## 五、提示词设计与 AI 协作过程

### 5.1 四段式框架

本实验按要求使用 `[PROMPT]` / `[RELY]` / `[GUARANTEE]` / `[SPECIFICATION]` 四段式：

- `[PROMPT]`：目标文件、任务目标、操作约束、输出要求；
- `[RELY]`：trapframe 布局、SAVE_ALL 的槽位关系、可用宏与函数；
- `[GUARANTEE]`：必须实现的宏、函数签名；
- `[SPECIFICATION]`：Pre-Condition / Post-Condition 与分情况说明。

### 5.2 spec 是怎么写的

**Trap 上下文模块**的 spec 重点写清了三件事：

1. trapframe 的 36 个槽位分别对应什么；
2. `RESTORE_ALL` 必须与 `SAVE_ALL` 一一对应；
3. **x2(sp) 必须最后恢复**，因为它同时是基址寄存器。

**中断异常模块**的 spec 重点写清了：

1. 中断/异常如何区分（cause 最高位）；
2. 时钟中断必须重新设置下一次事件；
3. 非法指令与断点异常必须修正 `epc`，且长度要按指令编码判断。

### 5.3 功能模块一的完整 prompt

````markdown
[PROMPT]
**任务**：修改 kern/trap/trapentry.S，补全 RESTORE_ALL 宏和 __alltraps 入口，使内核形成完整的“Trap 进入 → 保存上下文 → C 语言处理 → 恢复上下文 → sret 返回”闭环。

**操作要求**：你必须在项目中修改实际文件，而不是只展示代码。只能补全标有 `lab3 function1` 的位置，不得修改 SAVE_ALL、struct trapframe 和 trap() 的函数签名。

**输出要求**：直接修改文件，保证 `make` 可以通过编译，并在 QEMU 中能够正常处理断点异常并返回。

[RELY]
#define REGBYTES (1 << LOG_REGBYTES)   // 64 位下为 8
#define STORE sd
#define LOAD  ld

struct trapframe {
    struct pushregs gpr;   // 32 个通用寄存器
    uintptr_t status;      // 偏移 32*8
    uintptr_t epc;         // 偏移 33*8
    uintptr_t badvaddr;    // 偏移 34*8
    uintptr_t cause;       // 偏移 35*8
};

// SAVE_ALL 的布局：
// 0..31 : x0..x31
// 32    : sstatus
// 33    : sepc
// 34    : sbadaddr
// 35    : scause
// 特殊点：x2(sp) 的旧值保存在 2*REGBYTES(sp)

void trap(struct trapframe *tf);

[GUARANTEE]
.macro RESTORE_ALL
    ...
.endm

__alltraps:
    SAVE_ALL
    ...

[SPECIFICATION]
## RESTORE_ALL
**Pre-Condition**: sp 指向 SAVE_ALL 建立好的 trapframe。
**Post-Condition**: sstatus 与 sepc 从 trapframe 恢复；除 sp 外的通用寄存器恢复为 Trap 发生前的值；最后 sp 恢复为 Trap 发生前的值。

  **Case 1**: 用临时寄存器从 32*REGBYTES(sp) 读 sstatus 并写回。
  **Case 2**: 从 33*REGBYTES(sp) 读 sepc 并写回。
  **Case 3**: 恢复 x1、x3..x31；x2(sp) 最后恢复。

**Requirements**:
- 不得恢复 x0；
- 不得写只读的 sbadaddr；
- RESTORE_ALL 内不要执行 sret。

## __alltraps
**Pre-Condition**: Trap 发生时跳转到 __alltraps。
**Post-Condition**: SAVE_ALL 后把 trapframe 地址放入 a0，调用 trap(tf)；返回后 sp 不变，进入 __trapret。

  **Case 1**: `mv a0, sp`；
  **Case 2**: `call trap`；
  **Case 3**: 不得修改 SAVE_ALL 与函数签名。
````

### 5.4 功能模块二的完整 prompt

````markdown
[PROMPT]
**任务**：修改 kern/trap/trap.c，实现 interrupt_handler() 与 exception_handler()，完成时钟中断、软件中断、非法指令异常、断点异常以及未知 Trap 的处理。

**操作要求**：你必须在项目中修改实际文件，而不是只展示代码。只能补全 `lab3 function2` 标记处，不得修改 trap_dispatch()、trap() 以及其它已有函数的签名。

**输出要求**：直接修改文件，保证 `make` 通过，并使 `make grade` 输出 100/100。

[RELY]
#define IRQ_S_SOFT   1
#define IRQ_S_TIMER  5
#define IRQ_S_EXT    9
#define CAUSE_ILLEGAL_INSTRUCTION 0x2
#define CAUSE_BREAKPOINT          0x3

extern volatile size_t ticks;
void clock_set_next_event(void);
void sbi_shutdown(void);

#define TICK_NUM 100
static void print_ticks(void);
void print_trapframe(struct trapframe *tf);

[GUARANTEE]
void interrupt_handler(struct trapframe *tf);
void exception_handler(struct trapframe *tf);

[SPECIFICATION]
## interrupt_handler
**Pre-Condition**: tf->cause 最高位为 1。
**Post-Condition**: 按中断类型处理，返回后进入统一 Trap 返回流程。

  **Case 1（IRQ_S_TIMER）**: clock_set_next_event()；ticks++；每 TICK_NUM 次输出一次；累计达到 SHUTDOWN_AFTER 次后关机。
  **Case 2（IRQ_S_SOFT）**: 输出 Supervisor software interrupt。
  **Case 3（IRQ_S_EXT）**: 输出 Supervisor external interrupt。
  **Case 4（其它）**: 输出 Unknown interrupt: cause <编号>，并调用 print_trapframe(tf)。

**Requirements**:
- 必须先重新设置下一次时钟事件；
- ticks 每次中断只加一；
- 不得修改 trap_dispatch() 和 trap()。

## exception_handler
**Pre-Condition**: tf->cause 为异常编号。
**Post-Condition**: 修正 tf->epc，避免重复执行异常指令。

  **Case 1（非法指令）**: 输出 Illegal instruction at 0x<epc>，epc 增加 2 或 4。
  **Case 2（断点）**: 输出 Breakpoint at 0x<epc>，epc 增加 2 或 4。
  **Case 3（其它）**: 调用 print_trapframe(tf)。

**Requirements**:
- 指令长度按低 2 位判断：0b11 为 4 字节，否则为 2 字节；
- 不得固定加 4；
- 不得修改函数签名。
````

### 5.5 生成过程中遇到的问题与解决

**问题 1：lab2 移植代码中的 `end` 符号未声明。**

`page_init()` 使用链接脚本导出的 `end`，但 C 编译器看不到它。解决办法是在函数内写 `extern char end[];`。这个问题在 lab2 已经遇到过，移植时直接沿用修正后的代码。

**问题 2：首次编译找不到交叉编译器。**

在非交互式 shell 中执行 `make` 时没有加载 `~/.bashrc`，`riscv64-unknown-elf-gcc` 不在 PATH 中。改用会加载环境变量的交互式 shell，或先执行 `source ~/.bashrc`，问题解决。

**说明：** trap 部分的代码实现本身一次编译通过，并通过了全部评分；上面两点属于移植和环境问题，不是 Trap 逻辑的 bug。

---

## 六、测试与验证

评分脚本分三个用例，分别验证 Trap 入口/上下文恢复、非法指令返回、持续时钟中断。

**测试一：Trap 入口、寄存器恢复与断点 EPC（35 分）**

测试代码先把 t0~t6、s0~s11、a1~a7 等 35 个寄存器写成特定值，执行 `ebreak`，返回后逐个比较。只有 `RESTORE_ALL` 与 `SAVE_ALL` 完全对应、且 `epc` 正确前进，才能通过。

结果：`[Test 1] Trap entry and breakpoint return: PASS (35/35)`

**测试二：非法指令 EPC 修正与返回（25 分）**

执行非法指令 `.word 0x0000007b`，要求输出 `Illegal instruction at ...`，把 `epc` 加 4 后继续执行；同时验证软件中断与未知中断的提示，以及未知异常的 `print_trapframe` 兜底。

结果：`[Test 2] Illegal instruction return: PASS (25/25)`

**测试三：持续时钟中断（40 分）**

时钟中断必须重新设置下一次事件；`ticks` 达到 200 时输出 `[Test 3] Sustained supervisor timer: PASS (40/40, ticks=200)`。

结果：`[Test 3] Sustained supervisor timer: PASS (40/40)`

**总评分：**

![make grade 评分结果](images/02_make_grade.png)

```
Total Score: 100/100
```

**运行效果：**

![QEMU 运行输出](images/01_make_qemu.png)

```
++ setup timer interrupts
100 ticks
100 ticks
...
```

---

## 七、实验总结与收获

### 对操作系统的理解

**1. 本实验中重要的知识点，及其与 OS 原理中知识点的对应关系**

1. **Trap frame 与上下文切换**，对应 OS 原理中的“中断/异常处理与进程上下文”。原理上进程切换要保存寄存器现场；本实验的 trapframe 是同一思想的最小实现。
2. **`stvec` / `sepc` / `sstatus`**，对应 OS 原理中的“中断向量表与中断返回”。本实验把 `stvec` 指向 `__alltraps`，用 `sepc` 决定返回地址。
3. **`sret` 返回**，对应 OS 原理中的“从中断返回并恢复特权级”。本实验只涉及 S 模式，因此重点是恢复寄存器与 `sepc`。
4. **时钟中断**，对应 OS 原理中的“时间片与调度基础”。本实验每次时钟中断重新设置下一次事件，是后续时间片调度的基础。
5. **异常 EPC 修正**，对应 OS 原理中的“异常恢复”。必须让返回地址指向下一条指令，否则会重复触发异常。

**2. OS 原理中重要、但在本实验中未对应上的知识点**

1. 用户态与内核态之间的特权级切换（本实验全部在 S 模式）；
2. 缺页异常与页面置换；
3. 中断下半部、软中断、工作队列等机制；
4. 多核中断与 IPI；
5. 中断嵌套与优先级处理；
6. 进程调度与时间片轮转。

### AI 协作开发的经验

1. **spec 必须把“特殊寄存器”写清楚**。`x2(sp)` 的保存与恢复方式和其他寄存器不同，如果提示词只写“恢复所有寄存器”，生成的代码很可能先恢复 sp 导致基址丢失。
2. **把约束写成可检查的条件**。例如“epc 必须增加 2 或 4，按低 2 位判断”，比“正确更新 epc”更能得到正确实现。
3. **用评分脚本反推格式要求**。本次通过 `grade.sh` 的 grep 模式确认了 `Breakpoint at`、`Illegal instruction at`、`Unknown interrupt: cause` 等输出格式。
4. **AI 负责写，人负责验证**。代码必须经过 `make`、`make qemu`、`make grade` 三重验证。
