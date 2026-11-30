# TE_32R 移植指南

## 目录

- [概述](#概述)
- [1. 文件总览](#1-文件总览)
- [2. 架构抽象层](#2-架构抽象层)
  - [2.1 平台头抽象](#21-平台头抽象)
  - [2.2 编译器抽象宏](#22-编译器抽象宏)
  - [2.3 port 函数族](#23-port-函数族)
- [3. 内核汇编依赖的数据符号](#3-内核汇编依赖的数据符号)
  - [PendSV handler 内的符号使用时序](#pendsv-handler-内的符号使用时序)
  - [psc 通信区字段布局](#psc-通信区字段布局)
- [4. 移植配置宏总表](#4-移植配置宏总表)
  - [4.1 `te_32r_port_config.h` — 移植层配置](#41-te_32r_port_configh-移植层配置)
  - [4.2 `te_32r_config.h` — 用户应用配置](#42-te_32r_configh-用户应用配置)
  - [4.3 汇编端常量（与 C 端 ★ 同名同步）](#43-汇编端常量与-c-端-同名同步)
  - [4.4 其他架构相关常量](#44-其他架构相关常量)
- [5. 移植步骤](#5-移植步骤)
  - [第一步：改平台头](#第一步改平台头)
  - [第二步：改移植配置](#第二步改移植配置)
  - [第三步：重写 port .c 文件](#第三步重写-port-c-文件)
  - [第四步：重写汇编文件](#第四步重写汇编文件)
  - [第五步：改用户配置](#第五步改用户配置)
  - [第六步：验证](#第六步验证)
- [6. 架构差异速查表](#6-架构差异速查表)
- [7. TCB 布局与偏移锁](#7-tcb-布局与偏移锁)
- [8. 临界区使用注意](#8-临界区使用注意)
- [9. ISR 栈对齐要求](#9-isr-栈对齐要求)
- [10. 栈溢出检测三层体系](#10-栈溢出检测三层体系)
- [11. 移植检查清单](#11-移植检查清单)

## 概述

TE_32R 采用机制/移植分离架构：调度逻辑（机制层）与硬件细节（port 层）正交。
换架构 = 重写 port 层 + 汇编文件，调度器核心零改动。

机制层三个 .c 文件（`TE_32R.c`、`te_32r_stack_fault.c`、`te_32r_msgq.c`）
里没有任何架构专有符号——没有 `__CLZ`、没有 `__disable_irq`、没有 `stm32f10x`。
移植时它们一个字都不用改。

---

## 1. 文件总览

| 文件 | 移植时 | 职责 |
|------|--------|------|
| `TE_32R.c` | **不改** | 调度核心：决策、延时、队列收发、信号量、互斥锁、事件、定时器、通知 |
| `te_32r_stack_fault.c` | **不改** | 三层栈溢出检测 + 金丝刷漆 |
| `te_32r_msgq.c` | **不改** | 消息队列：入队/出队/复位 |
| `te_32r_list.c` | **不改** | 通用双向链表操作 |
| `TE_32R.h` | **不改** | 用户入口：类型、API、枚举 |
| `te_32r_internal.h` | **不改** | TCB 完整定义 + 布局断言锁 |
| `te_32r_config.h` | **微调** | 用户配置：ISR 栈大小可能要改 |
| `te_32r_port_config.h` | **改** | 移植配置中心：callee-saved 数量等 |
| `te_32r_platform.h` | **改** | 平台头：指向目标芯片的寄存器定义头 |
| `te_32r_port.h` | **微调** | port 接口 + 编译器抽象宏 |
| `te_32r_port_*.c` | **重写** | 9 个 port 函数的实现 |
| `te_32r_port_*.s` | **重写** | 上下文保存/恢复/迁移 |

---

## 2. 架构抽象层

机制层之所以能零改动，靠的是三层抽象：

### 2.1 平台头抽象

`te_32r_platform.h` 是唯一的芯片入口。机制层和 port 层里不会出现 `stm32f10x` 这种字眼，
它们只认 `te_32r_platform.h`。

```c
/* te_32r_platform.h —— 移植时改这一行 */
#include "stm32f10x.h"      /* ← 换成你的芯片头文件 */
```

### 2.2 编译器抽象宏

`te_32r_port.h` 里定义了三个宏，机制层和 port 层里不许裸写编译器专有语法：

| 宏 | 用途 | ARMCC 展开 | GCC 展开 |
|----|------|-----------|----------|
| `PORT_INLINE` | 内联函数 | `__inline` | `inline`（C99）或 `__inline` |
| `PORT_WEAK` | 弱符号（用户可覆盖） | `__weak` | `__attribute__((weak))` |
| `PORT_ALIGNED(n)` | 对齐属性 | `__attribute__((aligned(n)))` | 同左 |

换编译器时只改 `te_32r_port.h` 里的宏定义，其他文件不用动。

### 2.3 port 函数族

机制层通过 9 个 `port_*` 函数访问硬件，不直接碰任何架构专有符号：

| 函数 | 职责 | ARM CM3 实现 |
|------|------|-------------|
| `port_request_dispatch()` | 请调度器来一趟 | 置位 PendSV |
| `port_critical_enter()` | 关中断，返回旧状态 | 读 PRIMASK + `__disable_irq` |
| `port_critical_exit(old)` | 恢复中断状态 | 条件 `__enable_irq` |
| `port_critical_disable()` | 无条件关中断（不保存） | `__disable_irq` |
| `port_clz(v)` | 前导零计数（位图派发用） | `__CLZ` |
| `port_get_psp()` | 读进程栈指针 | `__get_PSP` |
| `port_dispatch_backend_init()` | 调度后端初始化 | PendSV 最低优先级 |
| `port_systick_init(hz)` | 配系统节拍 | `SysTick_Config` + 优先级修正 |
| `port_thread_stack_init(...)` | 构造初始栈帧 | 按硬件帧格式伪造 |

---

## 3. 内核汇编依赖的数据符号

汇编 `IMPORT` 的全部符号，C 机制层必须提供定义：

| 符号 | C 类型 | 用途 |
|------|--------|------|
| `te_32r_psc` | `struct te_32r_psc` | 上下文切换通信区（汇编和C之间唯一数据通道） |
| `te_32r_schedule` | `void (void)` | 调度决策，结果写 psc.target_sp |
| `_stack_fault` | `void (void *, uint32_t)` | 栈溢出事故入口，永不返回 |

### PendSV handler 内的符号使用时序

```
① 读 PSP                           被抢占者的栈指针
② 读 psc.current                   判断：线程 or 主上下文？
③ [线程] L1 边界检查               SP < stack_base + SP_LIMIT → _stack_fault
④ 保存 callee-saved 到栈           STMDB {R4-R11}
⑤ 写 SP 到 psc.saved_sp            保存现场
⑥ BL te_32r_schedule               C 决策 → 写 psc.target_sp
⑦ 读 psc.target_sp                 获取目标 SP
⑧ 恢复目标 callee-saved            LDMIA {R4-R11}
⑨ 切换 PSP                         MSR PSP, R0
⑩ 异常返回                         BX LR (EXC_RETURN)
```

### psc 通信区字段布局

```c
struct te_32r_psc {
    void * volatile current;          /* 偏移 0 ：当前线程 TCB；NULL = 主上下文 */
    uint32_t * volatile stack_base;   /* 偏移 4 ：当前线程栈底（L1 边界检查用） */
    uint32_t volatile saved_sp;       /* 偏移 8 ：保存的 SP（汇编写 → C 读） */
    uint32_t volatile target_sp;      /* 偏移 12：目标 SP（C 写 → 汇编读） */
    uint32_t volatile main_sp;        /* 偏移 16：主上下文 SP */
};
```

**字段顺序不能改！** 汇编按偏移量访问，改了就错位。新字段只能往尾部加。

---

## 4. 移植配置宏总表

### 4.1 `te_32r_port_config.h` — 移植层配置

#### 输入宏（移植者可改）

| 宏 | 当前值 | 说明 |
|----|--------|------|
| `PORT_CALLEE_SAVED_WORDS` | 8 | callee-saved 寄存器数（字）。CM0:4  CM3:8  CM4+FPU:24  RV32:20。改此值后必须同步改：① 汇编中 `CALLEE_SAVED_WORDS`（★ 标注）② 汇编中 STMDB/LDMIA 寄存器列表。`port_thread_stack_init` 帧行数已自动跟随 |
| `TE_32R_GUARD_WORDS` | 4 | 金丝深度（字数），一般不改。改了要同步改汇编中 `TE_32R_GUARD_BYTES`（★ 标注） |

#### 输出宏（自动推导，不要改）

| 宏 | 公式 | 当前值 | 说明 |
|----|------|--------|--------|
| `TE_32R_SP_LIMIT` | `GUARD_WORDS × 4 + CALLEE_SAVED_WORDS × 4` | 48 | L1 边界检查阈值（字节）。汇编端同名符号必须与此值一致 |
| `TE_32R_THREAD_MIN_STACK_WORDS` | `GUARD_WORDS + 8 + CALLEE_SAVED_WORDS + 16` | 36 | 线程栈最小字数 |

#### 联动关系

```
输入（移植者可改）：
  PORT_CALLEE_SAVED_WORDS    ← 架构决定
  TE_32R_GUARD_WORDS         ← 设计选择（一般不改）

输出（自动推导）：
  TE_32R_SP_LIMIT            = GUARD_WORDS × 4 + CALLEE_SAVED_WORDS × 4
  TE_32R_THREAD_MIN_STACK_WORDS = GUARD_WORDS + 8 + CALLEE_SAVED_WORDS + 16
```

每个输出都是输入的数学函数，改任一输入，输出自动重算。不存在假联动。

#### 高级配置入口（公式失效时）

极少数架构可能让公式失效（硬件异常帧大小不是 8 字、callee-saved 压栈方式异常）。
此时可将输出宏改回硬编码，但必须三处写同一个数值：

| 位置 | 符号 |
|------|------|
| `te_32r_port_config.h` | `TE_32R_SP_LIMIT` |
| `te_32r_port_cm3_keil.s` | `TE_32R_SP_LIMIT` |
| `te_32r_port_cm3_gnu.s` | `TE_32R_SP_LIMIT` |

### 4.2 `te_32r_config.h` — 用户应用配置

| 宏 | 当前值 | 架构相关？ | 说明 |
|----|--------|-----------|------|
| `TE_32R_ISR_STACK_WORDS` | 128 | ⚠️ 是 | ISR 栈大小。架构寄存器越多、调用栈越深，需要越大。与 `PORT_CALLEE_SAVED_WORDS` **无数学关系**，独立可调 |
| `TE_32R_THREAD_PRIO_LEVELS` | 16 | 否 | 优先级级数（2~32，必须为2的幂） |
| `TE_32R_THREAD_TIME_SLICE` | 2 | 否 | 时间片量子（tick数），0=禁用 |
| `TASK_MSG_QUEUE_SIZE` | 4 | 否 | 队列容量（条数） |
| `TASK_MSG_DATA_SIZE` | 32 | 否 | 消息最大字节数 |
| `TE_32R_IDLE_HOOK` | 0 | 否 | 空闲钩子开关（1=启用） |
| `TE_32R_TICK_HOOK` | 0 | 否 | 滴答钩子开关（1=启用） |

### 4.3 汇编端常量（与 C 端 ★ 同名同步）

汇编无法 `#include` C 头文件，同名符号各自独立定义，靠 ★ 标注标记必须一致：

| 汇编符号 | C 端对应 | 当前值 |
|---------|---------|--------|
| `CALLEE_SAVED_WORDS` | `PORT_CALLEE_SAVED_WORDS` | 8 |
| `TE_32R_GUARD_BYTES` | `TE_32R_GUARD_WORDS × 4` | 16 |
| `TE_32R_SP_LIMIT` | `TE_32R_SP_LIMIT` | 48 |

同步检查命令：`grep -r "TE_32R_SP_LIMIT\|CALLEE_SAVED_WORDS" *.h *.s`

### 4.4 其他架构相关常量

| 宏 | 当前值 | 所在文件 | 说明 |
|----|--------|---------|------|
| `TE_32R_THREAD_WORDS` | 20 | `TE_32R.h` | TCB 大小（字数）。64 位机需重算，sizeof 断言锁自动检测 |

---

## 5. 移植步骤

### 第一步：改平台头

编辑 `te_32r_platform.h`，把 `#include "stm32f10x.h"` 换成目标芯片的头文件。

### 第二步：改移植配置

编辑 `te_32r_port_config.h`，把 `PORT_CALLEE_SAVED_WORDS` 改成目标架构的 callee-saved 寄存器数量。

`TE_32R_SP_LIMIT` 和 `TE_32R_THREAD_MIN_STACK_WORDS` 会自动重算，不用手改。

### 第三步：重写 port .c 文件

新建 `te_32r_port_xxx.c`（xxx = 架构名），实现 9 个 port 函数：

#### `port_request_dispatch` — 请调度器来一趟

触发最低优先级软件中断，让调度器在所有 ISR 完成后执行。

| 架构 | 实现方式 |
|------|---------|
| Cortex-M | `SCB->ICSR |= SCB_ICSR_PENDSVSET_Msk` |
| RISC-V | 设置软件中断（msip / clint） |

#### `port_critical_enter` / `port_critical_exit` / `port_critical_disable` — 临界区

保存/恢复式。`enter` 读当前中断状态、关中断、返回旧状态。
`exit` 如果旧状态是开中断的就恢复开。
`disable` 无条件关中断，不保存旧状态（事故入口用）。

| 架构 | 实现方式 |
|------|---------|
| Cortex-M | PRIMASK：`__get_PRIMASK` / `__disable_irq` / `__enable_irq` |
| Cortex-M（BASEPRI） | 用 BASEPRI 代替 PRIMASK，允许更高优先级中断 |
| RISC-V | mstatus.MIE：读 mstatus → 清 MIE → 写回 |

#### `port_clz` — 前导零计数

数一个 32 位无符号数从最高位起连续多少个 0。位图 O(1) 派发用它找最高优先级。

| 架构 | 实现方式 |
|------|---------|
| Cortex-M3/4 | `__CLZ(v)` — 单周期指令 |
| Cortex-M0 | 软件查表（无 CLZ 指令） |
| RISC-V (B 扩展) | `__builtin_clz(v)` |
| RISC-V (无 B) | 软件查表 |

软件查表参考实现：

```c
static const uint8_t clz_table[16] = {4,3,2,2,1,1,1,1,0,0,0,0,0,0,0,0};
uint32_t port_clz(uint32_t v)
{
    uint32_t n = 0;
    if (v < 0x10000u) { n += 16; v <<= 16; }
    if (v < 0x1000000u) { n += 8; v <<= 8; }
    if (v < 0x10000000u) { n += 4; v <<= 4; }
    n += clz_table[v >> 28];
    return n;
}
```

#### `port_get_psp` — 读进程栈指针

`_start()` 里用来记录主上下文的 SP。

| 架构 | 实现方式 |
|------|---------|
| Cortex-M | `__get_PSP()` |
| RISC-V | 读 `sp`（线程模式下 sp 就是线程栈指针） |

#### `port_dispatch_backend_init` — 调度后端初始化

一件事：软件中断优先级设最低。

| 架构 | 软件中断优先级 |
|------|--------------|
| Cortex-M3 | `NVIC_SetPriority(PendSV_IRQn, 0xFF)` |
| Cortex-M0 | 同上 |
| RISC-V | 设置软件中断最低优先级 |

#### `port_systick_init` — 配系统节拍

SysTick 优先级设最高，保证节拍精度。

**⚠️ 顺序不能换！** `SysTick_Config()` 内部会调 `NVIC_SetPriority` 设最低优先级，
必须先调 `SysTick_Config`，再设优先级——后设的赢。

```c
void port_systick_init(uint32_t hz)
{
    (void)SysTick_Config(SystemCoreClock / hz);  /* 先配定时器（内部设最低优先级） */
    NVIC_SetPriority(SysTick_IRQn, 0u);          /* 再覆盖成最高优先级 */
}
```

#### `port_thread_stack_init` — 构造初始栈帧

**最关键的移植点。** 帧布局必须与汇编恢复路径严格互补。

Cortex-M3 布局（高地址 → 低地址）：

```
┌──────────┐
│ xPSR     │  0x01000000（Thumb 位，CM3 必须）
│ PC       │  entry | 1（线程入口，|1 保 Thumb）
│ LR       │  trap | 1（兜底返回地址——线程体 return 了就跳到 trap 死循环）
│ R12      │  0
│ R3       │  0
│ R2       │  0
│ R1       │  0
│ R0       │  0          ← 硬件异常帧（8 字，CPU 自动压的格式）
├──────────┤
│ R11      │  0
│ ...      │  0
│ R4       │  0          ← callee-saved 帧（数量由 PORT_CALLEE_SAVED_WORDS 决定）
└──────────┘  ← 初始 SP（返回值）
```

首次派发时，PendSV 弹栈过程：

```
PendSV handler
  │  LDMIA {R4-R11}     ← 弹出全零，无所谓（首次没旧值要恢复）
  ▼
异常返回（硬件自动弹硬件帧）
  │  弹 R0-R3,R12,LR,PC,xPSR
  │  PC = entry | 1     ← 跳到线程入口！
  │  LR = trap | 1      ← 如果线程体 return 了，跳到 trap 死循环
  ▼
线程从 entry() 开始执行
```

**为什么 trap 不是 NULL？** 如果线程体不小心 return 了，PC 跳到 trap——一个死循环。
跳到 0 地址会执行复位向量，看起来像正常重启，你根本不知道出过事。
跳到死循环，调试器一挂就知道。

### 第四步：重写汇编文件

#### `te_32r_ctx_migrate` — 上下文迁移

把主上下文从 MSP 迁到 PSP，MSP 切到中断专用栈。

| 步骤 | CM3 | 移植要点 |
|------|-----|---------|
| 1 | `MOV R2, SP` | 保存当前 SP |
| 2 | `MSR PSP, R2` | 主上下文迁到 PSP |
| 3 | `MSR MSP, R0` | MSP 切到中断专用栈（R0 = 参数 isr_top） |
| 4 | `MSR CONTROL, #2` | 线程模式改用 PSP |
| 5 | `ISB` | 流水线同步 |

#### `PendSV_Handler` — 上下文切换

逻辑框架固定，所有架构都一样：

```
保存阶段：
  ① 读当前栈指针
  ② 读 psc.current 判断：线程 or 主上下文
  ③ [线程] L1 边界检查：SP < stack_base + SP_LIMIT → _stack_fault
  ④ 保存 callee-saved 寄存器到栈
  ⑤ 写 SP 到 psc.saved_sp

决策阶段：
  ⑥ 调用 te_32r_schedule() → 写 psc.target_sp

恢复阶段：
  ⑦ 读 psc.target_sp 获取目标 SP
  ⑧ 从目标 SP 恢复 callee-saved 寄存器
  ⑨ 切换到目标栈
  ⑩ 异常返回
```

L1 边界检查的关键：**在保存 callee-saved 之前**比较 SP。
如果 SP 已经越过红线，压栈动作本身就会踩内存，所以必须先检查再压栈。

### 第五步：改用户配置

编辑 `te_32r_config.h`，按新架构调整 `TE_32R_ISR_STACK_WORDS`。
RISC-V m-mode 入栈 20+ 寄存器，可能需要 192+ 字。

### 第六步：验证

- [ ] 所有静态断言编译通过（A01~A31）
- [ ] `TE_32R_THREAD_WORDS` 与新 TCB 大小一致（断言锁自动检测）
- [ ] C 端与汇编端同名符号数值一致：`grep -r "TE_32R_SP_LIMIT\|CALLEE_SAVED_WORDS" *.h *.s`
- [ ] 机制层零架构符号：`grep -r "__CLZ\|__disable_irq\|__get_PSP\|stm32f10x" TE_32R.c te_32r_stack_fault.c te_32r_msgq.c`
- [ ] 全线程 + 中断轰炸场景下调度语义无回归

---

## 6. 架构差异速查表

| 项目 | Cortex-M0 | Cortex-M3 | Cortex-M4(FPU) | RISC-V (rv32) |
|------|-----------|-----------|-----------------|---------------|
| callee-saved | R4-R7 (4) | R4-R11 (8) | R4-R11+S16-S31 (24) | x12-x31 (20) |
| 硬件异常帧 | 8 字 | 8 字 | 8 或 26 字（FPU 惰性） | 无（软件全压） |
| SP_LIMIT | 32 | 48 | 112 | 96 |
| 软件中断 | PendSV | PendSV | PendSV | msip / clint |
| 临界区 | PRIMASK | PRIMASK | BASEPRI/PRIMASK | mstatus.MIE |
| 异常返回 | EXC_RETURN | EXC_RETURN | EXC_RETURN | mret |
| CLZ | 软查表 | 硬件指令 | 硬件指令 | B 扩展 / 软查表 |

**SP_LIMIT 计算公式：**

```
SP_LIMIT = TE_32R_GUARD_WORDS × 4 + callee_saved_words × 4
```

| 架构 | 计算 | SP_LIMIT |
|------|------|----------|
| Cortex-M0 | 4×4 + 4×4 | 32 |
| Cortex-M3 | 4×4 + 8×4 | 48 |
| Cortex-M4(FPU) | 4×4 + 24×4 | 112 |
| RISC-V (rv32) | 4×4 + 20×4 | 96 |

---

## 7. TCB 布局与偏移锁

TCB 字段顺序是 port 契约，**严禁随意改动**。新字段只能往尾部加，不能往中间插。

当前 TCB 布局（80 字节 = 20 字）：

| 偏移 | 字段 | 类型 | 说明 |
|------|------|------|------|
| 0 | entry | `void (*)(void)` | 线程入口 |
| 4 | stack | `uint32_t *` | 栈基址 |
| 8 | stack_words | `uint16_t` | 栈大小（字） |
| 10 | prio | `uint8_t` | 固有优先级 |
| 11 | state | `uint8_t` | ThreadState_t |
| 12 | sp | `uint32_t` | 上下文指针 |
| 16 | wake_tick | `uint64_t` | 绝对唤醒时刻 |
| 24 | slice_end | `uint64_t` | 时间片到期时刻 |
| 32 | wait_obj | `void *` | 等待的对象 |
| 36 | queue | `TE_32R_Queue_t *` | 绑定邮箱 |
| 40 | state_node | `te_32r_list_node_t` | 就绪/延时链节点 |
| 52 | event_node | `te_32r_list_node_t` | 信号量/互斥锁/事件等待链节点 |
| 64 | boost_prio | `uint8_t` | 生效优先级（优先级继承） |
| 65 | notify_pending | `uint8_t` | 通知待取标志 |
| 66 | wait_mode | `uint8_t` | 事件等待模式 |
| 67 | _pad3 | `uint8_t[1]` | 对齐填充 |
| 68 | held_head | `struct __te_32r_mutex *` | 持有互斥锁单链头 |
| 72 | wait_flags | `uint32_t` | 事件等待位模式 |
| 76 | notify | `uint32_t` | 通知值 |

编译期断言锁分布在两个文件：

`te_32r_platform.h`：

| 断言 | 检查内容 |
|------|---------|
| A01 | `sizeof(psc) == 20`（5 字段 × 4 字节） |
| A10 | `PORT_CALLEE_SAVED_WORDS >= 4` |
| A11 | `PORT_CALLEE_SAVED_WORDS <= 26` |
| A12 | `TE_32R_GUARD_WORDS >= 1` |
| A20 | `PRIO_LEVELS ∈ [2, 32]` 且为2的幂 |
| A21 | `ISR_STACK_WORDS >= 36` |
| A22 | `TIME_SLICE <= 1000` |
| A30 | `QUEUE_SIZE ∈ [1, 255]` |
| A31 | `MSG_DATA_SIZE ∈ [1, 255]` |

`te_32r_internal.h`：

| 断言 | 检查内容 |
|------|---------|
| A02 | `sizeof(TCB) == THREAD_WORDS * 4` |

新架构如果改变了指针对齐（如 64 位机指针 8 字节），sizeof 断言会编译报错，
按实际大小更新 `TE_32R_THREAD_WORDS` 即可。

---

## 8. 临界区使用注意

`TE_32R_ENTER_CRITICAL()` 宏在当前作用域展开为变量声明，
同一函数里裸用两次会重复声明（C90 报错）。

正确做法——每处临界区用独立的 `{ }` 块作用域隔离：

```c
void my_func(void)
{
    {
        TE_32R_ENTER_CRITICAL();
        /* 临界区 1 */
        TE_32R_EXIT_CRITICAL();
    }
    {
        TE_32R_ENTER_CRITICAL();
        /* 临界区 2 */
        TE_32R_EXIT_CRITICAL();
    }
}
```

嵌套临界区安全——保存/恢复式实现，内层 EXIT 看到旧状态是关中断的，不会误开。

---

## 9. ISR 栈对齐要求

`te_32r_isr_stack` 必须按架构要求的边界对齐，否则硬件压栈可能错位。

| 架构 | 对齐要求 | 声明方式 |
|------|----------|---------|
| Cortex-M | 8 字节 | `PORT_ALIGNED(8)` |
| RISC-V (rv32) | 8 或 16 字节（查手册） | `PORT_ALIGNED(16)` |

当前实现：
```c
uint32_t te_32r_isr_stack[TE_32R_ISR_STACK_WORDS] PORT_ALIGNED(8);
```

---

## 10. 栈溢出检测三层体系

| 层级 | 检测点 | 检测时机 | 检测内容 |
|------|--------|---------|---------|
| L1 | PendSV 保存阶段 | 每次上下文切换 | SP < stack_base + SP_LIMIT → 事故 |
| L2 | 金丝校验 | 调用 `te32r.stack_used()` 时 | 栈底 4 字被踩（值 ≠ 0xC0DECAFE）→ 溢出 |
| L3 | ISR 栈金丝 | 调用 `te_32r_check_isr_guard()` 时 | ISR 栈底金丝被踩 → 溢出 |

事故入口行为：记录现场 → 调用用户钩子（中断仍开）→ 关中断 → 死循环（永不返回）。

> 与线程体返回兜底（`_thread_trap`）次序**相反**：后者运行在线程模式，必须先关中断。

用户钩子 `te_32r_stack_fault_hook()` 遵守**三禁一许**：
- **禁**自行改变中断状态
- **禁**调用内核 API
- **禁**不返回
- **许**读 `th_stack_fault` / `th_stack_fault_site` 做诊断输出

---

## 11. 移植检查清单

- [ ] 编辑 `te_32r_platform.h`，指向目标芯片头文件
- [ ] 编辑 `te_32r_port_config.h`，修改 `PORT_CALLEE_SAVED_WORDS`
- [ ] 修改汇编中 `CALLEE_SAVED_WORDS`（★ 与 C 端一致）
- [ ] 修改汇编中 STMDB/LDMIA 寄存器列表
- [ ] 重写 `te_32r_port_xxx.c`：9 个 port 函数
- [ ] 重写汇编：`te_32r_ctx_migrate` + 上下文切换 handler
- [ ] 实现 L1 边界检查（保存 callee-saved 之前比较 SP）
- [ ] 调整 `TE_32R_ISR_STACK_WORDS`（在 `te_32r_config.h`）
- [ ] 所有静态断言编译通过（A01~A31）
- [ ] C 端与汇编端同名符号数值一致
- [ ] 机制层零架构专有符号
- [ ] 全线程 + 中断轰炸场景下调度语义无回归