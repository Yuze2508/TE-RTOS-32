# TE_32R

面向 32 位 MCU 的纯抢占式实时内核。

## 核心特性

- **纯抢占调度** — O(1) 位图派发，高优先级线程随时打断低优先级
- **同级时间片轮转** — 可配置量子，0 = 禁用恢复 FIFO 语义
- **64 位 tick 域** — 永不溢出，支持绝对相位延时
- **消息队列** — 一队一主，拷贝语义，ISR/线程均可发送
- **计数信号量** — 通知型(初始0) / 资源池型(初始N)
- **互斥锁** — 优先级继承 + 嵌套获取
- **事件标志组** — 32 位标志，AND/OR 等待 + 自动清除
- **软件定时器** — 单次/周期，回调在 ISR 上下文
- **线程通知** — 覆写语义，零额外 RAM 开销
- **三层栈溢出检测** — L1 汇编边界检查 + L2 线程金丝 + L3 ISR 金丝
- **PendSV 唯一内核入口** — 上下文存取在汇编，调度决策在 C，psc 通信区隔离
- **编译期布局断言锁** — 配置错误编译即炸，不等到运行

## 快速上手

```c
#include "TE_32R.h"

static TE_32R_THREAD_DEF(worker_tcb);
static uint32_t worker_stack[64];

static void worker_entry(void)
{
    for (;;) {
        te32r.delay(100u);
    }
}

int main(void)
{
    TE_32R_Init();
    te32r.start();

    TE_32R_Config_t cfg = {
        .entry       = worker_entry,
        .stack       = worker_stack,
        .stack_words = 64,
        .prio        = 5,
        .queue       = NULL,
    };
    te32r.create(worker_tcb, &cfg);

    for (;;) { __nop(); }
}

void SysTick_Handler(void)
{
    te32r.tick();
}
```

## 文档

| 文档 | 内容 |
|------|------|
| [使用手册](TE_32R_使用手册.md) | API 总览、线程/队列/信号量/互斥锁/事件/定时器/通知用法、配置参考、错误码、常见陷阱与调试技巧 |
| [内核设计说明书](TE_32R_内核设计说明书.md) | 调度原理、三层世界、位图 O(1) 派发、延时链扫描、优先级继承机制、psc 通信区、栈溢出三层检测、TCB 布局与数据结构 |
| [移植指南](TE_32R_移植指南.md) | 机制/移植分离架构、9 个 port 函数、汇编重写步骤、配置宏联动关系、架构差异速查表、移植检查清单 |

## 文件结构

```
TE_32R.h                  用户入口：类型、API、枚举
TE_32R.c                  调度器实现
te_32r_internal.h         TCB 完整定义 + 内部宏
te_32r_config.h           用户配置中心
te_32r_platform.h         平台头 + 编译期断言
te_32r_port.h             移植层接口 + 临界区宏
te_32r_port_config.h      移植配置中心
te_32r_port_cm3.c         Cortex-M3 移植实现
te_32r_port_cm3_gnu.s     PendSV 汇编（GNU 语法）
te_32r_port_cm3_keil.s    PendSV 汇编（Keil armasm）
te_32r_list.h / .c        通用双向链表
te_32r_msgq.c             消息队列操作
te_32r_stack_fault.c      栈溢出检测与事故兜底
```

## 硬件要求

- 32 位 MCU（当前移植：Cortex-M3；可扩展至 Cortex-M0/M4、RISC-V 等）
- 支持 PendSV 或等效最低优先级软件中断
- SysTick 或等效节拍定时器