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
  - [6.1 后端对内核的四类契约](#61-后端对内核的四类契约)
  - [6.2 三要素与能力位](#62-三要素与能力位)
  - [6.3 同族差异速查（Cortex-M 系）](#63-同族差异速查cortex-m-系)
  - [6.4 跨族：从"异常返回式切换"改为"软件帧 + 显式切换点"](#64-跨族从异常返回式切换改为软件帧--显式切换点)
  - [6.5 逐项 port 函数的适配要点](#65-逐项-port-函数的适配要点)
  - [6.6 单栈的连锁反应](#66-单栈的连锁反应)
  - [6.7 三个典型非 Cortex-M 架构的映射](#67-三个典型非-cortex-m-架构的映射)
  - [6.8 文件级工作量](#68-文件级工作量)
  - [6.9 后端完成的验收判据](#69-后端完成的验收判据)
- [7. TCB 布局与偏移锁](#7-tcb-布局与偏移锁)
- [8. 临界区使用注意](#8-临界区使用注意)
- [9. ISR 栈对齐要求](#9-isr-栈对齐要求)
- [10. 栈溢出检测三层体系](#10-栈溢出检测三层体系)
- [11. 移植检查清单](#11-移植检查清单)
  - [11.1 同族移植（Cortex-M 系）](#111-同族移植cortex-m-系)
  - [11.2 跨族移植（单栈后端）](#112-跨族移植单栈后端)

## 概述

TE_32R 采用机制/移植分离架构：调度逻辑（机制层）与硬件细节（port 层）正交。
换架构 = 重写 port 层 + 汇编文件，调度器核心零改动。

机制层三个 .c 文件（`TE_32R.c`、`te_32r_stack_fault.c`、`te_32r_msgq.c`）
里没有任何架构专有符号——没有 `__CLZ`、没有 `__disable_irq`、没有 `stm32f10x`。
移植时它们一个字都不用改。

移植分两条路径：

| 路径 | 适用 | 工作量 |
|------|------|--------|
| **同族移植** | Cortex-M0 / M3 / M4 之间切换 | 改芯片头 + 两个压帧字数，重写 port 层 .c 与汇编 |
| **跨族移植** | RISC-V / Xtensa / ARM7 等单栈架构 | 同族工作量之上，还需新增"软件帧 + 显式切换点"的单栈后端；断言无需改动，两个压帧字数一改，能力位与机制层路径自动跟随 |

两条路径的差异、契约与验收判据见第 6 节。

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
| `te_32r_config.h` | **微调** | 用户配置：ISR 栈大小、功能裁剪档位 |
| `te_32r_port_config.h` | **改** | 移植配置中心：芯片头 + 硬件/软件压帧字数 |
| `te_32r_platform.h` | **不改** | 平台聚合头：只做 include 汇总，不含芯片头 |
| `te_32r_psc.h` | **不改** | 上下文切换通信区布局与偏移锁 |
| `te_32r_assert.h` | **不改** | 编译期断言总入口 |
| `te_32r_port.h` | **微调** | port 接口 + 编译器抽象宏 + 临界区宏 |
| `te_32r_port_*.c` | **重写** | port 函数族的实现 |
| `te_32r_port_*.s` | **重写** | 上下文保存/恢复/迁移 |

---

## 2. 架构抽象层

机制层之所以能零改动，靠的是三层抽象：

### 2.1 平台头抽象

`te_32r_port_config.h` 是唯一的芯片入口。机制层和 port 层里不会出现 `stm32f10x` 这种字眼，
它们只认平台聚合头 `te_32r_platform.h`，而芯片头只在 `te_32r_port_config.h` 里出现一次。

```c
/* te_32r_port_config.h —— 移植时改这一行 */
#include "stm32f10x.h"      /* ← 换成你的芯片头文件 */
```

`te_32r_platform.h` 本身不含任何芯片符号，它只把配置、移植配置、psc 布局、断言
四份头文件汇总起来，供内部代码一次性引用。

### 2.2 编译器抽象宏

`te_32r_port.h` 里定义了三个宏，机制层和 port 层里不许裸写编译器专有语法：

| 宏 | 用途 | ARMCC 展开 | GCC 展开 |
|----|------|-----------|----------|
| `PORT_INLINE` | 内联函数 | `__inline` | `inline`（C99）或 `__inline` |
| `PORT_WEAK` | 弱符号（用户可覆盖） | `__weak` | `__attribute__((weak))` |
| `PORT_ALIGNED(n)` | 对齐属性 | `__attribute__((aligned(n)))` | 同左 |

换编译器时只改 `te_32r_port.h` 里的宏定义，其他文件不用动。

### 2.3 port 函数族

机制层通过 `port_*` 函数族访问硬件，不直接碰任何架构专有符号：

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
    void * volatile current;          /* 当前线程 TCB；NULL = 主上下文 */
    uint32_t * volatile stack_base;   /* 当前线程栈底（L1 边界检查用） */
    uintptr_t volatile saved_sp;      /* 保存的 SP（汇编写 → C 读） */
    uintptr_t volatile target_sp;     /* 目标 SP（C 写 → 汇编读） */
    uintptr_t volatile main_sp;       /* 主上下文 SP */
};
```

**字段顺序不能改！** 汇编按字段位置访问，改了就错位。新字段只能往尾部加。
三个 SP 字段用 `uintptr_t` 而非 `uint32_t`，64 位架构下指针宽度自动跟随，不用改结构体。

字段偏移由 `te_32r_psc.h` 用 `offsetof` 从结构体布局直接推导，断言 A01a~A01e 逐字段比对。
偏移不是手写的数字，结构体一改，偏移常量与断言同时跟着变，错位在编译期就暴露。

---

## 4. 移植配置宏总表

### 4.1 `te_32r_port_config.h` — 移植层配置

#### 输入宏：只有两个物理量（移植者只需填这两个）

| 宏 | 说明 |
|----|------|
| `PORT_HW_FRAME_WORDS` | 硬件压帧字数：异常入口时硬件自动压入、异常返回时硬件自动弹出的字数。CM3 为 8，CM4+FPU 可为 26，单栈架构填 0。改了要同步改汇编中的压栈/弹栈寄存器列表 |
| `PORT_SW_FRAME_WORDS` | 软件压帧字数：切换时软件在汇编里额外压入、恢复时额外弹出的字数。CM3 为 8（R4-R11），CM0 为 4（R4-R7），单栈架构按 ABI 的 caller-saved + callee-saved + 返回地址 + 状态字计算。改了要同步两个汇编文件头常量表的 `CALLEE_SAVED_WORDS` 与 STMDB/LDMIA 寄存器列表。`port_thread_stack_init` 的软件帧行数已自动跟随 |
| `TE_32R_GUARD_WORDS` | 金丝深度（字数），一般不改。改了要同步两个汇编文件头常量表的 `TE_32R_GUARD_BYTES` |
| `PORT_STACK_ALIGN_BYTES` | 栈对齐字节数。AAPCS 为 8，RISC-V psABI 为 16。初始栈帧按此值向下取整 |

#### 两个物理量的三种组合 = 三种后端挡位

不设"线程模式开关"，也没有任何布尔能力位需要移植者声明。
两个数字的组合直接决定内核走哪条路径，开关与物理现实不可能失配：

| `PORT_HW_FRAME_WORDS` | `PORT_SW_FRAME_WORDS` | 挡位 | 典型架构 |
|---|---|---|---|
| > 0 | 0 | 全自动：硬件帧已覆盖全部易失寄存器，无需软件帧 | 硬件帧覆盖全部易失寄存器的内核 |
| > 0 | > 0 | 半自动：硬件压一部分，软件补齐其余 | Cortex-M3 / M4 |
| 0 | > 0 | 全手动：帧全靠软件搭 | RISC-V / Xtensa / MIPS / ARM7 |
| 0 | 0 | **非法**，断言 A13 编译期拦下 | — |

#### 能力位（由两个物理量推导，移植者不要改）

| 宏 | 推导自 | 说明 |
|----|--------|------|
| `PORT_HAS_DUAL_STACK` | `PORT_HW_FRAME_WORDS > 0` | 硬件压帧必然伴随异常返回自动切栈，故由硬件帧推导。决定中断专用栈、`port_get_psp`、`te_32r_ctx_migrate`、引导宏是否存在 |
| `PORT_HAS_HW_STACK_FRAME` | `PORT_HW_FRAME_WORDS > 0` | 硬件异常自动压帧 |
| `PORT_HAS_EXC_RETURN` | `PORT_HW_FRAME_WORDS > 0` | 异常返回自动切栈 |
| `PORT_HAS_ASM_BOUND_CHECK` | `PORT_HAS_DUAL_STACK` | 切换入口是汇编时，L1 边界检查在压栈前完成 |

能力位不再是"移植者填 1 或 0 的开关"，而是两个物理量的函数。
填错了数字，能力位跟着错，编译期断言立刻拦下——不存在"开关说支持、硬件其实不支持"的假开关。

#### 输出宏（自动推导，不要改）

| 宏 | 公式 | 说明 |
|----|------|--------|
| `TE_32R_SP_LIMIT` | `(GUARD_WORDS + SW_FRAME_WORDS) × 字宽` | L1 边界检查阈值（字节）。汇编端同名符号必须与此值一致 |
| `TE_32R_THREAD_MIN_STACK_WORDS` | `GUARD_WORDS + HW_FRAME_WORDS + SW_FRAME_WORDS + 运行余量字数` | 线程栈最小字数 |
| `TE_32R_ISR_STACK_MIN_WORDS` | `GUARD_WORDS + HW_FRAME_WORDS + SW_FRAME_WORDS + 调度余量字数` | 中断专用栈下界，断言 A21 校验 `TE_32R_ISR_STACK_WORDS` 不低于它 |

#### 汇编端常量的同步（人工核对）

汇编看不到 C 宏，只能手写数字。CM3 后端把 psc 偏移、压帧字数、金丝字节写在
`te_32r_port_cm3_keil.s` / `te_32r_port_cm3_gnu.s` 的文件头常量表里；
改 C 端 `PORT_SW_FRAME_WORDS` / `TE_32R_GUARD_WORDS` 时必须同步这两份常量表。
`PSC_*_OFFS` 由 A01a~A01e 兜底，压帧字数与金丝字节只靠人工核对。

#### 联动关系

```
输入（移植者只填这两个物理量）：
  PORT_HW_FRAME_WORDS        ← 架构决定
  PORT_SW_FRAME_WORDS        ← 架构决定

推导（自动）：
  PORT_HAS_DUAL_STACK        = HW_FRAME_WORDS > 0
  PORT_HAS_HW_STACK_FRAME    = HW_FRAME_WORDS > 0
  PORT_HAS_EXC_RETURN        = HW_FRAME_WORDS > 0
  PORT_HAS_ASM_BOUND_CHECK   = PORT_HAS_DUAL_STACK

输出（自动）：
  TE_32R_SP_LIMIT            = (GUARD_WORDS + SW_FRAME_WORDS) × 字宽
  TE_32R_THREAD_MIN_STACK_WORDS = GUARD_WORDS + HW_FRAME_WORDS + SW_FRAME_WORDS + 运行余量字数
  TE_32R_ISR_STACK_MIN_WORDS    = GUARD_WORDS + HW_FRAME_WORDS + SW_FRAME_WORDS + 调度余量字数
```

每个输出都是这两个输入的数学函数，改任一输入，输出与能力位自动重算。不存在假联动。

#### 高级配置入口（公式失效时）

极少数架构可能让公式失效（硬件帧字数与预期不同、压栈方式异常）。
此时可将输出宏改回硬编码，但必须三处写同一个值：

| 位置 | 符号 |
|------|------|
| `te_32r_port_config.h` | `TE_32R_SP_LIMIT` |
| `te_32r_port_cm3_keil.s` 文件头 | `TE_32R_SP_LIMIT` |
| `te_32r_port_cm3_gnu.s` 文件头 | `TE_32R_SP_LIMIT` |

### 4.2 `te_32r_config.h` — 用户应用配置

| 宏 | 架构相关？ | 说明 |
|----|-----------|------|
| `TE_32R_PROFILE` | 否 | 功能裁剪档位（MIN / STD / FULL），选档即完成整套开关配置 |
| `TE_32R_ISR_STACK_WORDS` | ⚠️ 是 | ISR 栈大小。属可覆盖的移植量：下界由移植配置派生为 `TE_32R_ISR_STACK_MIN_WORDS`，A21 校验不得低于它；在此之上按最坏中断嵌套深度加大。单栈后端不声明该数组 |
| `TE_32R_THREAD_PRIO_LEVELS` | 否 | 优先级级数（合法区间与二的幂要求由断言 A20 / A20a 锁定） |
| `TE_32R_THREAD_TIME_SLICE` | 否 | 时间片量子（tick 数），置零即禁用时间片、恢复 FIFO 语义 |
| `TE_32R_USE_MSGQ` / `_SEM` / `_MUTEX` / `_MUTEX_PI` / `_EVENT` / `_TIMER` / `_NOTIFY` | 否 | 各模块单独开关，默认由档位派生；优先级继承默认跟随互斥锁开关 |
| `TE_32R_GUARD_LEVEL` | 否 | 栈溢出检测层级：仅边界检查 / 再加线程栈金丝 / 三层全开 |
| `TASK_MSG_QUEUE_SIZE` | 否 | 队列容量（条数） |
| `TASK_MSG_DATA_SIZE` | 否 | 消息最大字节数 |
| `TE_32R_IDLE_HOOK` | 否 | 空闲钩子开关 |
| `TE_32R_TICK_HOOK` | 否 | 滴答钩子开关 |

### 4.3 汇编端常量（写在汇编文件头）

汇编无法 `#include` C 头文件，也不认两种方言混写，因此常量直接写在各自汇编文件头部的常量表里，
正文内不再散落数字：

| 方言 | 文件 | 常量表写法 |
|------|------|-----------|
| armasm（Keil AC5） | `te_32r_port_cm3_keil.s` | `符号 EQU 数值` |
| GNU as | `te_32r_port_cm3_gnu.s` | `.equ 符号, 数值` |

两份常量表逐项对应，且与 C 端的关系如下：

| 汇编符号 | C 端对应 | 保护机制 |
|---------|---------|---------|
| `PSC_CURRENT_OFFS` ~ `PSC_MAIN_SP_OFFS` | `offsetof(struct te_32r_psc, ...)` | A01a~A01e 锁死字面偏移，C 端布局一变即编译失败 |
| `CALLEE_SAVED_WORDS` | `PORT_SW_FRAME_WORDS` | 人工核对（汇编侧无编译期校验） |
| `TE_32R_GUARD_BYTES` | `TE_32R_GUARD_WORDS × 字宽` | 人工核对（同上） |
| `TE_32R_SP_LIMIT` | `TE_32R_SP_LIMIT` | 由上面两个量在两侧同式派生 |

同步检查命令：`grep -rn "CALLEE_SAVED_WORDS\|GUARD_BYTES" *.h *.s`

改任一数值时的三处同步清单：

1. `te_32r_port_config.h` 的权威宏 `PORT_SW_FRAME_WORDS` / `TE_32R_GUARD_WORDS`
2. `te_32r_port_cm3_keil.s` 文件头常量表
3. `te_32r_port_cm3_gnu.s` 文件头常量表

漏改第 2 或 3 步属于纯汇编侧改动，C 端编译无法察觉，仍需人工核对——
这是 C 与汇编边界上仅存的同步点（`PSC_*_OFFS` 由 A01a~A01e 兜底，
压帧字数与金丝字节只靠这处人工核对）。

### 4.4 其他架构相关常量

| 宏 | 所在文件 | 说明 |
|----|---------|------|
| `TE_32R_THREAD_WORDS` | `TE_32R.h` | TCB 大小（字数）。指针变宽或字段增删时需重算，sizeof 断言锁 A02 会自动检测 |

---

## 5. 移植步骤

### 第一步：改平台头

编辑 `te_32r_port_config.h`，把 `#include "stm32f10x.h"` 换成目标芯片的头文件。
该头文件必须提供 `SCB`、`SysTick`、`NVIC_SetPriority`、`__get_PRIMASK`、`__disable_irq`
等 CMSIS 核心符号；`te_32r_platform.h` 不需要改动。

### 第二步：改移植配置

编辑 `te_32r_port_config.h`，把 `PORT_HW_FRAME_WORDS` 和 `PORT_SW_FRAME_WORDS`
改成目标架构的两个物理量。能力位、`TE_32R_SP_LIMIT`、`TE_32R_THREAD_MIN_STACK_WORDS`
全部自动重算，不用手改。

两个都填 0 会被断言 A13 直接拦下；只填一个也是合法挡位，见 4.1 的挡位表。

### 第三步：重写 port .c 文件

新建 `te_32r_port_xxx.c`（xxx = 架构名），实现全部 port 函数：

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

数一个无符号整数的前导零个数。位图常数级派发用它找最高优先级。

| 架构 | 实现方式 |
|------|---------|
| Cortex-M3/4 | `__CLZ(v)` — 单周期指令 |
| Cortex-M0 | 软件查表（无 CLZ 指令） |
| RISC-V (B 扩展) | `__builtin_clz(v)` |
| RISC-V (无 B) | 软件查表 |

软件查表参考实现（按半字、字节、半字节逐级折半，末级查表）：

```c
uint32_t port_clz(uint32_t v)
{
    uint32_t n = 0u;
    /* 逐级判断 v 的高位段是否全零，是则左移并把位数计入 n */
    if (v < (1ul << 16)) { n += 16u; v <<= 16; }
    if (v < (1ul << 24)) { n +=  8u; v <<=  8; }
    if (v < (1ul << 28)) { n +=  4u; v <<=  4; }
    n += clz_nibble_table[v >> 28];   /* 末级：半字节查表 */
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
| Cortex-M3 | `NVIC_SetPriority(PendSV_IRQn, ...)`，优先级传"全 1"值 |
| Cortex-M0 | 同上 |
| RISC-V | 设置软件中断最低优先级 |

给 `NVIC_SetPriority` 传一个"全 1"的优先级值即可：CMSIS 会按芯片实际实现的
优先级位数做截断，不同芯片的优先级位数不同，传全 1 总能落到最低档，无需手算。

#### `port_systick_init` — 配系统节拍

SysTick 优先级设最高，保证节拍精度。

**⚠️ 顺序不能换！** `SysTick_Config()` 内部会调 `NVIC_SetPriority` 设最低优先级，
必须先调 `SysTick_Config`，再设优先级——后设的赢。

```c
void port_systick_init(uint32_t hz)
{
    /* 先配定时器（SysTick_Config 内部会把优先级设成最低） */
    (void)SysTick_Config(SystemCoreClock / hz);
    /* 再覆盖成最高优先级（最高优先级 = 优先级数值最小，用 CMSIS 的极值宏） */
    NVIC_SetPriority(SysTick_IRQn, SYSTICK_PRIO_HIGHEST);
}
```

> 其中 `SYSTICK_PRIO_HIGHEST` 代表"最高优先级"对应的数值，实际写代码时取
> 该芯片 CMSIS 里表示最高优先级的那个值（最高优先级即数值最小的一档）。
> 之所以"后设的赢"，是因为 `NVIC_SetPriority` 直接写寄存器、后写覆盖先写；
> 而 `SysTick_Config` 只在内部设一次，所以必须放在前面。

#### `port_thread_stack_init` — 构造初始栈帧

**最关键的移植点。** 帧布局必须与汇编恢复路径严格互补。

Cortex-M3 布局（高地址 → 低地址）：

```
┌──────────┐
│ xPSR     │  Thumb 位必须置 1（CM3 硬性要求，否则异常返回即故障）
│ PC       │  entry | 1（线程入口，末位保 Thumb）
│ LR       │  trap | 1（兜底返回地址——线程体 return 了就跳到 trap 死循环）
│ R12      │  清零
│ R3       │  清零
│ R2       │  清零
│ R1       │  清零
│ R0       │  清零        ← 硬件异常帧（CPU 自动压入的固定格式，字数由架构决定）
├──────────┤
│ R11      │  清零
│ ...      │  清零
│ R4       │  清零        ← 软件帧（数量由 PORT_SW_FRAME_WORDS 决定）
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
寄存器数量多、上下文压栈深的架构，这块栈要相应放大；具体大小按实测确定。
该项可覆盖，但不得低于移植配置派生的 `TE_32R_ISR_STACK_MIN_WORDS`，断言 A21 负责把关。

### 第六步：验证

- [ ] 全部编译期断言通过（`te_32r_assert.h` 里的 A0x / A1x / A2x / A3x 各组）
- [ ] `TE_32R_THREAD_WORDS` 与新 TCB 大小一致（断言锁 A02 自动检测）
- [ ] C 端与汇编端常量一致：`grep -rn "CALLEE_SAVED_WORDS\|GUARD_BYTES" *.h *.s`
- [ ] 机制层零架构符号：`grep -r "__CLZ\|__disable_irq\|__get_PSP\|stm32f10x" TE_32R.c te_32r_stack_fault.c te_32r_msgq.c`
- [ ] 全线程 + 中断轰炸场景下调度语义无回归

---

## 6. 架构差异速查表

### 6.1 后端对内核的四类契约

内核只通过 `port_*` 函数族和 psc 通信区与硬件打交道。无论什么架构，后端都必须满足
下面四类契约；适配新硬件，本质是把这四类契约在新架构上重新满足，而不是改内核。

| 契约 | 内容 | 违约后果 |
|------|------|---------|
| **数据契约** | psc 五个字段：`current` / `stack_base` / `saved_sp` / `target_sp` / `main_sp`，顺序与偏移由断言 A01a~A01e 逐字段锁死 | 汇编按偏移访问，错位即崩 |
| **时序契约** | 汇编存现场并写 `saved_sp` → C 决策并写 `target_sp` → 汇编读 `target_sp` 恢复 | 多存或少弹一个字，栈即错位 |
| **初始化契约** | `port_thread_stack_init` 造的初始帧，与恢复路径逐字互补 | 首次派发落不到 `entry` |
| **触发器契约** | `port_request_dispatch` 必须是最低优先级、可挂起、在所有 ISR 退完后执行的软中断 | 切换延迟不可控，或在 ISR 中途切换 |

### 6.2 三要素与能力位

上下文切换依赖三要素同时成立，它们在 `te_32r_port_config.h` 里以能力位的形式体现，
但这些能力位由两个压帧字数自动推导，移植者不填、也填不了：

| 能力位 | Cortex-M 的机制 | 单栈架构的现实 |
|--------|----------------|---------------|
| `PORT_HAS_DUAL_STACK` | MSP 给中断、PSP 给线程，`CONTROL` 位一行切换 | RISC-V / Xtensa / MIPS 只有一个 `sp`；ARM7 靠**处理器模式**分栈（IRQ 模式自带 R13），不是通用双栈 |
| `PORT_HAS_HW_STACK_FRAME` | 异常入口自动压 R0-R3 / R12 / LR / PC / xPSR 共 8 字 | 一个都不压，只把返回地址存进 `mepc` / `EPC` / `ra` |
| `PORT_HAS_EXC_RETURN` | `BX LR` 携带 `0xFFFFFFFD`，硬件自动切栈并弹帧 | 无此语义，`mret` 只按 `mepc` 跳回 |
| `PORT_HAS_ASM_BOUND_CHECK` | PendSV 入口可在压栈前做 SP 边界比较 | 可在软中断入口做，但帧更大、阈值需重算 |

**最关键的一条差异**：Cortex-M 的硬件帧恰好等于"调用者保存寄存器集 + PC + xPSR"，
所以汇编只需手动存 callee-saved（`STMDB {R4-R11}`），其余全由硬件完成。
单栈架构没有这份便利——后端必须自己把**调用者保存集 + 返回地址 + 状态字**压进软件帧，
这就是 RISC-V 需要额外压 `ra` 与 `t0-t6` / `a0-a7` 的原因。

> 断言 A13~A15 现在只校验两个物理量的合法性：不同时为 0、各自为 0 或至少 4 字。
> 四个布尔能力位已被删除——它们由两个物理量推导（见 4.1），不存在"开关说支持、
> 硬件其实不支持"的假开关。双栈与单栈的差异不靠断言分支，而靠推导出的能力位
> 自动决定机制层走哪条路径：中断专用栈、`port_get_psp`、`te_32r_ctx_migrate`、
> 引导宏、L3 ISR 金丝都只在双栈后端存在，单栈后端自动退化为两层检测，
> 机制层调用点无需任何条件编译。

### 6.3 同族差异速查（Cortex-M 系）

| 项目 | Cortex-M0 | Cortex-M3 | Cortex-M4(FPU) |
|------|-----------|-----------|-----------------|
| callee-saved | R4-R7 | R4-R11 | R4-R11 + S16-S31 |
| `PORT_SW_FRAME_WORDS` | 4 | 8 | 24 |
| `PORT_HW_FRAME_WORDS` | 8 | 8 | 8（FPU 惰性压栈使帧长可变） |
| 软件中断 | PendSV | PendSV | PendSV |
| 临界区 | PRIMASK | PRIMASK | BASEPRI / PRIMASK |
| 异常返回 | EXC_RETURN | EXC_RETURN | EXC_RETURN |
| CLZ | 软查表（无 CLZ 指令） | 硬件指令 | 硬件指令 |
| 能否接入当前后端 | 可 | 可 | 可 |

**SP_LIMIT 计算公式：**

```
SP_LIMIT = (TE_32R_GUARD_WORDS + PORT_SW_FRAME_WORDS) × 字宽
```

软件帧字数由架构决定（见上表寄存器列），代入公式即得阈值——
移植者不要手算结果再写死，改 `PORT_SW_FRAME_WORDS` 让宏自动重算即可。
硬件帧不在阈值内：异常入口时硬件帧已压在阈值之上，边界检查只需覆盖软件帧。

### 6.4 跨族：从"异常返回式切换"改为"软件帧 + 显式切换点"

这是跨族适配的**唯一实质变化**，其余都是它的推论。

| 维度 | Cortex-M 模型 | 单栈架构模型 |
|------|--------------|-------------|
| 切换时机 | 任意位置都可抢占（硬件保存 PC，天然安全） | 只能在后端自己选定的切换点：软中断入口，或显式 `yield` 调用点 |
| 现场保存者 | 硬件存调用者集，后端存 callee-saved | 后端**全部自己存** |
| 帧大小 | `PORT_HW_FRAME_WORDS`（8）+ `PORT_SW_FRAME_WORDS`（8） | `PORT_HW_FRAME_WORDS` = 0，`PORT_SW_FRAME_WORDS` = 调用者集 + callee-saved + 返回地址 + 状态，通常 20~30 字 |
| 恢复方式 | `BX LR` 带 EXC_RETURN，硬件弹帧 | 后端 `LDMIA` 弹全部通用寄存器，再按保存的返回地址跳回 |
| 首次派发 | 伪造硬件帧，`xPSR` 置 Thumb 位 | 伪造**完整软件帧**，PC 槽填 `entry` |
| 非法返回兜底 | 帧内 LR 槽填 `trap` | 帧内**返回地址槽**填 `trap`（RISC-V 为 `ra`，MIPS 为 `ra`，ARM7 为 `lr`） |

后端设计只需回答三个问题：

1. **切换点在哪？** 必须在"寄存器状态可完整描述"的位置。Cortex-M 靠硬件帧保证任意点皆可；
   单栈架构只能靠软中断入口——中断入口处架构约定"现场可由软件重建"。
2. **谁存调用者寄存器？** 后端自己，且必须与目标 ABI 的 caller-saved 集合严格对齐，
   少存一个即被中断的表达式算错。
3. **中断跑在谁的栈上？** 见 6.6，这是单栈架构最容易踩坑的地方。

### 6.5 逐项 port 函数的适配要点

| port 函数 | Cortex-M 实现 | 跨族适配要点 |
|-----------|--------------|-------------|
| `port_request_dispatch` | 置位 PendSV | 改为"最低优先级软中断"：RISC-V 用 CLINT 的 `msip`，Xtensa 用软中断级，MIPS 用 IP 位。三个要求不变：最低优先级、可挂起、重复请求幂等（硬件不合并时由后端自行保证） |
| `port_critical_enter` / `exit` | 读 PRIMASK → 关中断 → 返回旧值 | RISC-V 须用 `csrrc` **原子地**读清 `mstatus.MIE`（分两步读-清会被中断插入）；ARM7 需保存 `CPSR` 的 I/F 两位。嵌套安全的判据不变：内层 `exit` 看到的旧值必须是"已关"，否则误开 |
| `port_critical_disable` | 无条件 `__disable_irq` | 同上，只是不保存旧值。注意部分架构关中断会连带停掉 tick，事故路径可接受，正常路径不可这么用 |
| `port_clz` | M3 用 `__CLZ`；M0 软查表 | RISC-V 有 B 扩展用 `clz`，否则软件折半查表；ARM7 用 `__clz`（ARMv5 起具备）。语义不变：位图 O(1) 派发靠它 |
| `port_systick_init` | `SysTick_Config` + 覆盖为最高优先级 | 换成机器定时器（RISC-V `mtime` / `mtimecmp`）或通用定时器。顺序坑同样存在：先配定时器再设优先级，且 tick 中断须为最高优先级，否则节拍漂移 |
| `port_dispatch_backend_init` | PendSV 设最低优先级 | 软中断设最低优先级 + 清挂起位 + 使能中断源。漏清挂起位会导致启动瞬间多一次空切换 |
| `port_get_psp` | 读 PSP | 单栈架构直接读 `sp`。它只被 `start()` 用来记录主上下文 SP，语义不变 |
| `port_thread_stack_init` | 硬件帧 + 软件帧 | 帧需重新设计：调用者集 + callee-saved + 返回地址槽 + 状态字，并按目标 ABI 对齐 |
| `te_32r_ctx_migrate` | 主上下文迁 PSP，MSP 切 ISR 栈 | 单栈架构给**空实现**即可，`TE_32R.c` 因此仍可零改动 |

### 6.6 单栈的连锁反应

Cortex-M 的中断专用栈是白送的：`te_32r_ctx_migrate` 把 MSP 指向 `te_32r_isr_stack`，
于是 ISR 与 PendSV 都跑在这块独立栈上。单栈架构里**中断直接吃掉被打断线程的栈**，
由此产生四处连带影响——其中 ② 与 ④ 已由能力位推导自动吸收，移植者无需改配置：

**① 线程栈最小字数公式要改。** 当前 `TE_32R_THREAD_MIN_STACK_WORDS` 为
"金丝 + 硬件帧 + 软件帧 + 16(余量)"，前提是"中断不占线程栈"。
单栈后端必须把**最坏中断嵌套深度**与**本架构软件帧字数**计入，改为
"线程自身帧 + 最坏 ISR 嵌套 + 余量"。该值只能按目标芯片实际中断嵌套计算，不能照抄 8。

**② L3 自动退化，无需改配置。** L3 校验的是 `te_32r_isr_stack[0..3]` 的金丝；
单栈架构下这块栈不存在，机制层调用点不变——`te_32r_stack_fault.c` 已按
`PORT_HAS_DUAL_STACK` 分支：双栈后端刷金丝并逐字校验，单栈后端
`te_32r_paint_isr_guard` 为空实现、`te_32r_check_isr_guard` 恒返回 1。
`TE_32R_GUARD_LEVEL` 仍可填 3，语义自动收为"两层检测"，移植者不必动它。

**③ L1 的检查阈值要重算。** 当前 L1 判据是 `SP < stack_base + SP_LIMIT`，
其中 `SP_LIMIT = 金丝字节 + 软件帧字节`。单栈架构下即将压入的软件帧更大，
`SP_LIMIT` 随 `PORT_SW_FRAME_WORDS` 自动重算，改宏即可，不必手写数字。
另需注意：**升序栈架构**（栈向高地址增长）必须把比较方向反过来，现有实现写死了降序栈假设。

**④ ISR 栈配置项随能力位走。** `TE_32R_ISR_STACK_WORDS` 在单栈后端无意义，
`te_32r_assert.h` 的 A21 已整体包在 `#if PORT_HAS_DUAL_STACK` 内，单栈后端
根本不参与编译；ARM7 这类"模式分栈"架构仍提供中断专用栈，能力位为真，A21 照常生效。
该项的下界不再写死数字，而是由 `TE_32R_ISR_STACK_MIN_WORDS` 按金丝与两帧自动派生，
移植者只需保证它不低于该下界，再按最坏中断嵌套深度向上调整。

### 6.7 三个典型非 Cortex-M 架构的映射

| 架构 | 切换点 | 软件帧大致构成 | 临界区 | 特别注意 |
|------|--------|---------------|--------|---------|
| **RISC-V (rv32)** | 软中断（`msip`）+ 显式 `yield` 点 | `ra` + `t0-t6` + `a0-a7` + `mepc` + `mstatus`，约 17~20 字 | `mstatus.MIE`，须用 `csrrc` 原子读清 | psABI 要求过程调用 **16 字节**对齐，比 Cortex-M 的 8 更严；无 B 扩展时 `clz` 需软件实现 |
| **Xtensa（如 ESP32）** | 软中断级 + 显式 `yield` 点 | 窗口化 ABI 下由寄存器窗口决定帧形态，`a0-a15` + PS/PC | `PS.INTLEVEL` 分级屏蔽 | 窗口溢出异常（WindowOverflow）会额外吃栈，线程栈最小值必须计入，这是 Xtensa 独有的坑 |
| **ARM7TDMI / ARM9** | IRQ 或 SVC 模式入口 | `r0-r12` + `lr` + `spsr`，约 15 字 | `CPSR` 的 I / F 两位 | 有模式分栈（IRQ 模式自带 R13），最接近 Cortex-M，可复用"ISR 栈"概念；但无硬件帧、无 EXC_RETURN，Thumb 态跳转须用 `BX` 而非 EXC_RETURN 语义 |

**共性**：三者都没有 EXC_RETURN，都没有 8 字硬件帧，都必须自己保存调用者集。
差异只在"帧里装哪几个寄存器、如何对齐、如何屏蔽中断"。

### 6.8 文件级工作量

| 文件 | CM0 / CM4 同族 | 非 Cortex-M 跨族 |
|------|---------------|-----------------|
| `TE_32R.c` | 不改 | **不改**（`ctx_migrate` 给空实现即可） |
| `te_32r_stack_fault.c` | 不改 | 不改（L3 已被 `#if` 保护） |
| `te_32r_msgq.c` / `te_32r_list.c` | 不改 | 不改 |
| `TE_32R.h` / `te_32r_internal.h` / `te_32r_psc.h` | 不改 | 不改 |
| `te_32r_config.h` | 微调 ISR 栈大小 | 微调（L3 可能关闭） |
| `te_32r_port_config.h` | 改芯片头 + 两个压帧字数 | 改芯片头 + 两个压帧字数 |
| `te_32r_port.h` | 不改 | 不改（接口签名不变，能力位推导后 CM 专属声明自动消失） |
| `te_32r_port_xxx.c` | 重写 | 重写（语义更多：软件帧、全寄存器保存） |
| `te_32r_port_xxx.s` | 重写 | 重写（帧更大） |
| `te_32r_assert.h` | 不改 | **不改**（A13~A15 只校验两个物理量的合法性，与后端类型无关） |

### 6.9 后端完成的验收判据

后端是否写对，用下面七条不变量自查，任一条不成立即为错：

1. **帧互补**：`port_thread_stack_init` 压入的字数，与汇编恢复路径弹出的字数逐字相等且顺序相反。
2. **首次派发**：第一个线程首次被派发时，PC 必须落在 `entry`，而不是 `trap` 或 0。
3. **兜底可达**：让线程入口 `return`，必须命中 `_thread_trap`（次序为关中断 → 记录 → 钩子 → 停机）。
4. **SP 单调**：一次完整"抢占 → 恢复"后，线程 SP 回到抢占前的原值，不多不少。
5. **嵌套临界区**：三层嵌套后中断状态须恢复到最外层原值，内层不得误开。
6. **tick 不丢**：`port_systick_init` 之后 `tick` 单调递增，切换期间不掉拍。
7. **ISR 延迟有界**：`port_request_dispatch` 置位后，切换必须在所有更高优先级 ISR 退完后立即发生，不得拖到下一个 tick。

第 1、4 条靠帧字数算术核对即可；第 2、3 条靠串口打印入口标记即可判断；
第 5、6、7 条靠计数器验证。全部无需逻辑分析仪。

---

## 7. TCB 布局与偏移锁

TCB 字段顺序是 port 契约，**严禁随意改动**。新字段只能往尾部加，不能往中间插。

当前 TCB 字段顺序（从上到下）：

| 字段 | 类型 | 说明 |
|------|------|------|
| entry | `void (*)(void)` | 线程入口 |
| stack | `uint32_t *` | 栈基址 |
| stack_words | `uint16_t` | 栈大小（字） |
| prio | `uint8_t` | 固有优先级 |
| state | `uint8_t` | ThreadState_t |
| sp | `uint32_t` | 上下文指针 |
| wake_tick | `uint64_t` | 绝对唤醒时刻 |
| slice_end | `uint64_t` | 时间片到期时刻 |
| wait_obj | `void *` | 等待的对象 |
| queue | `TE_32R_Queue_t *` | 绑定邮箱 |
| state_node | `te_32r_list_node_t` | 就绪/延时链节点 |
| event_node | `te_32r_list_node_t` | 信号量/互斥锁/事件等待链节点 |
| boost_prio | `uint8_t` | 生效优先级（优先级继承） |
| notify_pending | `uint8_t` | 通知待取标志 |
| wait_mode | `uint8_t` | 事件等待模式 |
| _pad3 | `uint8_t[1]` | 对齐填充 |
| held_head | `struct __te_32r_mutex *` | 持有互斥锁单链头 |
| wait_flags | `uint32_t` | 事件等待位模式 |
| notify | `uint32_t` | 通知值 |

编译期断言锁按组分布：

`te_32r_assert.h`（由 `te_32r_platform.h` 统一引入）：

| 断言组 | 检查内容 |
|------|---------|
| A01 | psc 结构大小与逐字段偏移锁（A01a~A01e） |
| A10 / A11 | 软件帧 / 硬件压帧字数上界 |
| A12 | 金丝区深度下界（置零即关闭 L2） |
| A13~A15 | 两个物理量的合法性：不可同时为 0、各自为 0 或至少 4 字 |
| A17 | 栈溢出检测层级合法范围 |
| A20 / A20a | 优先级级数合法范围 + 是否为二的幂 |
| A21 | ISR 栈大小不低于 `TE_32R_ISR_STACK_MIN_WORDS` 派生下界 |
| A22 | 时间片量子上界（合理性子门） |
| A23 | 优先级继承必须依赖互斥锁模块 |
| A24 | 功能裁剪档位合法范围 |
| A30 / A31 | 队列容量与单条消息长度合法范围 |

`te_32r_internal.h`：

| 断言 | 检查内容 |
|------|---------|
| A02 | `sizeof(TCB) == THREAD_WORDS × 字宽` |

新架构如果改变了指针对齐（如指针位宽变化），sizeof 断言会编译报错，
按实际大小更新 `TE_32R_THREAD_WORDS` 即可。

---

## 8. 临界区使用注意

临界区由三段宏配合完成：

| 宏 | 作用 |
|----|------|
| `TE_32R_CRITICAL_VAR` | 声明一个保存中断状态的局部变量 |
| `TE_32R_ENTER_CRITICAL()` | 关中断，把旧状态存入该变量 |
| `TE_32R_EXIT_CRITICAL()` | 按旧状态恢复中断 |

三段必须成对出现在同一个块作用域里：

```c
void my_func(void)
{
    TE_32R_CRITICAL_VAR;
    TE_32R_ENTER_CRITICAL();
    /* 临界区 */
    TE_32R_EXIT_CRITICAL();
}
```

之所以拆成三段而不是让 ENTER 自己声明变量，是为了避开三个语法陷阱：

- 同一作用域出现两处临界区时变量声明重复——各自用 `{ }` 包一层即可
- `if` 后接单语句体时，宏展开成多条语句会破坏结构——三段式让每个宏保持单条语句
- `switch` 的 `case` 标签后直接声明变量，跨标签跳转会跳过初始化——变量声明位置由 `TE_32R_CRITICAL_VAR` 显式控制

嵌套临界区安全——保存/恢复式实现，内层 EXIT 看到旧状态是关中断的，不会误开。

---

## 9. ISR 栈对齐要求

`te_32r_isr_stack` 必须按架构要求的边界对齐，否则硬件压栈可能错位。

| 架构 | 对齐要求 | 声明方式 |
|------|----------|---------|
| Cortex-M | 按 AAPCS 规定的栈对齐边界 | `PORT_ALIGNED(对齐值)` |
| RISC-V (rv32) | 按 ABI 规定的栈对齐边界（查手册） | `PORT_ALIGNED(对齐值)` |

当前实现（Cortex-M3）：`te_32r_isr_stack` 按 AAPCS 要求的栈对齐边界声明，
对齐值直接写在 `te_32r_port_cm3.c` 的 `PORT_ALIGNED(...)` 里，看代码即可确认。

---

## 10. 栈溢出检测三层体系

| 层级 | 检测点 | 检测时机 | 检测内容 |
|------|--------|---------|---------|
| L1 | PendSV 保存阶段 | 每次上下文切换 | SP 越过 `stack_base + SP_LIMIT` → 事故 |
| L2 | 线程栈金丝 | 派发目标线程前 / 水位扫描 | 栈底金丝魔数被覆盖 → 溢出 |
| L3 | ISR 栈金丝 | 调度决策前 | ISR 栈底金丝被覆盖 → 溢出 |

层级由 `TE_32R_GUARD_LEVEL` 选择：层级不够的检测不参与编译，校验开销为零。
但金丝区本身始终按 `TE_32R_GUARD_WORDS` 计入最小栈字数——断言 A12 要求该深度不得为零，
所以关掉检测层级只省校验开销，不省栈空间。

事故入口行为：记录现场 → 调用用户钩子（中断仍开）→ 关中断 → 死循环（永不返回）。

> 与线程体返回兜底（`_thread_trap`）次序**相反**：后者运行在线程模式，必须先关中断。

用户钩子 `te_32r_stack_fault_hook()` 遵守**三禁一许**：
- **禁**自行改变中断状态
- **禁**调用内核 API
- **禁**不返回
- **许**读 `th_stack_fault` / `th_stack_fault_site` 做诊断输出

---

## 11. 移植检查清单

### 11.1 同族移植（Cortex-M 系）

- [ ] 编辑 `te_32r_port_config.h`，指向目标芯片头文件
- [ ] 编辑 `te_32r_port_config.h`，填 `PORT_HW_FRAME_WORDS` 与 `PORT_SW_FRAME_WORDS` 两个物理量
- [ ] 同步 `te_32r_port_cm3_keil.s` 文件头常量表的 `CALLEE_SAVED_WORDS` 与 `TE_32R_GUARD_BYTES`
- [ ] 同步 `te_32r_port_cm3_gnu.s` 文件头常量表的 `CALLEE_SAVED_WORDS` 与 `TE_32R_GUARD_BYTES`
- [ ] 修改汇编中 STMDB/LDMIA 寄存器列表
- [ ] 重写 `te_32r_port_xxx.c`：全部 port 函数
- [ ] 重写汇编：`te_32r_ctx_migrate` + 上下文切换 handler
- [ ] 实现 L1 边界检查（保存软件帧之前比较 SP）
- [ ] 按最坏中断嵌套深度核对 `TE_32R_ISR_STACK_WORDS`（在 `te_32r_config.h`，A21 校验不低于派生下界）
- [ ] 全部编译期断言通过（含 A01a~A01e 偏移锁与 A21 栈下界）
- [ ] C 端与汇编端常量一致：`grep -rn "CALLEE_SAVED_WORDS\|GUARD_BYTES" *.h *.s`
- [ ] 机制层零架构专有符号
- [ ] 全线程 + 中断轰炸场景下调度语义无回归

### 11.2 跨族移植（单栈后端）

同族清单全部适用，此外还需：

- [ ] 把 `PORT_HW_FRAME_WORDS` 填 0、`PORT_SW_FRAME_WORDS` 填软件帧实际字数（两者不可同时为 0）
- [ ] 确认能力位已自动推导为 0：中断专用栈、`port_get_psp`、`te_32r_ctx_migrate`、引导宏随之消失
- [ ] 重算 `TE_32R_SP_LIMIT`：按软件帧实际字数，而非"金丝 + callee-saved"
- [ ] 重算 `TE_32R_THREAD_MIN_STACK_WORDS`：计入最坏 ISR 嵌套深度与本架构软件帧字数
- [ ] 确认栈增长方向：升序栈须反转 L1 的比较方向
- [ ] 按 6.6② 处理 L3：单栈后端 `te_32r_check_isr_guard` 自动退化为恒返回 1、`te_32r_paint_isr_guard` 自动退化为空实现，机制层调用点无需改动
- [ ] 按 6.6④ 处理 `TE_32R_ISR_STACK_WORDS`：单栈后端不再声明、不再校验，模式分栈架构保留
- [ ] 按目标 ABI 重设 `PORT_STACK_ALIGN_BYTES`（RISC-V 为 16 字节，比 Cortex-M 的 8 更严）
- [ ] 按 6.9 的七条不变量逐条自查