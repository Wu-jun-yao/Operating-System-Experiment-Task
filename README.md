# Lab6 进程调度

先读[实验报告](report/report.md)，第 4.7 节列出三组基准，第 5 节附原始日志。另有[提示词与修订说明](report/prompt.md)和[逐任务数据](report/results/metrics.csv)。

## 代码范围

以老师 lab6_new 为对照，沿用原提交 2c20d27 回填的 Lab2～5 代码及已有扩展接口。本轮只改动 code 下六个文件。

| 文件 | 本次处理 |
|---|---|
| kern/schedule/default_sched.c | RR 填空处补齐时间片上限 |
| kern/schedule/default_sched_stride.c | Stride 填空处限制时间片、避免步长归零 |
| kern/schedule/challenge_sched.c | 自建文件，HRRN 用实际等待节拍，简化 CFS 保证虚拟时间前进 |
| user/schedbench.c | 自建文件，加入三种负载和校准、统计输出 |
| kern/trap/trap.c | 恢复老师的 print_ticks，在 Lab6 中断填空区控制调用时机 |
| kern/process/proc.c | 恢复老师的 lab6_set_priority，改权重时保留累计值 |

Makefile、CMakeLists.txt、tools 目录及 user/priority.c 与老师原件逐字节一致。原提交为扩展功能加过调度器选择、系统调用和头文件声明，这些既有改动保留。下一次 fork 的权重提示沿用了单父进程测试设计，不适合多个父进程并发写入。新增验证程序在 code 之外，正常构建不链接边界测试。

## 在 WSL 复现

在已配置 RISC-V 工具链和 QEMU 的交互式终端中进入本目录。先把 code 复制到临时目录评分，避免注入脚本影响源文件。后两条命令以本目录为起点，各自创建临时构建目录。

```bash
t=$(mktemp -d)
cp -r code "$t/lab6"
(cd "$t/lab6" && make grade)
bash checks/boundary.sh
python3 verify.py "$t/results"
```

批量脚本编译 24 个镜像，并依次启动 66 次 QEMU。使用全新输出目录，避免覆盖原始记录。默认 make qemu 启动的是 exit 用户程序，观察权重对照请用批量脚本中的 priority 构建。日志名和指标定义见报告。
