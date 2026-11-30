# TE_32R 内核设计说明书

> 面向初学者的内核原理指南。读完本文，你将理解 TE_32R 内核的每一个零件为什么存在、怎么运转、彼此如何协作。

---

## 目录

- [1. 内核是什么](#1-内核是什么)
  - [1.1 没有内核的世界](#11-没有内核的世界)
  - [1.2 有内核的世界](#12-有内核的世界)
  - [1.3 内核给你什么](#13-内核给你什么)
- [2. 三层世界](#2-三层世界)
  - [2.1 ISR 层（最高）](#21-isr-层最高)
  - [2.2 线程层（中间）](#22-线程层中间)
  - [2.3 主上下文（最低）](#23-主上下文最低)
  - [2.4 谁抢谁？一张表说清](#24-谁抢谁一张表说清)
- [3. 一个线程的一生](#3-一个线程的一生)
  - [3.1 状态流转图](#31-状态流转图)
  - [3.2 五个核心状态](#32-五个核心状态)
  - [3.3 超时状态的赛跑](#33-超时状态的赛跑)
  - [3.4 创建：从 DORMANT 到 READY](#34-创建从-dormant-到-ready)
  - [3.5 首次派发：从栈帧到入口](#35-首次派发从栈帧到入口)
- [4. 调度：谁上 CPU](#4-调度谁上-cpu)
  - [4.1 一次完整的切换流程](#41-一次完整的切换流程)
  - [4.2 账实分离](#42-账实分离)
  - [4.3 延时链扫描](#43-延时链扫描)
  - [4.4 位图 O(1) 派发](#44-位图-o1-派发)
  - [4.5 决策表：五种情况](#45-决策表五种情况)
  - [4.6 时间片轮转](#46-时间片轮转)
  - [4.7 psc 通信区：汇编和 C 的桥梁](#47-psc-通信区汇编和-c-的桥梁)
- [5. 线程间通信](#5-线程间通信)
  - [5.1 消息队列](#51-消息队列)
  - [5.2 信号量](#52-信号量)
  - [5.3 互斥锁](#53-互斥锁)
  - [5.4 事件标志组](#54-事件标志组)
  - [5.5 线程通知](#55-线程通知)
- [6. 定时器](#6-定时器)
  - [6.1 定时器 vs delay](#61-定时器-vs-delay)
  - [6.2 周期 vs 单次](#62-周期-vs-单次)
  - [6.3 回调在 ISR 上下文](#63-回调在-isr-上下文)
  - [6.4 定时器链](#64-定时器链)
- [7. 栈：每个线程的私有内存](#7-栈每个线程的私有内存)
  - [7.1 栈里装什么](#71-栈里装什么)
  - [7.2 最小栈为什么是 36 字](#72-最小栈为什么是-36-字)
  - [7.3 栈溢出检测：三层体系](#73-栈溢出检测三层体系)
  - [7.4 水位法：栈用了多少](#74-水位法栈用了多少)
  - [7.5 事故处理](#75-事故处理)
- [8. 数据结构一览](#8-数据结构一览)
  - [8.1 TCB：线程的身份证](#81-tcb线程的身份证)
  - [8.2 双向链表：内核的血管](#82-双向链表内核的血管)
  - [8.3 就绪位图](#83-就绪位图)
  - [8.4 文件依赖图](#84-文件依赖图)
- [9. 配置与 RAM 预算](#9-配置与-ram-预算)
  - [9.1 可配置参数](#91-可配置参数)
  - [9.2 每线程 RAM 拆解](#92-每线程-ram-拆解)
  - [9.3 典型 RAM 预算](#93-典型-ram-预算)
  - [9.4 编译期断言锁](#94-编译期断言锁)
- [10. 从源码到硬件](#10-从源码到硬件)
  - [10.1 每个文件管什么](#101-每个文件管什么)
  - [10.2 启动顺序](#102-启动顺序)
  - [10.3 临界区](#103-临界区)
  - [10.4 PendSV 优先级最低](#104-pendsv-优先级最低)
  - [10.5 移植到别的芯片](#105-移植到别的芯片)

## 1. 内核是什么

### 1.1 没有内核的世界

你写过裸机程序吗？大概是这个样子：

```c
int main(void)
{
    while (1) {
        read_sensor();    // 读传感器
        process_data();   // 处理数据
        update_display(); // 刷新屏幕
        check_button();   // 检查按键
    }
}
```

问题来了：

- `process_data()` 要算 50ms，这 50ms 里按键没人响应、屏幕不刷新
- `update_display()` 要发 SPI 数据 10ms，传感器数据丢了
- 想让按键"立刻"响应？你得把 `check_button()` 插到每个函数中间——代码变成意大利面

**根本原因**：所有任务串行执行，一个慢了，全部等着。

### 1.2 有内核的世界

内核做的事很简单：**让多个任务"同时"跑**。

当然 CPU 只有一个核，同一时刻只能执行一条指令。内核的做法是——**快速切换**：

```
时间 →
├─ 线程A 跑 2ms ─┤                ├─ 线程A 跑 2ms ─┤
                 ├─ 线程B 跑 1ms ─┤
                                                  ├─ 线程C 跑 ...
```

切换速度足够快（每 1ms 切一次），人眼和传感器都觉得大家同时在跑。

### 1.3 内核给你什么

| 能力 | 没有内核 | 有内核 |
|------|---------|--------|
| 多任务 | 轮询，一个慢了全等 | 抢占，高优先级随时打断低优先级 |
| 等待 | `while (!flag);` 浪费 CPU | `delay(100);` 让出 CPU 给别人 |
| 通信 | 全局变量 + 手动同步 | 消息队列、信号量，内核保证安全 |
| 定时 | 自己数 tick | 软件定时器，到期自动回调 |

**一句话**：内核是 CPU 时间的分配器——谁该跑、跑多久、什么时候换人，内核说了算。

---

## 2. 三层世界

TE_32R 把运行环境分成三层，优先级从高到低：

```mermaid
graph TB
    subgraph "优先级最高"
        ISR["ISR 层<br/>SysTick / 外设中断<br/>可打断任何人"]
    end
    subgraph "优先级中间"
        THREAD["线程层<br/>线程 1~N，抢占调度<br/>数值越大优先级越高"]
    end
    subgraph "优先级最低"
        MAIN["主上下文<br/>裸 main 循环<br/>随时可被线程抢占"]
    end
    ISR -->|打断| THREAD
    ISR -->|打断| MAIN
    THREAD -->|抢占| MAIN
```

### 2.1 ISR 层（最高）

- **谁在这里**：SysTick 中断、UART 中断、ADC 中断……所有硬件中断
- **能做什么**：读硬件寄存器、向线程发消息（`queue_send`）、释放信号量（`sem_post`）、设置事件（`event_set`）
- **不能做什么**：调 `delay`、调 `queue_receive`——这些会阻塞，ISR 不能阻塞
- **关键规则**：ISR 必须短。进来、干活、出去，越快越好

### 2.2 线程层（中间）

- **谁在这里**：你创建的所有线程，优先级 1 ~ 15（默认配置）
- **数值越大优先级越高**：优先级 15 的线程可以打断优先级 3 的线程
- **同级时间片轮转**：两个优先级都是 5 的线程，每 2 tick 轮换一次
- **能做什么**：所有 API 都能调（`delay`、`queue_receive`、`mutex_lock`……）
- **阻塞是合法的**：调 `delay(100)` 后线程睡着，CPU 给别人用——这不是浪费，这是**让出**

### 2.3 主上下文（最低）

- **谁在这里**：`main()` 函数里 `te32r.start()` 之后的代码
- **优先级 = 0**：比任何线程都低，随时被抢占
- **没有 TCB**：主上下文不是线程，不能调 `delay`、`queue_receive` 等仅线程可用的 API
- **典型用法**：做初始化、创建线程，然后跑一些不重要的后台工作

### 2.4 谁抢谁？一张表说清

| 被打断者 | 打断者 | 会发生吗？ |
|---------|--------|-----------|
| 主上下文 | 任何线程 | ✅ 一定被抢占 |
| 低优先级线程 | 高优先级线程 | ✅ 立刻被抢占 |
| 同优先级线程 | 同优先级线程 | ⏱️ 时间片到期才轮转 |
| 高优先级线程 | 低优先级线程 | ❌ 绝不可能 |
| 任何线程 | ISR | ✅ 中断随时打断 |
| ISR | 线程 | ❌ 中断不能被线程打断 |

---

## 3. 一个线程的一生

### 3.1 状态流转图

线程有 13 个状态，看起来很多，但核心只有 5 个，其余是"带超时"的变体：

```mermaid
stateDiagram-v2
    [*] --> DORMANT : 静态分配\nTCB 清零

    DORMANT --> READY : te32r.create()

    READY --> RUNNING : 调度器选中\n（最高优先级链头）

    RUNNING --> READY : yield()\n或被更高优先级抢占\n或时间片到期
    RUNNING --> DELAYED : delay() / delay_until()
    RUNNING --> WAIT_QUEUE : queue_receive()
    RUNNING --> WAIT_QUEUE_TIMEOUT : queue_receive_to(ticks)
    RUNNING --> WAIT_SEM : sem_wait()
    RUNNING --> WAIT_SEM_TIMEOUT : sem_wait_to(ticks)
    RUNNING --> WAIT_MUTEX : mutex_lock()
    RUNNING --> WAIT_MUTEX_TIMEOUT : mutex_lock_to(ticks)
    RUNNING --> WAIT_EVENT : event_wait()
    RUNNING --> WAIT_EVENT_TIMEOUT : event_wait_to(ticks)
    RUNNING --> WAIT_NOTIFY : notify_wait()
    RUNNING --> WAIT_NOTIFY_TIMEOUT : notify_wait_to(ticks)

    DELAYED --> READY : tick 到期

    WAIT_QUEUE --> READY : queue_send() 唤醒
    WAIT_QUEUE_TIMEOUT --> READY : 消息先到\n或超时到期

    WAIT_SEM --> READY : sem_post() 唤醒
    WAIT_SEM_TIMEOUT --> READY : 信号量先到\n或超时到期

    WAIT_MUTEX --> READY : mutex_unlock() 唤醒
    WAIT_MUTEX_TIMEOUT --> READY : 锁先释放\n或超时到期

    WAIT_EVENT --> READY : event_set() 匹配
    WAIT_EVENT_TIMEOUT --> READY : 事件先匹配\n或超时到期

    WAIT_NOTIFY --> READY : notify() 唤醒
    WAIT_NOTIFY_TIMEOUT --> READY : 通知先到\n或超时到期
```

### 3.2 五个核心状态

| 状态 | 人在哪？ | 什么时候进？ | 什么时候出？ |
|------|---------|------------|------------|
| **DORMANT** | 还没出生 | TCB 清零的初始态 | `te32r.create()` |
| **READY** | 在就绪链上排队 | 被唤醒、被创建、yield | 调度器选中上 CPU |
| **RUNNING** | 正在用 CPU | 调度器选中 | 阻塞、让出、被抢占 |
| **DELAYED** | 在延时链上睡觉 | `delay()` | tick 到期 |
| **WAIT_xxx** | 在各种等待链上 | `queue_receive`、`sem_wait` 等 | 消息/信号/锁/事件到来 |

### 3.3 超时状态的赛跑

带超时的等待（如 `queue_receive_to(ticks)`）有两条唤醒路径：

```mermaid
graph LR
    T["线程进入<br/>WAIT_QUEUE_TIMEOUT"] --> Q["消息到了<br/>（queue_send 路径）"]
    T --> K["tick 到期<br/>（延时链路径）"]
    Q --> W["谁先到谁赢<br/>后到者发现线程已 READY<br/>无事可做"]
    K --> W
```

**没有标志位，没有竞争条件**。内核的处理方式：
- 消息先到 → 从延时链摘除，挂入就绪链
- 超时先到 → 从等待链摘除（如果有），挂入就绪链
- 后到者发现线程已经是 READY → 什么都不做

### 3.4 创建：从 DORMANT 到 READY

当你调 `te32r.create()` 时，内核做了这些事：

```mermaid
flowchart TD
    A["te32r.create(tcb, &cfg)"] --> B{参数校验}
    B -->|失败| C["返回 ERR_PARAM 等"]
    B -->|通过| D["刷栈底漆<br/>（金丝 + 水位魔数）"]
    D --> E["进入临界区"]
    E --> F["写入 TCB 字段<br/>entry/stack/prio/queue..."]
    F --> G{cfg.queue != NULL?}
    G -->|是| H["绑定队列<br/>reset + bound_owner = t"]
    G -->|否| I["queue 字段存 NULL"]
    H --> J["搭初始栈帧<br/>port_thread_stack_init()"]
    I --> J
    J --> K["state = READY<br/>挂入就绪链"]
    K --> L["退出临界区"]
    L --> M{调度器已启动?}
    M -->|是| N["请求调度<br/>（高优先级线程即刻抢占）"]
    M -->|否| O["等 start() 统一引爆"]
    N --> P["返回 OK"]
    O --> P
```

### 3.5 首次派发：从栈帧到入口

新线程的栈不是空的——内核在 `port_thread_stack_init()` 里伪造了一个"被中断的现场"：

```
高地址
  ┌──────────────┐
  │ xPSR = 0x01000000  │  ← Thumb 位，CM3 必须
  │ PC   = entry | 1   │  ← 线程入口地址
  │ LR   = trap  | 1   │  ← 兜底返回（→ _thread_trap 关中断停机）
  │ R12  = 0            │
  │ R3   = 0            │  ← 硬件异常帧
  │ R2   = 0            │     （CPU 自动弹的格式）
  │ R1   = 0            │
  │ R0   = 0            │
  ├─────────────────────┤
  │ R11  = 0            │
  │ ...  = 0            │  ← callee-saved 帧
  │ R4   = 0            │     （8 个字，CM3）
  └──────────────────────┘
低地址 = SP 返回值
```

当 PendSV 第一次恢复这个线程时：

1. 弹出 R4-R11（全是 0，无所谓）
2. 硬件自动弹出异常帧 → **PC 跳到 entry**，线程开始跑
3. 如果线程体不小心 `return` 了 → **LR 跳到 `_thread_trap`**：
   **先关中断 → `trap_hit++` → 调用 `te_32r_thread_return_hook()` → 死循环停机**。
   调试器一挂即知（PC 停在 trap 的 `for(;;)`、`PRIMASK==1`、`trap_hit>0`）

> **次序陷阱（务必注意）**：`_thread_trap` 运行在**线程模式（PSP）**，
> 若不先关中断，更高优先级的忙等线程会抢占它，钩子被腰斩、
> 后续关中断永远执行不到，系统进入"半死"状态（中断仍开、调度器仍在跑）。
> 因此这里的次序是 **关中断 → 记录 → 钩子 → 停机**，
> 与 `_stack_fault` 的 **记录 → 钩子 → 关中断 → 停机** **刻意相反**——
> 后者运行在 **PendSV 异常上下文**，异常服务例程本身不会被线程抢占，故可以先钩子后关中断。
> 详见使用手册 §4.3 与 §13.3。

---

## 4. 调度：谁上 CPU

### 4.1 一次完整的切换流程

从 SysTick 中断到下一个线程跑起来，经历了什么？

```mermaid
sequenceDiagram
    participant ST as SysTick
    participant PV as PendSV (汇编)
    participant SC as te_32r_schedule (C)
    participant HW as 硬件

    ST->>ST: tick++
    ST->>PV: 置位 PENDSVSET

    PV->>PV: ① 读 psc.current
    PV->>PV: ② L1 边界检查：SP < 栈底 + 48?
    alt 栈溢出
        PV->>PV: 跳转 _stack_fault（永不返回）
    else 正常
        PV->>PV: ③ 保存 R4-R11，写 psc.saved_sp
        PV->>SC: ④ BL te_32r_schedule
        Note over SC: C 搬 saved_sp → TCB.sp<br/>_delayed_wake() 扫延时链<br/>L3 ISR 栈金丝校验<br/>决策表选 next<br/>L2 next 栈金丝校验<br/>写 psc.target_sp
        SC-->>PV: 返回（void）
        PV->>PV: ⑤ 读 psc.target_sp
        PV->>PV: 恢复 R4-R11
        PV->>HW: MSR PSP, 异常返回
        HW->>HW: 硬件弹 R0-R3,PC,xPSR
        Note over HW: next 线程开始执行！
    end
```

### 4.2 账实分离

TE_32R 的核心设计思想：**记账和调度分开**。

| 角色 | 做什么 | 在哪 |
|------|--------|------|
| **SysTick** | 只记账：`tick++`，然后请调度器来一趟 | 几条指令 |
| **PendSV** | 存取上下文（汇编）+ 调度决策（C） | 切换引擎 |
| **te_32r_schedule** | 决定谁该上 CPU | 纯 C，可调试 |

SysTick 绝不做调度决策——它只管推进时间轴。这样 SysTick 极短（几条指令），不会长占中断。

### 4.3 延时链扫描

每次调度前，内核扫描延时链，把到期的线程搬到就绪链：

```mermaid
graph LR
    subgraph "延时链（按 wake_tick 升序）"
        A["A: tick=103"] --> B["B: tick=107"] --> C["C: tick=200"]
    end
    subgraph "就绪链"
        R["..."]
    end
    A -->|"103 ≤ now<br/>到期！摘下"| R
    B -->|"107 > now<br/>未到期，早退"| X["停止扫描"]
```

**升序排列的好处**：遇到第一个未到期的节点就可以停——后面的更晚，必然也没到期。这是 O(k) 复杂度，k 是到期线程数，不是链总长。

### 4.4 位图 O(1) 派发

怎么从 16 个优先级里找出最高的非空就绪链？遍历？太慢。

TE_32R 用一个 32 位整数做位图：

```
ready_map = 0b...00010100
                       ││└── 优先级 2 非空
                       │└─── 优先级 4 非空
                       └──── 优先级 6 非空

CLZ(0b...00010100) = 25
最高优先级 = 31 - 25 = 6    ← 一条 ARM CLZ 指令，单周期！
```

```mermaid
graph TB
    BM["位图 ready_map"] -->|"CLZ → 单周期"| P["最高优先级 = 6"]
    P --> RL["ready[6] 链"]
    RL -->|"摘链头"| T["线程上 CPU"]
```

**位图和链表严格一致**——挂入就绪链时置位，摘除时如果链空了就清位。所有操作在同一个临界区里，不会出现"位图说有但链上没有"。

### 4.5 决策表：五种情况

调度器拿到当前线程 `prev` 和最高就绪候选 `cand` 后，按这张表决策：

| prev | cand | 动作 | 通俗解释 |
|------|------|------|---------|
| NULL（主上下文） | 任意 | 摘 cand 上 CPU | 主上下文总是让路 |
| RUNNING，cand 更低或无 | — | 继续 | 没人比当前更重要 |
| RUNNING，cand 同级 | 时间片到期？ | 到期→轮转；未到期→继续 | 同级轮流坐 |
| RUNNING，cand 更高 | — | 真抢占 | 更重要的来了，立刻让位 |
| 已阻塞/让出 | 任意 | 摘 cand 上 CPU | 当前已经不跑了，换人 |

### 4.6 时间片轮转

当 `TE_32R_THREAD_TIME_SLICE = 2`（默认）时：

```mermaid
gantt
    title 同级时间片轮转（优先级都是 5）
    dateFormat X
    axisFormat %s

    section 线程A
    运行   :0, 2
    等待   :2, 4
    运行   :4, 6
    等待   :6, 8

    section 线程B
    等待   :0, 2
    运行   :2, 4
    等待   :4, 6
    运行   :6, 8
```

- 每个线程上 CPU 时，内核设 `slice_end = tick + 2`
- 下次调度时，如果 `tick < slice_end` → 继续；`tick >= slice_end` → 排到同级链尾，换下一个
- 设 `TE_32R_THREAD_TIME_SLICE = 0` → 禁用时间片，恢复 FIFO 语义（谁先就绪谁先跑完）

### 4.7 psc 通信区：汇编和 C 的桥梁

汇编不直接访问 TCB——所有数据通过一个 5 字的结构体交换：

```
struct te_32r_psc {
    void * volatile current;        // 偏移 0 ：当前线程 TCB（NULL = 主上下文）
    uint32_t * volatile stack_base; // 偏移 4 ：当前线程栈底（L1 检查用）
    uint32_t volatile saved_sp;     // 偏移 8 ：保存的 SP（汇编写 → C 读）
    uint32_t volatile target_sp;    // 偏移 12：目标 SP（C 写 → 汇编读）
    uint32_t volatile main_sp;      // 偏移 16：主上下文 SP
};
```

数据流：

```mermaid
graph LR
    ASM["PendSV 汇编"] -->|"写 saved_sp"| PSC["psc 通信区"]
    PSC -->|"读 saved_sp"| C["te_32r_schedule"]
    C -->|"写 target_sp<br/>写 current<br/>写 stack_base"| PSC
    PSC -->|"读 target_sp"| ASM
```

**为什么不让汇编直接访问 TCB？**

因为 TCB 会随功能增加经常改——加字段、改顺序。如果汇编按偏移量硬编码访问 TCB，每次改 TCB 都要改汇编，很容易漏改出错。

psc 是接口契约，比 TCB 稳定得多——5 个字段，几乎不会变。TCB 怎么改都不影响汇编。

---

## 5. 线程间通信

### 5.1 消息队列

#### 一队一主

每个线程最多绑定一个邮箱，一个邮箱只属于一个线程：

```mermaid
graph LR
    ISR["ISR"] -->|"queue_send(tcb_A, ...) "| QA["线程A 的邮箱"]
    T1["线程B"] -->|"queue_send(tcb_A, ...) "| QA
    QA -->|"queue_receive()"| A["线程A"]
```

**为什么一队一主？**

因为 ISR 调 `queue_send` 时必须是非阻塞的。如果队列有多个等待者，ISR 要决定唤醒谁——这需要锁、需要判断、ISR 里不能做。

一队一主保证：**最多一个等待者**。ISR 发消息时，要么队列里有空位（直接写入），要么有一个等待者（直接唤醒），不需要锁，O(1)。

#### 队列可选绑定

不需要消息的线程可以传 `NULL`，省去 140B 的队列开销：

```c
TE_32R_Config_t cfg = {
    .entry       = blink_entry,
    .stack       = blink_stack,
    .stack_words = 64,
    .prio        = 5,
    .queue       = NULL,          // 无邮箱，省 140B
};
```

向无邮箱线程发消息 → 返回 `ERR_NO_QUEUE`。

#### 收发流程

```mermaid
sequenceDiagram
    participant ISR
    participant Q as 队列
    participant T as 线程

    alt 队列有空位
        ISR->>Q: queue_send() 写入
        Q-->>ISR: OK
    else 队列满
        ISR->>Q: queue_send()
        Q-->>ISR: ERR_FULL
    end

    alt 队列有消息
        T->>Q: queue_receive() 读出
        Q-->>T: OK + 数据
    else 队列空
        T->>T: 阻塞（WAIT_QUEUE）
        Note over T: 等 queue_send 唤醒
    end
```

#### 队列内部结构

```
TE_32R_Queue_t（默认配置 4×32）
┌──────────────────────────────────────────────────┐
│ buffer[0][32]  buffer[1][32]  buffer[2][32]  buffer[3][32]  │  ← 消息缓冲
│ len[0]  len[1]  len[2]  len[3]                              │  ← 每条长度
│ head=0  tail=2  count=2                                    │  ← 环形指针
│ bound_owner = &tcb                                         │  ← 绑定线程
└──────────────────────────────────────────────────┘
```

### 5.2 信号量

两种用法：

**通知型**（初始值 = 0）：ISR 通知线程"事办完了"

```mermaid
sequenceDiagram
    participant ISR
    participant S as 信号量<br/>count=0
    participant T as 线程

    T->>S: sem_wait() → count==0，阻塞
    ISR->>S: sem_post() → 有等待者，唤醒线程
    T->>T: 恢复运行
```

**资源池型**（初始值 = N）：保护 N 个同类资源

```mermaid
graph LR
    S["信号量<br/>count=3"] -->|"sem_wait()"| T1["线程A 拿到资源"]
    S -->|"sem_wait()"| T2["线程B 拿到资源"]
    S -->|"sem_wait()"| T3["线程C 拿到资源"]
    S -->|"count=0"| T4["线程D 阻塞等待"]
    T1 -->|"sem_post()"| S2["释放，count=1"]
    S2 -->|"唤醒"| T4
```

### 5.3 互斥锁

互斥锁解决的是**互斥访问**——同一时刻只有一个线程能进临界区。

#### 优先级继承

没有优先级继承时，会出现**优先级反转**：

```mermaid
gantt
    title 优先级反转（无继承）
    dateFormat X
    axisFormat %s

    section 低优先级 L
    获取锁   :0, 2
    被中优先级抢占   :2, 5
    恢复运行   :5, 7
    释放锁   :7, 8

    section 中优先级 M
    等待   :0, 2
    运行（抢占了L！）   :2, 5
    完成   :5, 6

    section 高优先级 H
    等待   :0, 7
    获取锁   :7, 9
```

高优先级 H 被中优先级 M 间接阻塞了！H 等 L 释放锁，但 M 抢占了 L——M 在中间"插队"。

**优先级继承**：H 等锁时，把 L 的优先级临时提升到 H 的级别：

```mermaid
gantt
    title 优先级继承
    dateFormat X
    axisFormat %s

    section 低优先级 L
    获取锁   :0, 2
    优先级提升到H   :2, 4
    释放锁，恢复原优先级   :4, 5

    section 中优先级 M
    等待   :0, 5
    运行   :5, 7

    section 高优先级 H
    等待   :0, 4
    获取锁   :4, 6
```

M 无法抢占 L（L 临时升到 H 级），H 等待时间有界。

#### 嵌套获取

同一线程可以对同一把锁多次 `mutex_lock()`，内核计数，必须等次数归零才真正释放：

```c
te32r.mutex_lock(&lock);    // nest_count = 1
te32r.mutex_lock(&lock);    // nest_count = 2（合法，同一线程）
te32r.mutex_unlock(&lock);  // nest_count = 1（未真正释放）
te32r.mutex_unlock(&lock);  // nest_count = 0（真正释放，唤醒等待者）
```

### 5.4 事件标志组

32 位标志位，每位代表一个事件。线程可以等**所有位都置 1**（AND）或**任一位置 1**（OR）：

```mermaid
graph TB
    subgraph "事件标志组 flags = 0b...0101"
        B0["bit0 = 1 ✅"]
        B1["bit1 = 0 ❌"]
        B2["bit2 = 1 ✅"]
        B3["bit3 = 0 ❌"]
    end

    B0 --> WA["线程A 等 bit0 AND bit1<br/>bit1=0 → 不满足，继续等"]
    B1 --> WB["线程B 等 bit0 OR bit2<br/>bit0=1 → 满足！唤醒"]
    B2 --> WB
```

等待模式：

| 模式 | 含义 |
|------|------|
| `TE_32R_EVENT_AND` | 所有指定位都置 1 才唤醒 |
| `TE_32R_EVENT_OR` | 任一指定位置 1 就唤醒 |
| `TE_32R_EVENT_CLEAR` | 唤醒后自动清除匹配的位（可组合） |

### 5.5 线程通知

最轻量的通信——一个 32 位值，覆写语义：

```mermaid
sequenceDiagram
    participant S as 发送者
    participant T as 目标线程

    T->>T: notify_wait() 阻塞
    S->>T: notify(0x1234) 唤醒
    T->>T: 收到 value = 0x1234

    Note over S,T: 如果连续发两次 notify<br/>后值覆盖前值（覆写语义）
```

**覆写 vs 队列**：队列是缓冲的（多条消息排队），通知是即时的（新值覆盖旧值）。通知零 RAM 开销（值存在 TCB 里），适合"只需要最新状态"的场景。

---

## 6. 定时器

### 6.1 定时器 vs delay

| | `delay(100)` | 定时器 period=100 |
|--|-------------|------------------|
| 谁调用 | 线程自己 | 内核在 ISR 里调回调 |
| 阻塞？ | 是，线程睡着 | 否，回调在 ISR 上下文 |
| 用途 | "我要等 100 tick 再继续" | "每 100 tick 执行一次某操作" |
| 上下文 | 线程上下文 | **ISR 上下文** |

### 6.2 周期 vs 单次

```mermaid
gantt
    title 定时器类型
    dateFormat X
    axisFormat %s

    section 周期定时器 (period=3)
    回调   :3, 4
    回调   :6, 7
    回调   :9, 10

    section 单次定时器 (period=0)
    回调   :5, 6
```

- **周期定时器**：`period > 0`，到期后自动重装，永不停歇
- **单次定时器**：`period = 0`，到期后停止，需要手动 `timer_start()` 重启

### 6.3 回调在 ISR 上下文

这是初学者最容易犯错的地方：

```c
// ❌ 错误！回调里不能调阻塞 API
static void my_cb(void *arg) {
    te32r.delay(10);           // ISR 里不能 delay！
    te32r.queue_receive(...);  // ISR 里不能阻塞收消息！
}

// ✅ 正确！回调里只能调 ISR-safe API
static void my_cb(void *arg) {
    te32r.queue_send(target, &data, len);  // 发消息，不阻塞
    te32r.sem_post(&sem);                  // 释放信号量，不阻塞
    te32r.event_set(&evt, 0x01);           // 设置事件，不阻塞
}
```

### 6.4 定时器链

所有活跃定时器按到期时刻升序串成单链，和延时链一样可以早退扫描：

```
定时器链（按 expire 升序）
  tmr_A (expire=103) → tmr_B (expire=107) → tmr_C (expire=200)

扫描：103 到期？是 → 执行回调，重装 → 继续
      107 到期？否 → 早退
```

---

## 7. 栈：每个线程的私有内存

### 7.1 栈里装什么

每个线程有自己的栈。栈里存的是函数调用信息：

```
高地址（栈底）
  ┌──────────────┐
  │ 金丝区 (4字)  │  ← 0xC0DECAFE，溢出检测用
  ├──────────────┤
  │ 水位漆 (N字)  │  ← 0xDEADBEEF，运行时被覆盖说明用到了多深
  ├──────────────┤
  │              │
  │  可用栈空间   │  ← 你的局部变量、函数调用帧都在这里
  │              │
  ├──────────────┤  ← SP（栈指针，往下长）
  │              │
  │  未使用空间   │  ← 还是 DEADBEEF（水位法扫描到这里就停）
  │              │
  └──────────────┘
低地址（栈顶）
```

### 7.2 最小栈为什么是 36 字

```
金丝 (GUARD_WORDS)        4 字   栈底金丝区，溢出检测
硬件异常帧                8 字   Cortex-M3 自动压入 (R0-R3, xPSR, PC, LR)
callee-saved              8 字   线程切换时压入 (R4-R11)
运行余量                 16 字   函数调用、局部变量
─────────────────────────────
合计                     36 字 = 144 字节
```

**异常帧和 callee-saved 不叠加**——它们轮流用同一片空间：
- 切换时：压入 callee-saved（R4-R11）
- 首次派发后：异常帧弹出，那片空间还给运行栈
- 三者共享，再小必炸

`te32r.create()` 的门槛就是 36 字，低于此直接返回 `ERR_PARAM`。

### 7.3 栈溢出检测：三层体系

```mermaid
flowchart TD
    P["PendSV 入口"] --> L1

    subgraph "L1：边界检查（最快）"
        L1["SP < 栈底 + 48 ?"]
        L1 -->|是| F1["_stack_fault(tcb, 1)<br/>STMDB 还没执行<br/>栈一个字都没多写"]
    end

    L1 -->|否| SAVE["保存上下文<br/>BL te_32r_schedule"]

    SAVE --> L3

    subgraph "L3：ISR 栈金丝（保底）"
        L3["ISR 栈底 C0DECAFE 还在吗?"]
        L3 -->|不在| F3["_stack_fault(NULL, 3)<br/>ISR 栈溢出<br/>无法指认肇事者"]
    end

    L3 -->|在| PICK["选出 next 线程"]

    PICK --> L2

    subgraph "L2：线程栈金丝（最准）"
        L2["next 栈底 C0DECAFE 还在吗?"]
        L2 -->|不在| F2["_stack_fault(next, 2)<br/>知道是谁溢出了"]
    end

    L2 -->|在| OK["正常派发"]
```

| 层 | 时机 | 检测什么 | 优势 |
|----|------|---------|------|
| **L1** | STMDB 之前 | SP 是否越过安全下界 | 最快，压栈前就拦住 |
| **L2** | 派发前 | 目标线程栈底金丝 | 最准，能检测渐进溢出 |
| **L3** | 调度决策前 | ISR 栈底金丝 | 保底，ISR 栈溢出会破坏调度本身 |

### 7.4 水位法：栈用了多少

栈初始化时，金丝区上方全部刷上 `0xDEADBEEF`。运行时，函数调用和局部变量覆盖这些值。扫描时从栈底向上找第一个非 `DEADBEEF` 的字——那就是栈水位。

```c
uint16_t used = te32r.stack_used(my_tcb);  // 返回已用字数
```

### 7.5 事故处理

栈溢出时，内核进入事故流程，**永不返回**：

```
① 记录现场 → th_stack_fault = tcb, th_stack_fault_site = 1/2/3
② 用户钩子 → te_32r_stack_fault_hook()（恰一次，中断还开着，可以 UART 输出）
③ 关中断   → 冻结，没人能再改现场
④ 死循环   → trap 语义，调试器一挂即知
```

---

## 8. 数据结构一览

### 8.1 TCB：线程的身份证

每个线程有一个 TCB（Thread Control Block），80 字节，20 个 32 位字：

```
偏移  字段              类型          说明
────────────────────────────────────────────────────────────
 0    entry             void(*)(void) 线程入口函数
 4    stack             uint32_t*     栈基址
 8    stack_words       uint16_t      栈大小（字）
10    prio              uint8_t       固有优先级 1~15
11    state             uint8_t       当前状态（ThreadState_t）
12    sp                uint32_t      上下文指针（C 读写，汇编通过 psc 间接访问）
16    wake_tick         uint64_t      绝对唤醒时刻
24    slice_end         uint64_t      时间片到期时刻
32    wait_obj          void*         等待的对象（队列/信号量/互斥锁/事件）
36    queue             Queue_t*      绑定邮箱（NULL = 无邮箱）
40    state_node        list_node_t   状态链节点（就绪/延时）
52    event_node        list_node_t   事件链节点（信号量/互斥锁/事件等待）
64    boost_prio        uint8_t       生效优先级（继承后）
65    notify_pending    uint8_t       通知待取标志
66    wait_mode         uint8_t       事件等待模式
67    _pad3[1]          uint8_t       对齐填充
68    held_head         Mutex_t*      持有互斥锁单链头
72    wait_flags        uint32_t      事件等待位模式
76    notify            uint32_t      通知值
────────────────────────────────────────────────────────────
总计 80 字节 = 20 字
```

**字段顺序不能改！** 内核有编译期断言锁定 `sizeof(TCB) == 20 * 4`，改了编译直接报错。新字段只能往尾部加。

### 8.2 双向链表：内核的血管

TCB 内嵌两个链表节点，让同一个 TCB 可以同时挂在两条链上：

```mermaid
graph TB
    subgraph "TCB"
        SN["state_node<br/>（就绪链 / 延时链）"]
        EN["event_node<br/>（信号量等待链 / 互斥锁等待链）"]
    end

    SN --> RL["就绪链 ready[5]"]
    EN --> WL["信号量等待链 sem.wait"]
```

| 链表 | 用途 | 排序 | 节点 |
|------|------|------|------|
| 就绪链 | 等 CPU | FIFO（尾插头摘） | state_node |
| 延时链 | 等 tick 到期 | 按 wake_tick 升序 | state_node |
| 信号量等待链 | 等信号量 | 按 prio 降序（链头最高） | event_node |
| 互斥锁等待链 | 等锁 | 按 prio 降序 | event_node |
| 事件等待链 | 等事件 | 按 prio 降序 | event_node |

就绪链是**循环双向链**（空链时 head=NULL），其余是普通双向链。

### 8.3 就绪位图

一个 `uint32_t` 整数，每一位对应一个优先级：

```
ready_map = 0b0000_0000_0000_0000_0000_0000_0110_0100
                                                    ││└─ 优先级 2 非空
                                                    │└── 优先级 5 非空
                                                    └─── 优先级 6 非空

最高优先级 = 31 - CLZ(ready_map) = 31 - 25 = 6
```

**位图和链表的一致性**是内核的核心不变量——挂入就绪链时置位，摘除时如果链空了就清位，所有操作在同一个临界区里。

### 8.4 文件依赖图

```mermaid
graph TB
    USER["用户代码<br/>#include TE_32R.h"] --> DEV_H["TE_32R.h<br/>API + 枚举 + 数据结构"]
    DEV_H --> CFG["te_32r_config.h<br/>用户配置中心"]
    DEV_H --> PORT_H["te_32r_port.h<br/>移植层接口 + 调度语义"]
    DEV_H --> LIST_H["te_32r_list.h<br/>双向链表"]
    PORT_H --> PLAT["te_32r_platform.h<br/>芯片头 + psc + 断言"]
    PORT_H --> PCFG["te_32r_port_config.h<br/>移植配置中心"]
    PLAT --> CFG
    PLAT --> PCFG

    DEV_C["TE_32R.c<br/>调度器实现"] --> INT_H["te_32r_internal.h<br/>TCB 完整定义 + 内部宏"]
    INT_H --> DEV_H
    SF["te_32r_stack_fault.c"] --> INT_H
    MQ["te_32r_msgq.c"] --> INT_H
    LIST_C["te_32r_list.c"] --> LIST_H
    LIST_C --> INT_H
    PORT_C["te_32r_port_cm3.c"] --> PORT_H
    ASM["te_32r_port_cm3_keil.s<br/>PendSV 汇编"] -->|"IMPORT"| PSC["psc 通信区"]
```

---

## 9. 配置与 RAM 预算

### 9.1 可配置参数

所有用户可改的参数在 `te_32r_config.h`：

| 参数 | 默认值 | 含义 | 合法范围 |
|------|--------|------|---------|
| `TE_32R_ISR_STACK_WORDS` | 128 | ISR 专用栈大小（字） | ≥ 64 |
| `TE_32R_THREAD_PRIO_LEVELS` | 16 | 优先级级数 | 2~32，2 的幂 |
| `TE_32R_THREAD_TIME_SLICE` | 2 | 同级时间片量子（tick） | 0=禁用, 1~N |
| `TASK_MSG_QUEUE_SIZE` | 4 | 每线程消息队列容量（条数） | ≥ 1 |
| `TASK_MSG_DATA_SIZE` | 32 | 每条消息最大字节数 | ≥ 1 |
| `TE_32R_IDLE_HOOK` | 0 | 空闲钩子开关 | 0 或 1 |
| `TE_32R_TICK_HOOK` | 0 | 滴答钩子开关 | 0 或 1 |

### 9.2 每线程 RAM 拆解

| 组件 | 大小 | 说明 |
|------|------|------|
| TCB | 80 B | 固定，不可调 |
| 栈 | `stack_words × 4` B | 用户定义，最小 144B |
| 队列 | 见下表 | 不需要消息可传 NULL，此项为 0 |

队列大小 = `4 + QUEUE_SIZE × DATA_SIZE + QUEUE_SIZE` 字节：

| 配置 | 队列大小 |
|------|---------|
| 4条×32B（默认） | 140 B |
| 2条×8B | 24 B |
| 1条×4B | 12 B |

### 9.3 典型 RAM 预算

STM32F103C8T6 有 20KB RAM。10 个线程，栈 64 字：

| 场景 | 计算 | 占比 |
|------|------|------|
| 全有默认队列 | 10 × (80+256+140) = 4,760B + 内核≈1,588B = **6,350B** | 31% |
| 6个无队列 + 4个有默认队列 | 6×336 + 4×476 = 3,920B + 1,588B = **5,508B** | 27% |
| 全无队列 | 10 × 336 = 3,360B + 1,588B = **4,948B** | 24% |

**结论**：10 个典型线程只占 31% RAM，绑绑有余。瓶颈不在线程数，在栈大小。

### 9.4 编译期断言锁

内核有 31 个编译期断言（A01~A31），改错配置编译直接报错：

| 类别 | 断言内容 |
|------|---------|
| 配置范围 | PRIO_LEVELS 是 2 的幂、TIME_SLICE 合法等 |
| sizeof 布局锁 | TCB 大小 = 20×4、psc 偏移量正确 |
| 架构约束 | GUARD_WORDS ≥ 1、ISR 栈 ≥ 最小值 |

---

## 10. 从源码到硬件

### 10.1 每个文件管什么

| 文件 | 职责 | 你会改吗？ |
|------|------|-----------|
| `TE_32R.h` | API 声明 + 枚举 + 用户可见数据结构 | 不会 |
| `TE_32R.c` | 调度器实现（调度决策 + 所有 API） | 不会 |
| `te_32r_internal.h` | TCB 完整定义 + 内部宏 | 不会 |
| `te_32r_config.h` | **用户配置中心** | **会！** 唯一需要改的 |
| `te_32r_platform.h` | 芯片头 + psc + 断言 | 移植时改芯片头 |
| `te_32r_port.h` | 移植层接口 + 调度语义约定 | 不会 |
| `te_32r_port_config.h` | 移植配置（最小栈字数等） | 移植时改 |
| `te_32r_port_cm3.c` | Cortex-M3 移植实现 | 移植到新架构时改 |
| `te_32r_port_cm3_keil.s` | PendSV 汇编 | 移植到新架构时改 |
| `te_32r_list.c/h` | 通用双向链表 | 不会 |
| `te_32r_msgq.c` | 消息队列操作 | 不会 |
| `te_32r_stack_fault.c` | 栈溢出检测 | 不会 |

### 10.2 启动顺序

从上电到第一个线程跑起来：

```mermaid
flowchart TD
    A["硬件复位"] --> B["SystemInit()<br/>配置时钟、Flash 延迟"]
    B --> C["main()"]
    C --> D["外设初始化<br/>UART / I2C / SPI ..."]
    D --> E["定义 TCB、栈、队列"]
    E --> F["TE_32R_Init()<br/>清零内核内部状态 + 刷 ISR 栈金丝"]
    F --> G["te32r.create() × N<br/>创建线程（DORMANT → READY）"]
    G --> H["te32r.start()"]
    H --> I["te_32r_ctx_migrate()<br/>主上下文迁到 PSP<br/>MSP 切到中断栈"]
    I --> J["启动 SysTick"]
    J --> K["第一次 PendSV<br/>调度器选出最高优先级线程"]
    K --> L["线程从 entry() 开始执行！"]
```

### 10.3 临界区

内核用**保存/恢复式**临界区：

```c
uint32_t pm = port_critical_enter();  // 读 PRIMASK，关中断，返回旧状态
// ... 临界区代码 ...
port_critical_exit(pm);               // 如果旧状态是开中断的，就恢复开
```

**为什么不用嵌套计数式？**

保存/恢复式更简单，不需要 TCB 里存嵌套深度。嵌套临界区也安全——内层 EXIT 看到旧状态是关中断的，不会误开。

### 10.4 PendSV 优先级最低

PendSV 优先级设为 0xFF（最低），保证所有中断都比切换重要：

```
优先级 0    SysTick（最高，不被任何中断抢占）
优先级 ...  UART / ADC / SPI 等外设中断
优先级 0xFF PendSV（最低，所有中断处理完才切换）
```

这样中断响应延迟 ≤ 当前中断处理时间，不受调度影响。

### 10.5 移植到别的芯片

需要改的文件：

| 改什么 | 改哪里 |
|--------|--------|
| 芯片头文件 | `te_32r_platform.h` 的 `#include "stm32f10x.h"` |
| CALLEE_SAVED_WORDS | 汇编文件 + `te_32r_port_config.h`（CM0=4, CM3=8, CM4+FPU=24） |
| CLZ 指令 | `te_32r_port_cm3.c` 的 `port_clz()`（没有 CLZ 指令的架构用软件实现） |
| 汇编文件 | 重写 `PendSV_Handler` 和 `te_32r_ctx_migrate`（不同架构不同指令） |
| 中断控制 | `port_critical_enter/exit`、`port_request_dispatch` |

**不需要改的**：`TE_32R.c`、`te_32r_list.c`、`te_32r_msgq.c`、`te_32r_stack_fault.c`——这些是纯 C 机制层，和硬件无关。

---

> **本文到此结束。** 如果你想知道每个 API 怎么调、参数什么意思，请看《TE_32R 使用手册》。如果你想知道怎么把内核搬到一块新芯片上，请看《TE_32R 移植指南》。