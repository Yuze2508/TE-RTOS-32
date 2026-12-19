# TE_32R

面向 32 位 MCU 的纯抢占式实时内核。

## 核心特性

- **纯抢占调度** — 位图派发，高优先级线程随时打断低优先级
- **同级时间片轮转** — 量子可配置，置零即恢复 FIFO 语义
- **宽域 tick 计数** — 永不溢出，支持绝对相位延时
- **消息队列** — 一队一主，拷贝语义，ISR/线程均可发送
- **计数信号量** — 通知型（初始为空）/ 资源池型（初始为满）
- **互斥锁** — 优先级继承 + 嵌套获取
- **事件标志组** — 标志位等待，AND/OR 双模式 + 自动清除
- **软件定时器** — 单次/周期，回调在 ISR 上下文
- **线程通知** — 覆写语义，不占额外 RAM
- **三层栈溢出检测** — 汇编边界检查 + 线程栈金丝 + ISR 栈金丝
- **功能裁剪** — 三档预设（MIN / STD / FULL），关掉的模块不参与编译
- **PendSV 唯一内核入口** — 上下文存取在汇编，调度决策在 C，psc 通信区隔离
- **编译期布局断言锁** — 配置错误编译即炸，不等到运行

## 快速上手

> 本文档不给出任何具体数值。栈字数、延时周期等由应用按实测需求定义；
> 优先级一律用语义档位表达，不写裸数值——不同平台、不同编译器设置下
> 这些数值都不同，写死只会误导。下例中的 `WORKER_STACK_WORDS`、
> `PERIOD_TICKS` 即由应用自行定义。

```c
#include "TE_32R.h"

/* 优先级用语义档位名，不写裸数值 */
#define PRIO_WORKER   APP_PRIO_WORKER

static TE_32R_THREAD_DEF(worker_tcb);
static uint32_t worker_stack[WORKER_STACK_WORDS];

static void worker_entry(void)
{
    for (;;) {
        te32r.delay(PERIOD_TICKS);
    }
}

int main(void)
{
    TE_32R_Init();

    TE_32R_Config_t cfg = {
        .entry       = worker_entry,
        .stack       = worker_stack,
        .stack_words = WORKER_STACK_WORDS,
        .prio        = PRIO_WORKER,
        .queue       = NULL,
    };
    te32r.create(worker_tcb, &cfg);

    te32r.start();
    te32r.systick_init(TICK_HZ);

    for (;;) { __nop(); }
}

void SysTick_Handler(void)
{
    te32r.tick();
}
```

## 功能裁剪

`te_32r_config.h` 提供三档预设，选一档即完成整套开关配置：

| 档位 | 定位 | 包含能力 |
|------|------|---------|
| `TE_32R_PROFILE_MIN` | 最小内核 | 抢占调度、线程创建、延时、信号量 |
| `TE_32R_PROFILE_STD` | 标准内核 | MIN 全部能力 + 消息队列、互斥锁、线程通知 |
| `TE_32R_PROFILE_FULL` | 完整内核 | STD 全部能力 + 事件标志组、软件定时器 |

选档之后仍可逐个开关单独覆盖——被关掉的模块不仅在源码里被条件编译围栏挡住，
其源文件也不参与链接，不会给固件带来任何体积负担。
栈溢出检测层级、栈水位法等属于独立开关，不受档位影响。

## 文档

| 文档 | 内容 |
|------|------|
| [使用手册](TE_32R_使用手册.md) | API 总览、线程/队列/信号量/互斥锁/事件/定时器/通知用法、配置参考、错误码、常见陷阱与调试技巧 |
| [内核设计说明书](TE_32R_内核设计说明书.md) | 调度原理、三层世界、位图派发、延时链扫描、优先级继承机制、psc 通信区、栈溢出三层检测、TCB 布局与数据结构 |
| [移植指南](TE_32R_移植指南.md) | 机制/移植分离架构、port 函数族、汇编重写步骤、配置宏联动关系、架构差异速查表、移植检查清单 |

## 文件结构

```
TE_32R.h                  用户入口：类型、API、枚举
TE_32R.c                  调度器实现
te_32r_internal.h         TCB 完整定义 + 内部宏
te_32r_config.h           用户配置中心（含功能裁剪档位）
te_32r_psc.h              上下文切换通信区布局与偏移锁
te_32r_assert.h           编译期断言总入口
te_32r_platform.h         平台聚合头
te_32r_port.h             移植层接口 + 编译器抽象宏 + 临界区宏
te_32r_port_config.h      移植配置中心：芯片头 + 硬件/软件压帧字数
te_32r_port_cm3.c         Cortex-M3 移植实现（含 ISR 专用栈定义）
te_32r_port_cm3_gnu.s     PendSV 汇编（GNU 语法）
te_32r_port_cm3_keil.s    PendSV 汇编（Keil armasm）
te_32r_list.h / .c        通用双向链表
te_32r_msgq.c             消息队列操作
te_32r_stack_fault.c      栈溢出检测与事故兜底
```

## 硬件要求

- 32 位 MCU（当前移植：Cortex-M3；可扩展至 Cortex-M0/M4、RISC-V 等）
- 双栈指针（线程栈与主栈分离）——当前后端依赖此能力
- 支持 PendSV 或等效最低优先级软件中断
- SysTick 或等效节拍定时器