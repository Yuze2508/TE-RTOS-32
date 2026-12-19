# TE_32R 使用手册

## 目录

- [1. 内核概述](#1-内核概述)
  - [三层世界](#三层世界)
- [2. 快速上手](#2-快速上手)
  - [2.1 最小示例](#21-最小示例)
  - [2.2 启动顺序](#22-启动顺序)
- [3. API 总览](#3-api-总览)
  - [3.1 系统管理](#31-系统管理)
  - [3.2 线程管理](#32-线程管理)
  - [3.3 消息队列](#33-消息队列)
  - [3.4 信号量](#34-信号量)
  - [3.5 互斥锁](#35-互斥锁)
  - [3.6 事件标志组](#36-事件标志组)
  - [3.7 软件定时器](#37-软件定时器)
  - [3.8 线程通知](#38-线程通知)
- [4. 线程详解](#4-线程详解)
  - [4.1 创建线程](#41-创建线程)
  - [4.2 优先级约定](#42-优先级约定)
  - [4.3 线程入口函数](#43-线程入口函数)
  - [4.4 延时](#44-延时)
  - [4.5 让出 CPU](#45-让出-cpu)
- [5. 消息队列](#5-消息队列)
  - [5.1 一队一主规则](#51-一队一主规则)
  - [5.2 发送（任何上下文）](#52-发送任何上下文)
  - [5.3 接收（仅线程上下文）](#53-接收仅线程上下文)
- [6. 信号量](#6-信号量)
  - [6.1 通知型信号量（初始计数为空）](#61-通知型信号量初始计数为空)
  - [6.2 资源池型信号量（初始计数为资源个数）](#62-资源池型信号量初始计数为资源个数)
- [7. 互斥锁](#7-互斥锁)
  - [7.1 基本用法](#71-基本用法)
  - [7.2 优先级继承](#72-优先级继承)
  - [7.3 嵌套获取](#73-嵌套获取)
  - [7.4 注意事项](#74-注意事项)
- [8. 事件标志组](#8-事件标志组)
  - [8.1 基本用法](#81-基本用法)
  - [8.2 等待模式](#82-等待模式)
  - [8.3 自动清除](#83-自动清除)
  - [8.4 手动清除](#84-手动清除)
  - [8.5 内部机制](#85-内部机制)
- [9. 软件定时器](#9-软件定时器)
  - [9.1 周期定时器](#91-周期定时器)
  - [9.2 单次定时器](#92-单次定时器)
  - [9.3 回调上下文规则](#93-回调上下文规则)
  - [9.4 内部机制](#94-内部机制)
- [10. 线程通知](#10-线程通知)
  - [10.1 覆写语义](#101-覆写语义)
  - [10.2 连续发送](#102-连续发送)
- [11. 配置参考](#11-配置参考)
  - [11.1 功能裁剪档位](#111-功能裁剪档位)
  - [11.2 优先级档数选择](#112-优先级档数选择)
  - [11.3 时间片配置](#113-时间片配置)
  - [11.4 RAM 预算参考](#114-ram-预算参考)
- [12. 错误码](#12-错误码)
- [13. 线程状态](#13-线程状态)
  - [13.1 状态转换图](#131-状态转换图)
  - [13.2 首次派发](#132-首次派发)
  - [13.3 线程体非法返回](#133-线程体非法返回)
- [14. 栈溢出检测](#14-栈溢出检测)
  - [14.1 三层体系](#141-三层体系)
  - [14.2 栈水位查询](#142-栈水位查询)
  - [14.3 事故处理](#143-事故处理)
  - [14.4 栈内部布局](#144-栈内部布局)
  - [14.5 最小栈构成](#145-最小栈构成)
  - [14.6 三层检测完整流程](#146-三层检测完整流程)
- [15. 钩子](#15-钩子)
  - [15.1 空闲钩子](#151-空闲钩子)
  - [15.2 滴答钩子](#152-滴答钩子)
  - [15.3 线程返回钩子](#153-线程返回钩子)
- [16. 临界区](#16-临界区)
  - [注意事项](#注意事项)
- [17. 调度语义](#17-调度语义)
  - [17.1 抢占规则](#171-抢占规则)
  - [17.2 线程纪律](#172-线程纪律)
  - [17.3 优先级依赖律](#173-优先级依赖律)
  - [17.4 决策表](#174-决策表)
  - [17.5 位图常数级派发](#175-位图常数级派发)
  - [17.6 延时链升序扫描](#176-延时链升序扫描)
  - [17.7 上下文切换完整流程](#177-上下文切换完整流程)
  - [17.8 psc 通信区](#178-psc-通信区)
- [18. 常见模式](#18-常见模式)
  - [18.1 ISR → 线程（消息传递）](#181-isr-线程消息传递)
  - [18.2 ISR → 线程（信号量通知）](#182-isr-线程信号量通知)
  - [18.3 生产者-消费者（互斥锁保护共享资源）](#183-生产者-消费者互斥锁保护共享资源)
  - [18.4 多线程同步（事件标志组）](#184-多线程同步事件标志组)
  - [18.5 周期定时任务](#185-周期定时任务)
- [19. 常见陷阱](#19-常见陷阱)
  - [19.1 线程入口 return](#191-线程入口-return)
  - [19.2 ISR 中调阻塞 API](#192-isr-中调阻塞-api)
  - [19.3 队列未清零](#193-队列未清零)
  - [19.4 栈太小](#194-栈太小)
  - [19.5 忙等](#195-忙等)
- [20. 调试技巧](#20-调试技巧)
  - [20.1 栈水位检查](#201-栈水位检查)
  - [20.2 线程计数](#202-线程计数)
  - [20.3 当前线程](#203-当前线程)
  - [20.4 栈溢出诊断](#204-栈溢出诊断)
- [21. 超时赛跑机制](#21-超时赛跑机制)
  - [21.1 两条唤醒路径](#211-两条唤醒路径)
  - [21.2 统一裁决方式](#212-统一裁决方式)
  - [21.3 各 API 赛跑细节](#213-各-api-赛跑细节)
- [22. 设计决策](#22-设计决策)
  - [22.1 PendSV 唯一入口](#221-pendsv-唯一入口)
  - [22.2 一队一主](#222-一队一主)
  - [22.3 宽位 tick 域](#223-宽位-tick-域)
  - [22.4 保存/恢复式临界区](#224-保存恢复式临界区)
  - [22.5 编译期断言锁](#225-编译期断言锁)

## 1. 内核概述

TE_32R 是一个面向 32 位 MCU 的纯抢占式实时内核，核心特性：

- **纯抢占调度** — 高优先级线程随时打断低优先级，位图派发，耗时不随线程数增长
- **同级时间片轮转** — 可配置量子（关闭即恢复 FIFO 语义）
- **消息队列** — 一队一主，ISR/线程均可发送，线程阻塞接收
- **计数信号量** — 通知型（初始计数为空）/ 资源池型（初始计数为资源个数）
- **互斥锁** — 带优先级继承 + 嵌套获取
- **事件标志组** — 标志位整型，AND/OR 等待 + 自动清除
- **软件定时器** — 单次/周期，回调在 ISR 上下文
- **线程通知** — 覆写语义，轻量级线程间信号
- **三层栈溢出检测** — L1 边界检查 + L2 线程栈金丝 + L3 ISR 栈金丝
- **宽位宽 tick 域** — 实际使用中不会溢出，支持绝对相位延时

### 三层世界

```mermaid
flowchart TD
    ISR["🔴 ISR 层<br/>SysTick 推进时间轴，请调度器来一趟<br/><b>最高优先级</b>"]
    THREAD["🟡 线程层<br/>N 个抢占线程，优先级按档位从低到高<br/><b>数值越大越高</b>"]
    MAIN["🟢 主上下文<br/>裸 main 循环，最低档，无 TCB<br/><b>随时可被线程抢占</b>"]

    ISR -.- THREAD -.- MAIN

    style ISR fill:#ffebee,stroke:#e53935,stroke-width:2px
    style THREAD fill:#fff8e1,stroke:#f9a825,stroke-width:2px
    style MAIN fill:#e8f5e9,stroke:#43a047,stroke-width:2px
```

---

## 2. 快速上手

### 2.1 最小示例

```c
#include "stm32f10x.h"
#include "TE_32R.h"

/* 定义线程资源 */
static TE_32R_THREAD_DEF(worker_tcb);
static uint32_t worker_stack[STACK_WORDS];   /* 栈大小由你定义的常量决定 */
static TE_32R_Queue_t worker_q;         /* 绑定邮箱（不需要消息可省略并传 NULL） */

static void worker_entry(void)
{
    for (;;)
    {
        /* 线程工作 */
        te32r.delay(DELAY_TICKS);       /* 延时若干个 tick */
    }
}

int main(void)
{
    TE_32R_Init();                       /* 初始化内核内部状态 + ISR 栈金丝 */

    /* 创建线程（启动前创建，start() 时统一引爆） */
    TE_32R_Config_t cfg = {
        .entry       = worker_entry,
        .stack       = worker_stack,
        .stack_words = STACK_WORDS,
        .prio        = PRIO,
        .queue       = &worker_q,
    };
    te32r.create(worker_tcb, &cfg);

    te32r.start();                       /* 启动调度器 */

    te32r.systick_init(TICK_HZ);         /* 启动后配置系统节拍频率 */

    /* main 继续运行（最低档主上下文） */
    for (;;) { __nop(); }
}

void SysTick_Handler(void)
{
    te32r.tick();                        /* 驱动内核时间轴 */
}
```

### 2.2 启动顺序

```
main()
  │
  ├─ TE_32R_Init()          ← 初始化内核内部状态 + ISR 栈金丝（L3 检测依赖此调用）
  │
  ├─ te32r.create(...)      ← 创建线程（DORMANT → READY，挂入就绪链）
  │
  ├─ te32r.start()          ← 启动调度器、迁移上下文到专用栈
  │                           此后 main 继续跑（最低档），可被线程抢占
  │
  ├─ te32r.systick_init(hz) ← 配置系统节拍频率（必须在 start 之后调用）
  │
  └─ for(;;) {}             ← 主上下文循环
```

**关键：** `TE_32R_Init()` 必须先于 `create()`——它会清零内核内部状态；
`create()` 在 `start()` 之后调用同样合法（启动后注册会立即请求调度），
但启动前统一创建、再一次性启动，是更清晰的做法。
`te32r.tick()` 必须在 SysTick 中断中调用，否则时间轴不推进。

---

## 3. API 总览

所有 API 通过全局只读结构体 `te32r` 调用：

```c
extern const TE_32R_API_t te32r;
```

> **裁剪与 API 表的关系：** 未启用的模块，其函数不编译、API 表里也没有对应成员，
> 调用即编译报错——不会静默失败。档位与单项开关见 §11.1。

### 3.1 系统管理

| API | 上下文 | 说明 |
|-----|--------|------|
| `te32r.start()` | 仅 main | 启动调度器，迁移上下文 |
| `te32r.tick()` | 仅 ISR | 推进时间轴（SysTick 中调用） |
| `te32r.tick_get()` | 任何 | 获取当前 tick（宽位宽） |
| `te32r.next_wake()` | 任何 | 最近一个定时唤醒的绝对 tick（延时链头）；无延时线程时返回最大值 |
| `te32r.systick_init(hz)` | 仅 main | 配置系统节拍频率 |

### 3.2 线程管理

| API | 上下文 | 说明 |
|-----|--------|------|
| `te32r.create(t, &cfg)` | 任何 | 创建线程 |
| `te32r.delay(ticks)` | 仅线程 | 延时阻塞 |
| `te32r.delay_until(abs_tick)` | 仅线程 | 绝对相位延时 |
| `te32r.yield()` | 仅线程 | 让出 CPU |
| `te32r.self()` | 任何 | 获取当前线程 TCB |
| `te32r.stack_used(t)` | 任何 | 栈水位（字数） |
| `te32r.count()` | 任何 | 已创建线程总数 |

### 3.3 消息队列

| API | 上下文 | 说明 |
|-----|--------|------|
| `te32r.queue_send(target, data, len)` | 任何 | 发消息（不阻塞） |
| `te32r.queue_receive(data, &len)` | 仅线程 | 收消息（阻塞） |
| `te32r.queue_receive_to(data, &len, ticks)` | 仅线程 | 带超时收消息 |

### 3.4 信号量

| API | 上下文 | 说明 |
|-----|--------|------|
| `te32r.sem_init(sem, count)` | 任何 | 初始化信号量 |
| `te32r.sem_wait(sem)` | 仅线程 | 等信号量（阻塞） |
| `te32r.sem_wait_to(sem, ticks)` | 仅线程 | 带超时等信号量 |
| `te32r.sem_post(sem)` | 任何 | 释放信号量 |

### 3.5 互斥锁

| API | 上下文 | 说明 |
|-----|--------|------|
| `te32r.mutex_init(mutex)` | 任何 | 初始化互斥锁 |
| `te32r.mutex_lock(mutex)` | 仅线程 | 获取互斥锁（阻塞） |
| `te32r.mutex_lock_to(mutex, ticks)` | 仅线程 | 带超时获取互斥锁 |
| `te32r.mutex_unlock(mutex)` | 仅线程 | 释放互斥锁（仅持有者） |

### 3.6 事件标志组

| API | 上下文 | 说明 |
|-----|--------|------|
| `te32r.event_init(evt)` | 任何 | 初始化事件标志组 |
| `te32r.event_set(evt, bits)` | 任何 | 设置事件位 |
| `te32r.event_wait(evt, bits, mode)` | 仅线程 | 等待事件（阻塞） |
| `te32r.event_wait_to(evt, bits, mode, ticks)` | 仅线程 | 带超时等待事件 |
| `te32r.event_clear(evt, bits)` | 任何 | 清除事件位 |

### 3.7 软件定时器

| API | 上下文 | 说明 |
|-----|--------|------|
| `te32r.timer_init(timer, cb, arg, period)` | 任何 | 初始化定时器 |
| `te32r.timer_start(timer)` | 任何 | 启动/重启定时器 |
| `te32r.timer_stop(timer)` | 任何 | 停止定时器 |
| `te32r.timer_reset(timer)` | 任何 | 重置定时器（stop + start） |

### 3.8 线程通知

| API | 上下文 | 说明 |
|-----|--------|------|
| `te32r.notify(target, value)` | 任何 | 发送通知（覆写语义） |
| `te32r.notify_wait(&value)` | 仅线程 | 等待通知（阻塞） |
| `te32r.notify_wait_to(&value, ticks)` | 仅线程 | 带超时等待通知 |

---

## 4. 线程详解

### 4.1 创建线程

```c
/* 定义 TCB（宏自动分配正确大小的缓冲区） */
static TE_32R_THREAD_DEF(my_tcb);

/* 定义栈和邮箱 */
static uint32_t my_stack[STACK_WORDS];
static TE_32R_Queue_t my_q;    /* 清零（static 自动清零）；不需要消息可省略 */

/* 填写配置 */
TE_32R_Config_t cfg = {
    .entry       = my_entry,    /* 线程入口函数 */
    .stack       = my_stack,    /* 栈数组 */
    .stack_words = STACK_WORDS, /* 栈大小（字数） */
    .prio        = PRIO,        /* 优先级（最低档留给主上下文） */
    .queue       = &my_q,       /* 绑定邮箱（NULL = 无邮箱） */
};

/* 创建 */
TE_32R_state_t ret = te32r.create(my_tcb, &cfg);
if (ret != OK) { /* 创建失败 */ }
```

### 4.2 优先级约定

```mermaid
flowchart TD
    TOP["最高档 — 最高实时任务"]
    HIGH["次高档 — 时间敏感任务"]
    MID["中间档 — 常规任务"]
    LOW["低档 — 后台任务"]
    MAIN["最低档 — 主上下文（裸 main 循环）"]

    TOP -.- HIGH -.- MID -.- LOW -.- MAIN

    style TOP fill:#ffebee,stroke:#e53935,stroke-width:2px
    style HIGH fill:#fff8e1,stroke:#f9a825,stroke-width:2px
    style MID fill:#e3f2fd,stroke:#1e88e5,stroke-width:2px
    style LOW fill:#e8f5e9,stroke:#43a047,stroke-width:2px
    style MAIN fill:#f5f5f5,stroke:#9e9e9e,stroke-width:2px
```

- 数值越大优先级越高
- 最低档保留给主上下文，用户线程只能使用其上的档位
- 同级线程按时间片轮转（`TE_32R_THREAD_TIME_SLICE` 控制）
- 具体分几档由 `TE_32R_THREAD_PRIO_LEVELS` 决定，请以配置头文件为准

### 4.3 线程入口函数

线程入口必须是死循环，**永远不要 return**：

```c
static void my_entry(void)
{
    for (;;)
    {
        /* 线程工作 */
    }
}
```

如果线程入口不小心 return 了，内核会进入 `_thread_trap`：**先关中断、记录 `th.trap_hit`、调用 `te_32r_thread_return_hook()`，随后整机停机**（与栈溢出事故**同样以停机收场**，但**次序刻意不同**——详见下方说明）。调试器一挂即知；现场无调试器时，可在钩子内用**轮询**方式（如轮询 UART）输出证据。

> **为什么次序与栈溢出不同？**
>
> | 事故路径 | 次序 | 运行上下文 |
> |---|---|---|
> | `_thread_trap`（线程体返回） | **关中断 → 记录 → 钩子 → 停机** | **线程模式（PSP）** |
> | `_stack_fault`（栈溢出） | 记录 → 钩子 → 关中断 → 停机 | **PendSV 异常上下文** |
>
> `_thread_trap` 运行在线程模式，若先跑钩子再关中断，**更高优先级的忙等线程会抢占它**：
> 钩子被腰斩、`port_critical_disable()` 永远执行不到，系统进入"半死"状态
> （中断仍开、SysTick 仍在跑、调度器仍在派发）。
> 而 `_stack_fault` 运行在 PendSV 异常服务例程内，异常本身不会被线程抢占，故可以先钩子后关中断。
>
> **切勿把两处的次序"统一"** —— 那样会让本 bug 立刻复发。

### 4.4 延时

```c
te32r.delay(DELAY_TICKS);    /* 延时若干个 tick */
te32r.delay_until(abs_tick); /* 延时到绝对时刻 */
```

延时量为零时不会产生任何等待，是安全的无操作。

`delay_until` 适合周期任务，避免累积漂移：

```c
static void periodic_entry(void)
{
    uint64_t next = te32r.tick_get();
    for (;;)
    {
        next += PERIOD_TICKS;        /* 每隔一个固定周期 */
        te32r.delay_until(next);     /* 精确周期，无漂移 */
        /* 做事 */
    }
}
```

### 4.5 让出 CPU

```c
te32r.yield();    /* 排到同级就绪链尾部，下一个同级线程上 CPU */
```

---

## 5. 消息队列

### 5.1 一队一主规则

每个线程创建时可选择绑定一个邮箱（`TE_32R_Queue_t`），一个队列只能绑定一个线程。
不需要消息的线程传 `NULL` 即可，省去队列的 RAM 开销。

```mermaid
flowchart LR
    A["ISR / 其他线程"] -->|"queue_send"| B["队列"] -->|"queue_receive"| C["绑定线程"]
```

### 5.2 发送（任何上下文）

```c
uint8_t data[PAYLOAD_LEN] = { ... };
te32r.queue_send(target_tcb, data, PAYLOAD_LEN);
```

- 不阻塞，队列满返回 `ERR_FULL`
- 消息过长返回 `ERR_OVERFLOW`
- ISR 中可安全调用

### 5.3 接收（仅线程上下文）

```c
uint8_t buf[PAYLOAD_LEN];
uint16_t len;
te32r.queue_receive(buf, &len);        /* 阻塞等待 */
```

带超时：

```c
TE_32R_state_t ret = te32r.queue_receive_to(buf, &len, WAIT_TICKS);
if (ret == ERR_TIMEOUT) { /* 超时 */ }
```

---

## 6. 信号量

### 6.1 通知型信号量（初始计数为空）

ISR 通知线程"事件发生了"：

```c
static TE_32R_Sem_t adc_sem;
te32r.sem_init(&adc_sem, SEM_INIT_EMPTY);  /* 初始计数为空：没信号 */

/* ISR 中 */
te32r.sem_post(&adc_sem);        /* 释放信号 */

/* 线程中 */
te32r.sem_wait(&adc_sem);        /* 等待信号，阻塞 */
```

### 6.2 资源池型信号量（初始计数为资源个数）

保护有限资源：

```c
static TE_32R_Sem_t pool_sem;
te32r.sem_init(&pool_sem, POOL_COUNT);  /* 初始计数 = 可用资源个数 */

/* 获取资源 */
te32r.sem_wait(&pool_sem);       /* 有资源就继续，没有就阻塞 */

/* 释放资源 */
te32r.sem_post(&pool_sem);
```

---

## 7. 互斥锁

### 7.1 基本用法

```c
static TE_32R_Mutex_t spi_mutex;
te32r.mutex_init(&spi_mutex);

/* 线程中 */
te32r.mutex_lock(&spi_mutex);
/* 临界区 */
te32r.mutex_unlock(&spi_mutex);
```

### 7.2 优先级继承

当高优先级线程阻塞在互斥锁上时，持有者的优先级临时提升到等待者中最高的固有优先级，
释放时精确恢复。**无需手动配置，内核自动完成。**

#### 7.2.1 boost_prio 计算方法

持有者的有效优先级 = max(固有优先级, 所有等待者固有优先级的最大值)。

```
持有者(固有优先级 P_OWN) ← 持有锁
  ├─ 等待者 A (优先级 P_A)  boost = max(P_OWN, P_A)
  └─ 等待者 B (优先级 P_B)  boost = max(P_OWN, P_A, P_B)  ← 取最大
```

每把锁的等待链按优先级排序，链头就是最高优先级的等待者。
`_mutex_recalc_boost` 沿该线程的持有链逐把检查，每把锁只读链头即可拿到
"该锁等待者中的最高固有优先级"，与等待者总数无关。

#### 7.2.2 就绪链迁移过程

优先级提升时，持有者必须从旧优先级就绪链迁移到新优先级就绪链：

```mermaid
flowchart TD
    A["从 ready[old_prio] 链摘除持有者"] --> B["修改 t→boost_prio = new_prio"]
    B --> C["插入 ready[new_prio] 链尾部"]
    C --> D["更新位图：<br/>旧链空则清位，新链置位"]
```

#### 7.2.3 持有链与重算

每个线程维护一条 `held_head` 链——该线程当前持有的所有互斥锁。
释放一把锁后，需要重算该线程的 boost_prio：

```mermaid
flowchart TD
    A["释放锁 L（嵌套计数归零）"] --> B["从本线程 held_head 持有链上摘除 L"]
    B --> C["沿 held_head 逐把锁读等待链头<br/>（链头即该锁最高优先级等待者）"]
    C --> D["boost_prio = max(固有优先级,<br/>各持有锁链头的优先级)"]
    D --> E{"boost_prio 变化？"}
    E -->|"否"| G["无需迁移"]
    E -->|"是，且本线程在就绪态"| F["从旧优先级就绪链摘除<br/>改 boost_prio 后插入新优先级就绪链尾"]
    E -->|"是，但本线程正在运行"| H["只更新 boost_prio<br/>无需迁移就绪链"]
```

正在运行的线程本来就不在就绪链上，改完有效优先级直接生效即可；
只有就绪态的线程才需要换链。

#### 7.2.4 反转有界性

优先级继承使中间优先级线程无法抢占持有者：

```mermaid
flowchart LR
    subgraph 无继承["无继承（无界反转）"]
        direction TB
        N1["最高档线程 等锁"]
        N2["中间档线程 抢占低档持有者"]
        N3["最高档要等中间档跑完 → 无界"]
        N1 --> N2 --> N3
    end

    subgraph 有继承["有继承（有界反转）"]
        direction TB
        Y1["最高档线程 等锁"]
        Y2["低档持有者提升到最高档"]
        Y3["中间档无法抢占"]
        Y4["最高档只需等持有者释放 → 有界"]
        Y1 --> Y2 --> Y3 --> Y4
    end

    style 无继承 fill:#ffebee,stroke:#f44336
    style 有继承 fill:#e8f5e9,stroke:#4caf50
```

等待时间上界 = 持有者临界区长度，与中间优先级线程数量无关。

### 7.3 嵌套获取

同一线程可以多次获取同一把锁，嵌套计数递增；释放时递减，归零才真正释放：

```c
te32r.mutex_lock(&mtx);    /* 嵌套计数递增 */
te32r.mutex_lock(&mtx);    /* 嵌套计数再递增 */
te32r.mutex_unlock(&mtx);  /* 嵌套计数递减，未真正释放 */
te32r.mutex_unlock(&mtx);  /* 嵌套计数归零，真正释放 */
```

### 7.4 注意事项

- **仅持有者可释放** — 其他线程调 `mutex_unlock` 返回 `ERR_NOT_OWNER`
- **禁止 ISR 中使用** — 互斥锁涉及阻塞和优先级继承，ISR 中不可调用

---

## 8. 事件标志组

### 8.1 基本用法

```c
static TE_32R_Event_t evt;
te32r.event_init(&evt);

/* 线程 A：等待 A 位与 B 位都置位 */
te32r.event_wait(&evt, MASK_A | MASK_B, TE_32R_EVENT_AND);

/* 线程 B：等待 A 位或 C 位任一置位 */
te32r.event_wait(&evt, MASK_A | MASK_C, TE_32R_EVENT_OR);

/* ISR：置位 A 位 */
te32r.event_set(&evt, MASK_A);
```

### 8.2 等待模式

| 模式 | 含义 |
|------|------|
| `TE_32R_EVENT_AND` | 所有指定位都置位才唤醒 |
| `TE_32R_EVENT_OR` | 任一指定位置位就唤醒 |
| `TE_32R_EVENT_CLEAR` | 唤醒后自动清除匹配的位（可组合 AND/OR） |

### 8.3 自动清除

```c
/* 等待 A 位，唤醒后自动清除 A 位 */
te32r.event_wait(&evt, MASK_A, TE_32R_EVENT_OR | TE_32R_EVENT_CLEAR);
```

### 8.4 手动清除

```c
uint32_t old = te32r.event_clear(&evt, MASK_A | MASK_B);  /* 清除指定位，返回旧值 */
```

### 8.5 内部机制

#### 8.5.1 event_set 遍历等待链

`event_set` 置位后遍历该事件的所有等待线程：

```mermaid
flowchart TD
    A["event_set(&evt, MASK)"] --> B["置位 evt→flags |= MASK"]
    B --> C["遍历 evt→wait 链"]
    C --> D{"线程 A 等待（多个位 AND）"}
    D -->|"条件不满足"| E["跳过"]
    D --> F{"线程 B 等待（单位 OR）"}
    F -->|"条件满足"| G["摘除并唤醒"]
    G --> H{"有线程带 CLEAR 标志？"}
    H -->|"是"| I["延迟清除：统一清除匹配位"]
    H -->|"否"| J["完成"]
    I --> J
    E --> F
```

#### 8.5.2 延迟清除（deferred clear）

`TE_32R_EVENT_CLEAR` 标志不在遍历中立即清除，而是收集所有被唤醒线程的匹配位，
遍历结束后统一清除：

```
遍历前：标志组全部为低
  ├─ set(MASK_A) → 线程 A (OR|CLEAR, bits=MASK_A) 唤醒 → clear_bits |= MASK_A
  ├─ set(MASK_B) → 线程 B (OR|CLEAR, bits=MASK_B) 唤醒 → clear_bits |= MASK_B
  └─ 遍历结束：flags &= ~(clear_bits)，统一清掉这些位
```

延迟清除的原因：立即清除会影响后续等待线程的匹配判断。例如线程 C 以 AND 方式等待
"A 位与 B 位"，如果 A 位在唤醒第一个线程后立即清除，C 就永远看不到 A 位，
即使这次 set 同时置了这两个位。

---

## 9. 软件定时器

### 9.1 周期定时器

```c
static TE_32R_Timer_t my_tmr;

static void my_timer_cb(void *arg)
{
    /* ISR 上下文！必须 ISR-safe */
    /* 不能调 mutex_lock / queue_receive 等阻塞 API */
    /* 可以调 queue_send / sem_post / event_set / notify */
}

te32r.timer_init(&my_tmr, my_timer_cb, NULL, TIMER_PERIOD);  /* 周期定时器 */
te32r.timer_start(&my_tmr);
```

### 9.2 单次定时器

```c
te32r.timer_init(&my_tmr, my_timer_cb, NULL, ONESHOT_PERIOD);  /* 周期置零 → 单次 */
te32r.timer_start(&my_tmr);
```

### 9.3 回调上下文规则

定时器回调在 **SysTick ISR 上下文**中执行，必须 ISR-safe：

| 可调 API | 不可调 API |
|---------|-----------|
| `queue_send` | `queue_receive` |
| `sem_post` | `sem_wait` |
| `event_set` | `event_wait` |
| `notify` | `notify_wait` |
| `timer_start/stop/reset` | `delay / yield` |

### 9.4 内部机制

#### 9.4.1 定时器链升序排列

所有活跃定时器按到期时刻升序挂在单链表上，与延时链同理：

```
timer_list → [最早到期] → [次早到期] → [较晚到期] → NULL
```

`_timer_tick` 从链头扫描，到期则执行回调，未到期则早退。

#### 9.4.2 回调后重插逻辑

内核在调用回调**之前**就把活跃标志清零、把该定时器从链上摘下；
回调返回后，只有"周期非零 **且** 活跃标志仍为零"才重插——
也就是回调没有自己重新启动它时，才以**当前 tick + 周期**重新计算到期时刻并插回链表：

```mermaid
flowchart TD
    A["从链头摘下定时器<br/>活跃标志清零"] --> B["执行回调"]
    B --> C{"周期非零 且 活跃标志仍为零？"}
    C -->|"是（周期定时器，回调未重启）"| D["新 expire = 当前 tick + period"]
    D --> E["按升序插回 timer_list<br/>活跃标志重新置位"]
    C -->|"否（单次 / 回调内已自行重启）"| F["不再重插，保持回调设定的状态"]

    style F fill:#f66,stroke:#333
    style E fill:#9f9,stroke:#333
```

由此产生两条**使用约束**：

- 回调内调用 `timer_stop()` 对"正在回调的这一轮"无效——此刻活跃标志已经是零，
  `timer_stop()` 什么也不做，周期定时器照样被插回。要停掉周期定时器，
  应在回调之外调用 `timer_stop()`，或在回调内把周期字段置零。
- 回调内调用 `timer_start()` 会以当前 tick 重新起算并立即入链，
  内核检测到活跃标志已被置位，便不再做默认重插——不会重复插入同一个定时器。

#### 9.4.3 单次 vs 周期

| 类型 | 周期取值 | 到期行为 |
|------|---------|---------|
| 单次 | 为零 | 执行回调 → 活跃标志清零 → 不再重插，自动停止 |
| 周期 | 非零 | 执行回调 → 重算 expire → 重插 → 永不停歇（除非显式 stop） |

---

## 10. 线程通知

### 10.1 覆写语义

通知是最轻量的线程间信号机制。新通知覆盖旧值：

```c
/* 发送方（任何上下文） */
te32r.notify(target_tcb, NEW_VALUE);

/* 接收方（仅线程上下文） */
uint32_t val;
te32r.notify_wait(&val);    /* val 得到发送方给的值 */
```

### 10.2 连续发送

```c
/* 发送方连续发送多次，每次带不同的值 */
for (i = 0; i < SEND_COUNT; i++) {
    te32r.notify(target_tcb, value_of(i));
}

/* 接收方只收到最后一次值 */
uint32_t val;
te32r.notify_wait(&val);    /* val = 最后一次发送的值 */
```

覆写语义适合"只关心最新状态"的场景（如传感器最新读数）。

---

## 11. 配置参考

编辑 `te_32r_config.h`：

| 配置项 | 说明 |
|--------|------|
| `TE_32R_ISR_STACK_WORDS` | ISR 专用栈大小（字数）。ISR 嵌套越深需要越大；下界由移植层按金丝与两帧派生，低于下界编译报错 |
| `TE_32R_THREAD_PRIO_LEVELS` | 优先级档数。必须是二的幂次，且不超过位图能表示的档数 |
| `TE_32R_THREAD_TIME_SLICE` | 同级时间片量子（tick 数）。置零即禁用轮转 |
| `TASK_MSG_QUEUE_SIZE` | 每个线程消息队列容量（条数） |
| `TASK_MSG_DATA_SIZE` | 每条消息最大字节数 |
| `TE_32R_IDLE_HOOK` | 空闲钩子开关。启用后需定义 `void te_32r_on_idle(void)` |
| `TE_32R_TICK_HOOK` | 滴答钩子开关。启用后需定义 `void te_32r_on_tick(void)` |
| `TE_32R_GUARD_LEVEL` | 栈检测层级上限。层级越高保留的检测层越多，裁掉即零开销 |

各项的具体默认值以头文件里的注释为准——本文档不给数值，避免与你实际的平台、编译器、裁剪档位脱节。

### 11.1 功能裁剪档位

`TE_32R_PROFILE` 选定整体档位，再按需覆盖单项模块开关：

| 档位 | 包含模块 |
|------|---------|
| `TE_32R_PROFILE_MIN` | 线程 + 延时 + 信号量 |
| `TE_32R_PROFILE_STD` | 在 MIN 之上再加队列 + 互斥 + 通知 |
| `TE_32R_PROFILE_FULL` | 全开（默认） |

- 关掉的模块：函数不编译、API 表里没有对应成员、调用即编译报错
- 单项开关：`TE_32R_USE_SEM` / `TE_32R_USE_MSGQ` / `TE_32R_USE_MUTEX` /
  `TE_32R_USE_NOTIFY` / `TE_32R_USE_EVENT` / `TE_32R_USE_TIMER` /
  `TE_32R_USE_STACK_WATER`
- 依赖关系：优先级继承 `TE_32R_USE_MUTEX_PI` 依赖互斥锁；
  单独打开而互斥锁关闭会触发编译期断言

### 11.2 优先级档数选择

| 档数 | 适用场景 |
|------|---------|
| 很少 | 极简：一个后台线程 + 一个实时线程 |
| 较少 | 简单：后台 / 常规 / 敏感 / 最高 |
| 中等 | 中等：更多优先级分层 |
| 较多 | 推荐：足够细粒度，位图开销仍很小 |
| 最多 | 复杂：能用到的最大档数 |

### 11.3 时间片配置

| 取值 | 行为 |
|------|------|
| 置零 | 禁用时间片，同级 FIFO 语义 |
| 最小 | 每个 tick 都轮转，最公平但切换最频繁 |
| 适中 | 每隔若干 tick 轮转一次（推荐） |
| 任意 | 按你设定的量子轮转 |

### 11.4 RAM 预算参考

每个线程的 RAM 开销：

| 组件 | 大小来源 | 说明 |
|------|---------|------|
| TCB | 固定，由编译期断言锁定 | 不可调 |
| 栈 | `stack_words × 每字字节数` | 用户定义，不得低于 `TE_32R_THREAD_MIN_STACK_WORDS` |
| 队列 | 由容量与单条消息长度决定 | **不需要消息的线程传 NULL，此项不占 RAM** |

预算怎么看：先算所有线程的 TCB 加栈，再按需加上绑定了队列的线程开销；
不绑队列的线程省下整块队列内存。实际占用请以链接映射文件为准，
每个线程的真实峰值用 `stack_used()` 水位法实测。

---

## 12. 错误码

| 错误码 | 含义 |
|--------|------|
| `OK` | 成功 |
| `ERR_PARAM` | 参数错误（空指针/非法值） |
| `ERR_MULTIPLE_REGISTRATION` | 实体已存在/已初始化 |
| `ERR_FULL` | 队列满 |
| `ERR_EMPTY` | 队列空 |
| `ERR_OVERFLOW` | 消息过长 |
| `ERR_NO_QUEUE` | 未绑定队列 |
| `ERR_QUEUE_BOUND` | 队列绑定冲突（一队一主） |
| `ERR_CONTEXT` | 调用上下文非法 |
| `ERR_TIMEOUT` | 超时等待到期 |
| `ERR_NOT_OWNER` | 互斥锁释放者不是持有者 |

具体枚举数值请以 `TE_32R.h` 里的定义为准，本文档不列出。

---

## 13. 线程状态

| 状态 | 含义 |
|------|------|
| `TH_ST_DORMANT` | 未创建（TCB 已清零，是 create 的前提） |
| `TH_ST_READY` | 在就绪链上等 CPU |
| `TH_ST_RUNNING` | 正在占用 CPU |
| `TH_ST_DELAYED` | 在延时链上等 tick 到期 |
| `TH_ST_WAIT_QUEUE` | 阻塞在绑定队列上等消息 |
| `TH_ST_WAIT_QUEUE_TIMEOUT` | 超时等队列（挂在延时链） |
| `TH_ST_WAIT_SEM` | 等信号量 |
| `TH_ST_WAIT_SEM_TIMEOUT` | 超时等信号量 |
| `TH_ST_WAIT_MUTEX` | 等互斥锁 |
| `TH_ST_WAIT_MUTEX_TIMEOUT` | 超时等互斥锁 |
| `TH_ST_WAIT_EVENT` | 等事件标志组 |
| `TH_ST_WAIT_EVENT_TIMEOUT` | 超时等事件标志组 |
| `TH_ST_WAIT_NOTIFY` | 等线程通知 |
| `TH_ST_WAIT_NOTIFY_TIMEOUT` | 超时等线程通知 |

### 13.1 状态转换图

全部状态之间的完整转换关系：

```mermaid
stateDiagram-v2
    DORMANT --> READY : create()
    READY --> RUNNING : 获得CPU
    RUNNING --> DELAYED : delay() / delay_until()
    RUNNING --> WAIT_QUEUE : queue_receive()
    RUNNING --> WAIT_SEM : sem_wait()
    RUNNING --> WAIT_MUTEX : mutex_lock()
    RUNNING --> WAIT_EVENT : event_wait()
    RUNNING --> WAIT_NOTIFY : notify_wait()
    RUNNING --> WAIT_QUEUE_TIMEOUT : queue_receive_to()
    RUNNING --> WAIT_SEM_TIMEOUT : sem_wait_to()
    RUNNING --> WAIT_MUTEX_TIMEOUT : mutex_lock_to()
    RUNNING --> WAIT_EVENT_TIMEOUT : event_wait_to()
    RUNNING --> WAIT_NOTIFY_TIMEOUT : notify_wait_to()
    RUNNING --> READY : yield() / 被抢占
    DELAYED --> READY : tick到期
    WAIT_QUEUE --> READY : 消息到达
    WAIT_SEM --> READY : sem_post()
    WAIT_MUTEX --> READY : mutex_unlock()
    WAIT_EVENT --> READY : event_set()匹配
    WAIT_NOTIFY --> READY : notify()
    WAIT_QUEUE_TIMEOUT --> READY : 消息到达 / tick超时
    WAIT_SEM_TIMEOUT --> READY : sem_post() / tick超时
    WAIT_MUTEX_TIMEOUT --> READY : mutex_unlock() / tick超时
    WAIT_EVENT_TIMEOUT --> READY : event_set()匹配 / tick超时
    WAIT_NOTIFY_TIMEOUT --> READY : notify() / tick超时
```

唤醒路径（阻塞 → READY）：
- 条件满足：消息到达 / 信号量释放 / 锁释放 / 事件匹配 / 通知到达
- 超时到期：tick 到期，条件未满足，返回 `ERR_TIMEOUT`

### 13.2 首次派发

线程从 `DORMANT` 到首次上 CPU 的完整过程：

```mermaid
flowchart TD
    A["create()"] --> B["构造初始栈帧<br/>（模拟一次中断抢占）"]
    B --> B1["栈顶压硬件异常帧：<br/>xPSR 置 Thumb 位<br/>PC=entry<br/>LR=trap 的 Thumb 地址<br/>R12、R3-R0 清零"]
    B1 --> B2["LR = _thread_trap 的 Thumb 地址（最低位置位）<br/>（return 后跳入 trap → 停机）"]
    B2 --> C["状态 → READY，插入就绪链"]

    C --> D["首次 PendSV 派发到该线程"]
    D --> E["LDMIA {R4-R11}<br/>弹出 callee-saved（全零，首次无历史）"]
    E --> F["BX LR → 硬件弹异常帧"]
    F --> F1["xPSR → Thumb 模式"]
    F --> F2["PC → entry()<br/>线程从入口开始执行"]
    F --> F3["LR → trap 的 Thumb 地址<br/>如果入口 return，跳入 trap → 停机"]
    F1 --> G["状态 → RUNNING"]
    F2 --> G
    F3 --> G
```

### 13.3 线程体非法返回

如果线程入口函数不小心 `return` 了：

```mermaid
flowchart TD
    A["return"] --> B["LR = trap 的 Thumb 地址<br/>（构造时写入异常帧的 LR）"]
    B --> C["跳转至 _thread_trap<br/>（线程模式 PSP，可被高优先级线程抢占）"]
    C --> D["port_critical_disable()<br/>（★必须先关中断：此后不可被抢占）"]
    D --> E["th.trap_hit++<br/>（事故计数器，调试器可查）"]
    E --> F["te_32r_thread_return_hook()<br/>（weak 默认空实现，可轮询输出证据）"]
    F --> G["停机<br/>（整机停摆，不再有任何线程/ISR 运行）"]
    G --> H["调试器一挂即知：<br/>th.trap_hit 非零说明有线程非法返回"]
```

> **次序不可颠倒。** `_thread_trap` 运行在**线程模式（PSP）**，而不是异常上下文。
> 若按栈溢出的次序（记录 → 钩子 → 关中断）来写，钩子执行期间会被更高优先级的
> 忙等线程抢占，钩子被腰斩、`port_critical_disable()` 永远执行不到，
> 系统表现为"半死"：串口输出戛然而止、LED 继续闪烁、调度器仍在派发。
> 因此这里**必须**先关中断。`_stack_fault` 的相反次序是因为它运行在
> **PendSV 异常服务例程**内，异常本身不会被线程抢占。
> 两处次序**刻意不同**，切勿"统一"。详见 §4.3。

---

## 14. 栈溢出检测

### 14.1 三层体系

| 层级 | 时机 | 检测内容 | 开销 |
|------|------|---------|------|
| L1 | 每次上下文切换（汇编内） | 当前 SP 是否越过安全下界 | 一条比较指令 |
| L2 | 派发目标线程前（调度器内） | 目标线程栈底金丝被踩（魔数被覆盖） | 仅在派发时 |
| L3 | 调度决策前（调度器内） | ISR 栈底金丝被踩 | 仅在调度时 |

L2 / L3 由 `TE_32R_GUARD_LEVEL` 控制：设为对应层级及以上才编译进来，
裁掉即零开销。L1 始终存在，是最后一道物理护栏。

### 14.2 栈水位查询

```c
uint16_t used = te32r.stack_used(my_tcb);  /* 返回已用字数（含启动帧） */
```

魔数扫描法：栈初始化时在金丝区上方刷满水位魔数，运行时被覆盖说明栈用到了多深。
该功能由 `TE_32R_USE_STACK_WATER` 控制，关闭后 `stack_used()` 恒返回零。

### 14.3 事故处理

栈溢出时内核进入事故入口：**记录现场 → 调用用户钩子（此时中断仍开着，可用轮询 UART 输出）→ 关中断 → 死循环**。

> 注意与线程体返回兜底（§13.3）的次序**相反**：栈溢出发生在 **PendSV 异常上下文**，
> 异常本身不会被线程抢占，所以钩子可以先跑、后关中断；而 `_thread_trap` 运行在
> **线程模式**，必须先关中断。两处次序刻意不同，切勿"统一"。

自定义事故钩子：

```c
void te_32r_stack_fault_hook(void)
{
    /* 三禁一许：
     *   禁改变中断状态
     *   禁调用内核 API
     *   禁不返回
     *   许读 th_stack_fault / th_stack_fault_site 做诊断
     */

    /* 裸写 UART 输出诊断信息 */
    if (th_stack_fault != NULL) {
        /* 线程栈溢出，th_stack_fault 指向事故线程 TCB */
    } else {
        /* ISR 栈溢出 */
    }
    /* site 指示事故发生的层级：L1 / L2 / L3 */
}
```

### 14.4 栈内部布局

线程栈从低地址到高地址的完整布局（栈指针向下生长）：

```mermaid
flowchart TD
    LOW["低地址 = stack_base"] --> CANARY["🔴 金丝区（若干字）<br/>固定魔数，被踩 = 溢出"]
    CANARY --> WATERMARK["🟡 水位漆区（尚未用到的部分）<br/>固定魔数，运行时被覆盖 = 已用"]
    WATERMARK --> SP["⚪ SP（当前栈指针，向下生长）"]
    SP --> CALLEE["🔵 callee-saved 帧<br/>被抢占时由 PendSV 压入"]
    CALLEE --> EXCEPTION["🔵 硬件异常帧<br/>首次派发时构造；中断抢占时硬件自动压入"]
    EXCEPTION --> USED["🟢 线程已用空间<br/>局部变量、函数调用帧"]
    USED --> TOP["高地址 = 栈起始顶端"]

    style CANARY fill:#ffebee,stroke:#e53935,stroke-width:2px
    style WATERMARK fill:#fff8e1,stroke:#f9a825,stroke-width:2px
    style CALLEE fill:#e3f2fd,stroke:#1e88e5,stroke-width:2px
    style EXCEPTION fill:#e3f2fd,stroke:#1e88e5,stroke-width:2px
    style USED fill:#e8f5e9,stroke:#43a047,stroke-width:2px
    style SP fill:#f5f5f5,stroke:#9e9e9e,stroke-width:2px
```

- 金丝区：固定魔数填充，被覆盖说明栈溢出已发生
- 水位漆区：初始化时刷满固定魔数，运行时被覆盖说明栈用到了多深

### 14.5 最小栈构成

Cortex-M3 上线程栈的最小构成由以下几段相加得出（具体字数由 `te_32r_port_config.h` 自动算出）：

| 组件 | 说明 |
|------|------|
| 金丝区 | L2 检测用，字数由 `GUARD_WORDS` 决定 |
| 硬件异常帧 | xPSR、PC、LR、R12、R3-R0 |
| callee-saved 帧 | R4-R11，字数由 `PORT_SW_FRAME_WORDS` 决定 |
| 运行余量 | 函数调用、局部变量 |
| **合计** | `TE_32R_THREAD_MIN_STACK_WORDS` |

异常帧和 callee-saved 的占用关系决定了最小栈必须把两段都算进去：
- 被抢占的瞬间：硬件先压异常帧，PendSV 在异常帧下方再压 callee-saved，
  两帧同时驻留在栈上，所以最小栈里两段都要计入
- 线程运行期间：异常帧已被硬件弹出，那片空间可被局部变量复用
- 首次派发：硬件只弹异常帧，callee-saved 由恢复代码按需装载

工程上建议在最小值之上留足余量，实测水位后再定。

### 14.6 三层检测完整流程

栈溢出检测在上下文切换路径上的三个检查点：

```mermaid
flowchart TD
    ENTRY["PendSV 入口"] --> L1{"[L1] 当前 SP 越过安全下界？"}
    L1 -->|"是"| FAULT1["栈溢出事故<br/>（STMDB 未执行，栈一个字都不再多写）"]
    L1 -->|"否"| SAVE["STMDB {R4-R11}<br/>保存上下文"]
    SAVE --> SCHED["BL te_32r_schedule"]

    subgraph SCHED_IN["te_32r_schedule 内部"]
        L3{"[L3] ISR 栈金丝完好？"}
        L2{"[L2] 目标线程栈金丝完好？"}
        L3 -->|"否"| FAULT3["ISR 栈溢出事故"]
        L3 -->|"是"| L2
        L2 -->|"否"| FAULT2["线程栈溢出事故"]
    end

    SCHED --> L3
    L2 -->|"是"| RESTORE["LDMIA {R4-R11}<br/>恢复目标上下文"]

    style FAULT1 fill:#f66,stroke:#333
    style FAULT2 fill:#f66,stroke:#333
    style FAULT3 fill:#f66,stroke:#333
    style L1 fill:#ff9,stroke:#333
    style L2 fill:#ff9,stroke:#333
    style L3 fill:#ff9,stroke:#333
```

| 层级 | 检查时机 | 检查对象 | 优势 |
|------|---------|---------|------|
| L1 | STMDB 之前（汇编） | 当前线程 SP 与安全下界 | 栈未再写入，事故现场干净 |
| L3 | 调度决策之前（C 侧调度器） | ISR 栈金丝 | 检测 ISR 栈溢出（L1/L2 看不到） |
| L2 | 派发目标线程之前（C 侧调度器） | 目标线程栈金丝 | 检测非当前线程的栈溢出 |

---

## 15. 钩子

### 15.1 空闲钩子

调度器无就绪线程时调用，适合低功耗：

```c
/* te_32r_config.h：把 TE_32R_IDLE_HOOK 打开 */

/* 用户代码 */
void te_32r_on_idle(void)
{
    __WFI();    /* 等中断唤醒，省电 */
}
```

### 15.2 滴答钩子

每次 SysTick 中 `tick++` 之后调用，适合看门狗喂狗：

```c
/* te_32r_config.h：把 TE_32R_TICK_HOOK 打开 */

/* 用户代码 */
void te_32r_on_tick(void)
{
    /* ISR 上下文！只能调 ISR-safe API */
}
```

### 15.3 线程返回钩子

线程体非法 `return` 时调用（停机前最后一次用户代码机会）。默认 weak 空实现，无需定义也能链接通过：

```c
/* 用户代码：覆盖 weak 默认实现 */
void te_32r_thread_return_hook(void)
{
    /* 三禁一许：
     *   禁改变中断状态   （此刻中断已关，改动会破坏停机语义）
     *   禁调用内核 API   （调度器已停摆）
     *   禁不返回         （返回后内核进入 for(;;) 死循环）
     *   许读 th_current 做诊断输出（必然非 NULL，即肇事线程 TCB）
     */

    /* 必须用轮询方式输出——中断已关，中断驱动的串口会永久阻塞 */
    /* th_current 即肇事线程 TCB，据此打印证据 */
}
```

| 项目 | 说明 |
|---|---|
| 调用时机 | `port_critical_disable()` 与 `th.trap_hit++` 之后、`for(;;)` 之前 |
| 中断状态 | **已关闭**（PRIMASK 处于关中断态），可用 `__get_PRIMASK()` 自证 |
| 可读诊断量 | `th_current`（肇事 TCB）、`__get_PRIMASK()` |
| 输出方式 | **仅轮询**（如裸写 UART 的 `TXE` 标志），不可用中断/DMA |
| 返回值 | 必须返回，返回后内核停机 |

> **与栈溢出钩子的差异**：`te_32r_stack_fault_hook()` 调用时**中断仍开着**、
> 可读 `th_stack_fault` / `th_stack_fault_site`；而本钩子调用时**中断已关**、
> 可读 `th_current`。原因是两者运行上下文不同（线程模式 vs PendSV 异常），
> 次序刻意相反——详见 §14.3 与 §13.3。

---

## 16. 临界区

内核提供三段式临界区宏：

```c
{
    TE_32R_CRITICAL_VAR;        /* 声明保存位（每个作用域一次） */
    TE_32R_ENTER_CRITICAL();    /* 保存中断状态并关中断 */
    /* 临界区代码 */
    TE_32R_EXIT_CRITICAL();     /* 恢复进入前的状态 */
}
```

**为什么是三段式？**

- 声明、进入、退出分开，避免同一作用域内重复声明变量
- 进入/退出各是独立语句，`if (x) TE_32R_ENTER_CRITICAL();` 这类单语句体不会踩空
- 不会引入 `switch` 里的跳转陷阱

### 注意事项

1. **块作用域隔离** — 同一函数多次使用必须各套 `{ }`：

```c
void my_func(void)
{
    {
        TE_32R_CRITICAL_VAR;
        TE_32R_ENTER_CRITICAL();
        /* 临界区 1 */
        TE_32R_EXIT_CRITICAL();
    }
    {
        TE_32R_CRITICAL_VAR;
        TE_32R_ENTER_CRITICAL();
        /* 临界区 2 */
        TE_32R_EXIT_CRITICAL();
    }
}
```

2. **嵌套安全** — 保存/恢复式实现，内层 EXIT 不会误开中断

3. **优先使用内核同步原语** — 互斥锁/信号量/事件比关中断更高效，临界区应尽量短

---

## 17. 调度语义

### 17.1 抢占规则

- 高优先级线程**随时**打断低优先级线程
- 同级线程**不抢占**，但可轮转（时间片或主动让出）
- 主上下文（最低档）可被任何线程抢占

### 17.2 线程纪律

- **等待必须用阻塞表达**，禁止忙等（轮询标志位、空转延时）
- 时间片让同级互害有界，但忙等仍殃及更低优先级
- 守纪律 = 用 `delay` / `queue_receive` / `sem_wait` 把"没活干"告诉调度器

### 17.3 优先级依赖律

线程优先级沿数据流方向单调（生产者 ≥ 消费者）：

```mermaid
flowchart LR
    ISR["ISR（最高）"] --> A["生产者线程（高档）"] --> B["中间线程（中档）"] --> C["消费者线程（低档）"]
    style ISR fill:#f66,stroke:#333
    style A fill:#ff9,stroke:#333
    style B fill:#69f,stroke:#333
    style C fill:#9f9,stroke:#333
```

违反依赖律（低优先级喂高优先级）会导致应用层优先级反转——无界，这是架构问题。

### 17.4 决策表

`te_32r_schedule` 在每次 PendSV 中被调用，按当前线程与最高就绪候选的关系决定切换路径：

| 当前线程 | 最高就绪候选 | 动作 |
|---------|-------------|------|
| 主上下文（无当前线程） | 有 | 载入候选，上 CPU |
| 主上下文（无当前线程） | 无 | 继续留在主上下文 |
| 运行中 | 无，或候选优先级更低 | 空切换，继续跑当前线程 |
| 运行中 | 同级，时间片未到期 | 空切换，继续跑当前线程 |
| 运行中 | 同级，时间片已到期 | 轮转：当前线程退回就绪链尾，载入候选 |
| 运行中 | 更高优先级 | 真抢占：当前线程退回就绪链尾，载入候选 |
| 已阻塞/已让出 | 有 | 载入候选，上 CPU |
| 已阻塞/已让出 | 无 | 回落主上下文（并触发空闲钩子） |

决策结果写入 `psc.target_sp`，汇编端据此恢复上下文。

> 时间片量子置零时，整个量子判断被编译裁掉：候选与当前线程同级一律按空切换处理，
> 当前线程继续运行，直到自己阻塞或让出才交棒——这就是 FIFO 语义（谁先就绪谁先跑完）。

### 17.5 位图常数级派发

就绪结构由**循环双向链表数组 + 位图**组成：

```mermaid
flowchart TD
    BMP["bitmap"] --> TOP["最高档位 → 该档位的就绪链"]
    BMP --> DOTS["..."]
    BMP --> LOW["最低线程档 → 该档位的就绪链"]
    BMP --> EMPTY["位图全零 → 回落主上下文"]
    style BMP fill:#69f,stroke:#333
    style EMPTY fill:#ccc,stroke:#333
```

- 派发：`CLZ(bitmap)` 一条指令找到最高非零位 → 取对应链表头 → 常数级
- 入队：链表尾插 + 置位图位 → 常数级
- 出队：链表头摘 + 链空则清位图位 → 常数级
- 不变量：位图非零 ⟺ 至少一个线程就绪

### 17.6 延时链升序扫描

所有延时/超时线程按唤醒时刻升序挂在双向链表上（正向遍历即得升序）。`_delayed_wake` 在每次调度开始时从链头扫描：

```mermaid
flowchart LR
    HEAD["head"] --> N1["最早唤醒"] --> N2["次早唤醒"] --> N3["较晚唤醒"] --> N4["最晚唤醒"] --> NULL["NULL"]
    TICK["当前 tick"] -.->|"已到期"| N1
    TICK -.->|"已到期"| N2
    style N1 fill:#f66,stroke:#333
    style N2 fill:#f66,stroke:#333
    style N3 fill:#9f9,stroke:#333
    style N4 fill:#9f9,stroke:#333
```

- 链头未到期 → 直接返回（常数级快路径）
- 链头到期 → 摘除并唤醒，继续看下一个
- 同 tick 到期的线程连续摘除
- 扫描开销与"本 tick 到期线程数"成正比

### 17.7 上下文切换完整流程

从 SysTick 触发到目标线程上 CPU 的完整路径：

```mermaid
flowchart TD
    subgraph SYSTICK["SysTick ISR（用户在其中调用 te32r.tick()）"]
        S1["tick++"]
        S2["_timer_tick()<br/>处理软件定时器"]
        S3["tick 钩子（可选）"]
        S4["port_request_dispatch()<br/>写 SCB→ICSR 置位 PENDSVSET"]
        S1 --> S2 --> S3 --> S4
    end

    subgraph PENDSV["PendSV_Handler（汇编）"]
        P1["读 PSP<br/>被抢占者的栈指针"]
        P2["读 psc.current<br/>判主上下文/线程"]
        P3{"[L1] 边界检查<br/>当前 SP 越过安全下界？"}
        P3F["栈溢出事故"]
        P4["STMDB {R4-R11}<br/>保存 callee-saved 到被抢占者栈"]
        P5["写 psc.saved_sp<br/>保存调整后的 SP"]
        P6["BL te_32r_schedule<br/>C 决策：_delayed_wake、L3/L2 检查、选目标，写 psc.target_sp"]
        P7["读 psc.target_sp<br/>目标线程的保存 SP"]
        P10["LDMIA {R4-R11}<br/>恢复目标线程 callee-saved"]
        P11["MSR PSP<br/>切到目标线程栈"]
        P12["BX LR (EXC_RETURN)<br/>硬件自动恢复异常帧，目标线程上 CPU"]

        P1 --> P2 --> P3
        P3 -->|"溢出"| P3F
        P3 -->|"正常"| P4 --> P5 --> P6 --> P7
        P7 --> P10 --> P11 --> P12
    end

    S4 --> P1

    style P3F fill:#f66,stroke:#333
    style P3 fill:#ff9,stroke:#333
```

### 17.8 psc 通信区

汇编与 C 之间通过 `te_32r_psc` 结构体交换数据，**汇编不直接访问 TCB**：

| 字段 | 方向 | 用途 |
|------|------|------|
| `current` | C 写 → 汇编读 | 当前线程 TCB 指针（NULL = 主上下文） |
| `stack_base` | C 写 → 汇编读 | 当前线程栈底（L1 用） |
| `saved_sp` | 汇编写 → C 读 | 保存的栈指针 |
| `target_sp` | C 写 → 汇编读 | 目标线程栈指针 |
| `main_sp` | C 写 → 汇编读 | 主上下文栈指针 |

设计理由：
- 汇编只认偏移常量，不依赖 TCB 布局 → TCB 可自由增减字段无需改汇编
- 字段顺序与偏移在汇编 `.equ` 和 C 宏中各写一份，由编译期断言组锁死一致，
  任何一端改了顺序，编译即失败

---

## 18. 常见模式

### 18.1 ISR → 线程（消息传递）

```c
static TE_32R_THREAD_DEF(handler_tcb);
static uint32_t handler_stack[STACK_WORDS];
static TE_32R_Queue_t handler_q;

void USART1_IRQHandler(void)
{
    uint8_t byte = (uint8_t)(USART1->DR & DR_DATA_MASK);
    te32r.queue_send(handler_tcb, &byte, sizeof(byte));
}

static void handler_entry(void)
{
    uint8_t buf[RX_BUF_BYTES];
    uint16_t len;
    for (;;) {
        te32r.queue_receive(buf, &len);
        /* 处理数据 */
    }
}
```

### 18.2 ISR → 线程（信号量通知）

```c
static TE_32R_Sem_t adc_sem;

void ADC1_IRQHandler(void)
{
    te32r.sem_post(&adc_sem);
}

static void adc_process_entry(void)
{
    for (;;) {
        te32r.sem_wait(&adc_sem);
        /* 处理 ADC 结果 */
    }
}
```

### 18.3 生产者-消费者（互斥锁保护共享资源）

```c
static TE_32R_Mutex_t buf_mtx;
static uint8_t shared_buf[SHARED_BUF_BYTES];

static void producer_entry(void)
{
    for (;;) {
        te32r.mutex_lock(&buf_mtx);
        /* 写入 shared_buf */
        te32r.mutex_unlock(&buf_mtx);
        te32r.delay(PRODUCER_PERIOD_TICKS);
    }
}

static void consumer_entry(void)
{
    for (;;) {
        te32r.mutex_lock(&buf_mtx);
        /* 读取 shared_buf */
        te32r.mutex_unlock(&buf_mtx);
        te32r.delay(CONSUMER_PERIOD_TICKS);
    }
}
```

### 18.4 多线程同步（事件标志组）

```c
static TE_32R_Event_t sync_evt;

/* 线程 A 完成后置位 A 的位 */
te32r.event_set(&sync_evt, EVT_BIT_A);

/* 线程 B 完成后置位 B 的位 */
te32r.event_set(&sync_evt, EVT_BIT_B);

/* 线程 C 等待 A 和 B 都完成 */
te32r.event_wait(&sync_evt, EVT_BIT_A | EVT_BIT_B, TE_32R_EVENT_AND);
```

### 18.5 周期定时任务

```c
static TE_32R_Timer_t heartbeat_tmr;
static TE_32R_Sem_t heartbeat_sem;

static void heartbeat_cb(void *arg)
{
    te32r.sem_post((TE_32R_Sem_t *)arg);
}

/* 初始化 */
te32r.sem_init(&heartbeat_sem, INITIAL_COUNT);
te32r.timer_init(&heartbeat_tmr, heartbeat_cb, &heartbeat_sem, HEARTBEAT_PERIOD_TICKS);
te32r.timer_start(&heartbeat_tmr);

/* 线程中 */
for (;;) {
    te32r.sem_wait(&heartbeat_sem);
    /* 每 HEARTBEAT_PERIOD_TICKS 个 tick 执行一次 */
}
```

---

## 19. 常见陷阱

### 19.1 线程入口 return

```c
/* ❌ 错误：入口函数 return 了 */
static void my_entry(void)
{
    do_something();
    /* 隐式 return → 关中断停机（整机停摆，不是仅本线程卡死） */
}

/* ✅ 正确：死循环 */
static void my_entry(void)
{
    for (;;) {
        do_something();
        te32r.delay(IDLE_INTERVAL_TICKS);
    }
}
```

### 19.2 ISR 中调阻塞 API

```c
/* ❌ 错误：ISR 中调 delay —— 不会返回 ERR_CONTEXT，而是把被中断的线程
   错误地挂进延时链，该线程将陷入非预期阻塞，调度状态被污染 */
void EXTI0_IRQHandler(void)
{
    te32r.delay(DEBOUNCE_TICKS);  /* 严禁！毁掉被中断线程的调度状态 */
}

/* ✅ 正确：ISR 中只调非阻塞 API */
void EXTI0_IRQHandler(void)
{
    te32r.queue_send(target, &data, len);   /* OK */
    te32r.sem_post(&sem);                   /* OK */
    te32r.event_set(&evt, EVT_BIT_WAKE);    /* OK */
}
```

### 19.3 队列未清零

```c
/* ❌ 错误：局部变量队列未清零 */
void setup(void)
{
    TE_32R_Queue_t q;  /* 未初始化，bound_owner 是垃圾值 */
    /* ... */
}

/* ✅ 正确：static 自动清零，或手动 memset */
static TE_32R_Queue_t q;  /* static → 自动清零 */
```

### 19.4 栈太小

```c
/* ❌ 危险：栈低于内核要求的最小值 */
static uint32_t my_stack[TINY_STACK_WORDS];  /* 小于最小值，必炸 */

/* ✅ 正确：在最小值之上留足余量 */
static uint32_t my_stack[SAFE_STACK_WORDS];
```

运行时用 `te32r.stack_used()` 检查栈水位，确保峰值使用留有余量。

### 19.5 忙等

```c
/* ❌ 错误：忙等标志位 */
while (!flag) { }  /* 浪费 CPU，饿死低优先级 */

/* ✅ 正确：用内核阻塞原语 */
te32r.sem_wait(&sem);  /* 阻塞，CPU 让给其他线程 */
```

---

## 20. 调试技巧

### 20.1 栈水位检查

```c
uint16_t used = te32r.stack_used(my_tcb);
uint16_t total = MY_STACK_WORDS;  /* 该线程栈的总字数 */
/* used 占 total 的比例过高 → 栈偏小，建议增大 */
```

### 20.2 线程计数

```c
uint8_t n = te32r.count();  /* 已创建线程总数 */
```

### 20.3 当前线程

```c
TE_32R_Thread_t *t = te32r.self();  /* 主上下文返回 NULL */
```

### 20.4 栈溢出诊断

```c
/* 在事故钩子中 */
void te_32r_stack_fault_hook(void)
{
    /* th_stack_fault: 事故线程 TCB（NULL = ISR 栈溢出） */
    /* th_stack_fault_site: 事故发生的层级 L1 / L2 / L3 */
    /* 裸写 UART 输出诊断 */
}
```

---

## 21. 超时赛跑机制

所有 `_to` 后缀的 API 都面临同一个问题：**事件到达和 tick 超时两条路径可能同时触发**。
内核用统一的赛跑裁决机制保证无竞态。

### 21.1 两条唤醒路径

```mermaid
flowchart TD
    CALL["线程调用 xxx_wait_to(ticks)"] --> WAIT["挂入等待链（等条件）"]
    CALL --> DELAY["挂入延时链（等 tick 到期）"]

    WAIT -->|"① 条件满足<br/>消息到达 / 信号量释放 /<br/>锁释放 / 事件匹配 / 通知到达"| WAKE["唤醒"]
    DELAY -->|"② tick 到期"| WAKE

    WAKE --> RULE["谁先到谁赢<br/>后到者发现线程已不在等待链 → 无事可做"]

    style WAIT fill:#69f,stroke:#333
    style DELAY fill:#ff9,stroke:#333
    style WAKE fill:#9f9,stroke:#333
```

### 21.2 统一裁决方式

唤醒后不靠标志位判断谁赢，而是**重新查条件**：

```mermaid
flowchart TD
    A["线程被唤醒（从阻塞返回）"] --> B{"重新检查条件是否满足"}
    B -->|"满足"| C["条件赢 → 返回 OK"]
    B -->|"不满足"| D["超时赢 → 返回 ERR_TIMEOUT"]

    style C fill:#9f9,stroke:#333
    style D fill:#f66,stroke:#333
```

无竞态：检查在临界区内，条件不会在检查瞬间改变。

### 21.3 各 API 赛跑细节

| API | 赛跑裁决方式 |
|-----|-------------|
| `queue_receive_to` | 唤醒后重新出队，出队成功 = 消息赢，失败 = 超时赢 |
| `sem_wait_to` | 唤醒后重新查计数是否大于零，是 = 信号量赢，否 = 超时赢 |
| `mutex_lock_to` | 唤醒后重新查持有者：为空或已直接移交给本线程 = 锁赢，仍被他人持有 = 超时赢 |
| `event_wait_to` | 唤醒后用 `wait_obj` 是否为空判断，非空 = 事件赢，空 = 超时赢 |
| `notify_wait_to` | 唤醒后重新查通知挂起标志是否非零，是 = 通知赢，否 = 超时赢 |

---

## 22. 设计决策

### 22.1 PendSV 唯一入口

SysTick ISR 只做记账：`tick++`、`_timer_tick()`、可选的滴答钩子、请求调度，
然后由 PendSV 完成决策。
**调度决策在 PendSV 中完成，SysTick 极短（几条指令），不长占中断。**

```mermaid
flowchart LR
    subgraph SYSTICK["SysTick（极短）"]
        direction TB
        ST1["tick++"]
        ST2["_timer_tick()"]
        ST3["请求调度"]
        ST4["触发 PendSV"]
        ST1 --> ST2 --> ST3 --> ST4
    end

    subgraph PENDSV["PendSV（可能较长）"]
        direction TB
        PV1["L1 检查"]
        PV2["保存上下文"]
        PV3["te_32r_schedule()<br/>（内含 _delayed_wake、L3/L2 检查）"]
        PV4["恢复目标上下文"]
        PV5["返回"]
        PV1 --> PV2 --> PV3 --> PV4 --> PV5
    end

    ST4 --> PV1

    style SYSTICK fill:#e8f5e9,stroke:#4caf50
    style PENDSV fill:#fff3e0,stroke:#ff9800
```

优势：
- SysTick 执行期间中断不关，更高优先级 ISR 可立即响应
- 所有上下文切换逻辑集中在 PendSV，易于审计和维护

### 22.2 一队一主

每个线程最多绑定一个消息队列，ISR 发消息时最多一个等待者：

```mermaid
flowchart TD
    ISR["ISR 调 queue_send()"] --> Q["查 target→queue<br/>→ 唯一队列"]
    Q --> OWNER["查队列的 bound_owner<br/>→ 唯一等待线程"]
    OWNER --> WAKE["有等待者 → 直接唤醒，无需遍历"]

    style ISR fill:#f66,stroke:#333
    style WAKE fill:#9f9,stroke:#333
```

- 不需要遍历等待链：队列最多只有一个等待者，唤醒就是直接摘链
- 队列操作本身在临界区内完成，ISR 抢占线程不会破坏队列状态
- 常数级唤醒：与线程总数无关

### 22.3 宽位 tick 域

内核 tick 计数器用超宽整型，实际使用中永不溢出：

- tick 频率再高，计数器宽度也远超工程寿命内的累加量
- 无需处理回绕，所有延时计算用无符号减法自然正确
- 位宽大于目标架构字宽，读取非原子，需临界区保护（内核内部已处理）

### 22.4 保存/恢复式临界区

`TE_32R_CRITICAL_VAR` 声明保存位，`TE_32R_ENTER_CRITICAL()` 把当前中断状态存进去并关中断，
`TE_32R_EXIT_CRITICAL()` 恢复：

```c
#define TE_32R_CRITICAL_VAR      uint32_t __te_32r_primask
#define TE_32R_ENTER_CRITICAL()  __te_32r_primask = port_critical_enter()
#define TE_32R_EXIT_CRITICAL()   port_critical_exit(__te_32r_primask)
```

- 嵌套安全：内层 EXIT 恢复内层保存的状态，不会误开中断
- 不需要 TCB 存嵌套深度，零额外 RAM
- 缺点：每个临界块多一个状态变量，占用一点栈空间

### 22.5 编译期断言锁

`te_32r_assert.h` 与 `te_32r_internal.h` 中集中定义编译期断言，按组划分，覆盖：

| 断言组 | 检查内容 |
|--------|---------|
| A0x 组 | psc 布局与大小锁、TCB 大小锁 |
| A1x 组 | 移植配置合法性：两个压帧字数上界、不可同时为零、各自为 0 或至少 4 字、金丝区深度下限、栈检测层级范围 |
| A2x 组 | 线程配置与裁剪一致性：优先级档数范围与二的幂、ISR 栈下限、时间片上界、优先级继承依赖互斥锁、裁剪档位范围 |
| A3x 组 | 消息队列配置：队列容量范围、单条消息字节数范围 |

配置错误 → 编译即炸（负数组长度技巧，C90 兼容），不等到运行。