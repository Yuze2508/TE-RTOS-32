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
  - [3.2 核心状态](#32-核心状态)
  - [3.3 超时状态的赛跑](#33-超时状态的赛跑)
  - [3.4 创建：从 DORMANT 到 READY](#34-创建从-dormant-到-ready)
  - [3.5 首次派发：从栈帧到入口](#35-首次派发从栈帧到入口)
- [4. 调度：谁上 CPU](#4-调度谁上-cpu)
  - [4.1 一次完整的切换流程](#41-一次完整的切换流程)
  - [4.2 账实分离](#42-账实分离)
  - [4.3 延时链扫描](#43-延时链扫描)
  - [4.4 位图常数级派发](#44-位图常数级派发)
  - [4.5 决策表](#45-决策表)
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
  - [7.2 最小栈由哪几段拼成](#72-最小栈由哪几段拼成)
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
  - [9.2 每线程 RAM 由什么组成](#92-每线程-ram-由什么组成)
  - [9.3 RAM 预算怎么看](#93-ram-预算怎么看)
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

- `process_data()` 算一次要占住 CPU 很久，这期间按键没人响应、屏幕不刷新
- `update_display()` 发一屏 SPI 数据同样要等，传感器数据就这么丢了
- 想让按键"立刻"响应？你得把 `check_button()` 插到每个函数中间——代码变成意大利面

**根本原因**：所有任务串行执行，一个慢了，全部等着。

### 1.2 有内核的世界

内核做的事很简单：**让多个任务"同时"跑**。

当然 CPU 只有一个核，同一时刻只能执行一条指令。内核的做法是——**快速切换**：

```
时间 →
├─ 线程A 跑一小段 ─┤              ├─ 线程A 跑一小段 ─┤
                   ├─ 线程B 跑一小段 ─┤
                                      ├─ 线程C 跑 ...
```

切换速度足够快（每秒切很多次），人眼和传感器都觉得大家同时在跑。

### 1.3 内核给你什么

| 能力 | 没有内核 | 有内核 |
|------|---------|--------|
| 多任务 | 轮询，一个慢了全等 | 抢占，高优先级随时打断低优先级 |
| 等待 | `while (!flag);` 浪费 CPU | `delay(N);` 让出 CPU 给别人 |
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
        THREAD["线程层<br/>你创建的线程，抢占调度<br/>数值越大优先级越高"]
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

- **谁在这里**：你创建的所有线程，优先级从最低档排到最高档（最低档保留给主上下文，用户线程不使用）
- **数值越大优先级越高**：高档位线程可以打断低档位线程
- **同级时间片轮转**：同一档位的两个线程按时间片量子轮流上 CPU
- **能做什么**：所有 API 都能调（`delay`、`queue_receive`、`mutex_lock`……）
- **阻塞是合法的**：调 `delay(n)` 后线程睡着，CPU 给别人用——这不是浪费，这是**让出**

### 2.3 主上下文（最低）

- **谁在这里**：`main()` 函数里 `te32r.start()` 之后的代码
- **优先级最低**：处在所有线程之下，比任何线程都低，随时被抢占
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

线程状态按"等待什么"细分，看起来很多，但核心只有几种：就绪、运行、延时、阻塞等待、休眠；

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

### 3.2 核心状态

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
  ┌──────────────────────┐
  │ xPSR = Thumb 位已置位  │  ← CM3 必须，否则异常返回即故障
  │ PC   = entry 的 Thumb 地址 │  ← 线程入口地址
  │ LR   = trap 的 Thumb 地址  │  ← 兜底返回（→ _thread_trap 关中断停机）
  │ R12  = 清零           │
  │ R3   = 清零           │  ← 硬件异常帧
  │ R2   = 清零           │     （CPU 自动弹的格式）
  │ R1   = 清零           │
  │ R0   = 清零           │
  ├──────────────────────┤
  │ R11  = 清零           │
  │ ...  = 清零           │  ← 软件帧
  │ R4   = 清零           │     （字数由 PORT_SW_FRAME_WORDS 决定）
  └──────────────────────┘
低地址 = SP 返回值
```

当 PendSV 第一次恢复这个线程时：

1. 弹出 R4-R11（全为零，无所谓）
2. 硬件自动弹出异常帧 → **PC 跳到 entry**，线程开始跑
3. 如果线程体不小心 `return` 了 → **LR 跳到 `_thread_trap`**：
   **先关中断 → `th.trap_hit++` → 调用 `te_32r_thread_return_hook()` → 死循环停机**。
   调试器一挂即知（PC 停在 trap 的 `for(;;)`、PRIMASK 处于关中断状态、`th.trap_hit` 非零）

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
    PV->>PV: ② L1 边界检查：SP 越过安全下界了吗？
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
        HW->>HW: 硬件弹硬件异常帧（R0-R3、R12、LR、PC、xPSR）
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
        A["A: 最早到期"] --> B["B: 次早到期"] --> C["C: 最晚到期"]
    end
    subgraph "就绪链"
        R["..."]
    end
    A -->|"已到期<br/>摘下"| R
    B -->|"未到期<br/>早退"| X["停止扫描"]
```

**升序排列的好处**：遇到第一个未到期的节点就可以停——后面的更晚，必然也没到期。扫描开销只与"本批到期线程数"成正比，与链总长无关。

### 4.4 位图常数级派发

怎么从全部优先级里找出最高的非空就绪链？遍历？太慢。

TE_32R 用一个位图整数：每一位对应一档优先级，位为 1 表示该档有就绪线程。

```
ready_map = 0b…（每一位对应一档优先级）
               │ │ └─ 某档非空
               │ └─── 另一档非空
               └───── 更高一档非空

对位图做一次前导零计数（CLZ）：
从最高位往下数前导零，跳过这些零后遇到的第一个置位，就是最高就绪档
              ← 一条 ARM CLZ 指令，单周期！
```

```mermaid
graph TB
    BM["位图 ready_map"] -->|"CLZ → 单周期"| P["定位最高非空优先级"]
    P --> RL["该档优先级的就绪链"]
    RL -->|"摘链头"| T["线程上 CPU"]
```

**位图和链表严格一致**——挂入就绪链时置位，摘除时如果链空了就清位。所有操作在同一个临界区里，不会出现"位图说有但链上没有"。

### 4.5 决策表

调度器拿到当前线程 `prev` 和最高就绪候选 `cand` 后，按这张表决策：

| prev | cand | 动作 | 通俗解释 |
|------|------|------|---------|
| NULL（主上下文） | 任意 | 摘 cand 上 CPU | 主上下文总是让路 |
| RUNNING，cand 更低或无 | — | 继续 | 没人比当前更重要 |
| RUNNING，cand 同级 | 时间片到期？ | 到期→轮转；未到期→继续 | 同级轮流坐 |
| RUNNING，cand 更高 | — | 真抢占 | 更重要的来了，立刻让位 |
| 已阻塞/让出 | 任意 | 摘 cand 上 CPU | 当前已经不跑了，换人 |

> 时间片量子置零时，"同级"这一行的量子判断被编译期裁掉，同级候选一律按"继续"处理——
> 当前线程一直跑到自己阻塞或让出才交棒（FIFO 语义）。

### 4.6 时间片轮转

时间片量子由 `TE_32R_THREAD_TIME_SLICE` 指定（记为 Q），同级线程各跑 Q 个 tick 后轮换：

```
时间 →
线程A:  ├─ 运行 Q ─┤            ├─ 运行 Q ─┤
线程B:              ├─ 运行 Q ─┤            ├─ 运行 Q ─┤
```

- 每个线程上 CPU 时，内核设 `slice_end = tick + Q`
- 下次调度时，如果 `tick < slice_end` → 继续；`tick >= slice_end` → 排到同级链尾，换下一个
- 把 Q 置零 → 禁用时间片，恢复 FIFO 语义（谁先就绪谁先跑完）

### 4.7 psc 通信区：汇编和 C 的桥梁

汇编不直接访问 TCB——所有数据通过一个字段固定的结构体交换：

```
struct te_32r_psc {
    void * volatile current;        // 当前线程 TCB（NULL = 主上下文）
    uint32_t * volatile stack_base; // 当前线程栈底（L1 检查用）
    uintptr_t volatile saved_sp;    // 保存的 SP（汇编写 → C 读）
    uintptr_t volatile target_sp;   // 目标 SP（C 写 → 汇编读）
    uintptr_t volatile main_sp;     // 主上下文 SP
};
```

三个 SP 字段用 `uintptr_t`，指针宽度随架构自动跟随，64 位架构下不必改结构体。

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

psc 是接口契约，比 TCB 稳定得多——字段数量固定，几乎不会变。TCB 怎么改都不影响汇编。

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

因为 ISR 调 `queue_send` 时必须是非阻塞的。如果队列有多个等待者，ISR 就得决定唤醒哪一个——
这需要额外遍历等待链、比较优先级，在 ISR 里做这些既不划算也没必要。

一队一主保证：**最多一个等待者**。ISR 发消息时，要么队列里有空位（直接写入），
要么目标线程正阻塞在该队列上（直接把它搬回就绪链），既不需要遍历等待链、
也不需要额外判断该唤醒谁，开销恒定。整个入队与唤醒动作在同一个临界区里完成。

#### 队列可选绑定

不需要消息的线程可以传 `NULL`，省去整个队列的开销：

```c
TE_32R_Config_t cfg = {
    .entry       = blink_entry,
    .stack       = blink_stack,
    .stack_words = STACK_WORDS,
    .prio        = PRIO,
    .queue       = NULL,          // 无邮箱，省掉整个队列开销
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
TE_32R_Queue_t（容量 = QUEUE_SIZE 条，每条 = DATA_SIZE 字节）
┌──────────────────────────────────────────────────┐
│ buffer[0]  buffer[1]  ...  buffer[QUEUE_SIZE-1]  │  ← 消息缓冲
│ len[0]     len[1]     ...  len[QUEUE_SIZE-1]     │  ← 每条长度
│ head       tail       count                      │  ← 环形指针
│ bound_owner = &tcb                               │  ← 绑定线程
└──────────────────────────────────────────────────┘
```

### 5.2 信号量

两种用法：

**通知型**（初始计数为空）：ISR 通知线程"事办完了"

```mermaid
sequenceDiagram
    participant ISR
    participant S as 信号量<br/>计数为空
    participant T as 线程

    T->>S: sem_wait() → 计数为空，阻塞
    ISR->>S: sem_post() → 有等待者，唤醒线程
    T->>T: 恢复运行
```

**资源池型**（初始计数 = 可用资源个数）：保护一批同类资源

```mermaid
graph LR
    S["信号量<br/>计数 = N"] -->|"sem_wait()"| T1["线程A 拿到资源"]
    S -->|"sem_wait()"| T2["线程B 拿到资源"]
    S -->|"sem_wait()"| T3["线程C 拿到资源"]
    S -->|"计数耗尽"| T4["线程D 阻塞等待"]
    T1 -->|"sem_post()"| S2["释放，计数递增"]
    S2 -->|"唤醒"| T4
```

### 5.3 互斥锁

互斥锁解决的是**互斥访问**——同一时刻只有一个线程能进临界区。

#### 优先级继承

没有优先级继承时，会出现**优先级反转**：

```
时间 →
低优先级 L: ├─ 拿到锁 ─┤ ├─ 被抢占，迟迟不跑 ─┤ ├─ 恢复，释放锁 ─┤
中优先级 M:            ├─ 运行（抢占了 L！）─┤ ├─ 完成 ─┤
高优先级 H: ├─────── 等锁，一直被卡 ───────┤ ├─ 拿到锁 ─┤
```

高优先级 H 被中优先级 M 间接阻塞了！H 等 L 释放锁，但 M 抢占了 L——M 在中间"插队"。

**优先级继承**：H 等锁时，把 L 的优先级临时提升到 H 的级别：

```
时间 →
低优先级 L: ├─ 拿到锁 ─┤ ├─ 优先级提升到 H 级，跑完 ─┤ ├─ 释放锁，恢复原优先级 ─┤
中优先级 M:            ├──── 被压住，无法抢占 ────┤ ├─ 运行 ─┤
高优先级 H: ├────────── 等锁（有界） ──────────┤ ├─ 拿到锁 ─┤
```

M 无法抢占 L（L 临时升到 H 级），H 等待时间有界。

#### 嵌套获取

同一线程可以对同一把锁多次 `mutex_lock()`，内核计数，必须等计数归零才真正释放：

```c
te32r.mutex_lock(&lock);    // 嵌套计数递增
te32r.mutex_lock(&lock);    // 嵌套计数再递增（合法，同一线程）
te32r.mutex_unlock(&lock);  // 嵌套计数递减（未真正释放）
te32r.mutex_unlock(&lock);  // 嵌套计数归零（真正释放，唤醒等待者）
```

### 5.4 事件标志组

标志位整型，每位代表一个事件。线程可以等**所有指定位都置位**（AND）或**任一指定位置位**（OR）：

```mermaid
graph TB
    subgraph "事件标志组"
        B0["事件位 X：已置位 ✅"]
        B1["事件位 Y：未置位 ❌"]
        B2["事件位 Z：已置位 ✅"]
        B3["事件位 W：未置位 ❌"]
    end

    B0 --> WA["线程A 等 X AND Y<br/>Y 未置位 → 不满足，继续等"]
    B1 --> WA
    B0 --> WB["线程B 等 X OR Z<br/>X 已置位 → 满足！唤醒"]
    B2 --> WB
```

等待模式：

| 模式 | 含义 |
|------|------|
| `TE_32R_EVENT_AND` | 所有指定位都置位才唤醒 |
| `TE_32R_EVENT_OR` | 任一指定位置位就唤醒 |
| `TE_32R_EVENT_CLEAR` | 唤醒后自动清除匹配的位（可组合） |

### 5.5 线程通知

最轻量的通信——携带一个整数值，覆写语义：

```mermaid
sequenceDiagram
    participant S as 发送者
    participant T as 目标线程

    T->>T: notify_wait() 阻塞
    S->>T: notify(value) 唤醒
    T->>T: 收到 value

    Note over S,T: 如果连续发两次 notify<br/>后值覆盖前值（覆写语义）
```

**覆写 vs 队列**：队列是缓冲的（多条消息排队），通知是即时的（新值覆盖旧值）。通知零 RAM 开销（值存在 TCB 里），适合"只需要最新状态"的场景。

---

## 6. 定时器

### 6.1 定时器 vs delay

| | `delay(N)` | 定时器 period=N |
|--|-------------|------------------|
| 谁调用 | 线程自己 | 内核在 ISR 里调回调 |
| 阻塞？ | 是，线程睡着 | 否，回调在 ISR 上下文 |
| 用途 | "我要等 N 个 tick 再继续" | "每隔 N 个 tick 执行一次某操作" |
| 上下文 | 线程上下文 | **ISR 上下文** |

### 6.2 周期 vs 单次

```
时间 →
周期定时器:        ├─回调─┤       ├─回调─┤       ├─回调─┤
单次定时器:                        ├─回调─┤（此后不再触发）
```

- **周期定时器**：周期非零，到期后自动重装，永不停歇
- **单次定时器**：周期为零，到期后停止，需要手动 `timer_start()` 重启

### 6.3 回调在 ISR 上下文

这是初学者最容易犯错的地方：

```c
// ❌ 错误！回调里不能调阻塞 API
static void my_cb(void *arg) {
    te32r.delay(n);            // ISR 里不能 delay！
    te32r.queue_receive(...);  // ISR 里不能阻塞收消息！
}

// ✅ 正确！回调里只能调 ISR-safe API
static void my_cb(void *arg) {
    te32r.queue_send(target, &data, len);  // 发消息，不阻塞
    te32r.sem_post(&sem);                  // 释放信号量，不阻塞
    te32r.event_set(&evt, MASK);           // 设置事件，不阻塞
}
```

### 6.4 定时器链

所有活跃定时器按到期时刻升序串成单链，和延时链一样可以早退扫描：

```
定时器链（按 expire 升序）
  tmr_A (最早到期) → tmr_B (次早到期) → tmr_C (最晚到期)

扫描：最早那个到期？是 → 执行回调，重装 → 继续看下一个
      下一个没到期？否 → 早退
```

---

## 7. 栈：每个线程的私有内存

### 7.1 栈里装什么

每个线程有自己的栈。栈数组的低地址端是 `stack_base`，栈指针从高地址端向下生长：

```
低地址（stack_base）
  ┌──────────────┐
  │ 金丝区        │  ← 固定魔数填充，溢出检测用
  ├──────────────┤
  │ 水位漆        │  ← 固定魔数填充，运行时被覆盖说明用到了多深
  ├──────────────┤  ← SP（栈指针，往下长）
  │              │
  │  已用栈空间   │  ← 你的局部变量、函数调用帧都在这里
  │              │
  └──────────────┘
高地址（栈起始顶端）
```

### 7.2 最小栈由哪几段拼成

```
金丝区（GUARD_WORDS 字）  栈底金丝，溢出检测
硬件异常帧                Cortex-M3 自动压入（R0-R3、R12、xPSR、PC、LR）
callee-saved 帧           线程切换时压入（R4-R11，字数由 PORT_SW_FRAME_WORDS 决定）
运行余量                  函数调用、局部变量
─────────────────────────
合计 = 上面四段之和，由 te_32r_port_config.h 自动算出
```

**异常帧与 callee-saved 的位置关系**：异常入口时硬件先把异常帧压到线程栈上，
PendSV 随后在这片异常帧的下方再压 callee-saved 帧——被抢占的瞬间两帧同时存在，
所以最小栈里这两段都要计入，不能省掉任何一段。

线程正常运行期间，异常帧早已被硬件弹出，那片空间重新归运行栈使用，
局部变量可以覆盖它——这正是"运行余量"要单独预留的原因。

`te32r.create()` 的门槛就是 `TE_32R_THREAD_MIN_STACK_WORDS`，低于此直接返回 `ERR_PARAM`。

### 7.3 栈溢出检测：三层体系

```mermaid
flowchart TD
    P["PendSV 入口"] --> L1

    subgraph "L1：边界检查（最快）"
        L1["SP 越过安全下界了吗？"]
        L1 -->|是| F1["_stack_fault(tcb, L1 层)<br/>STMDB 还没执行<br/>栈一个字都没多写"]
    end

    L1 -->|否| SAVE["保存上下文<br/>BL te_32r_schedule"]

    SAVE --> L3

    subgraph "L3：ISR 栈金丝（保底）"
        L3["ISR 栈底金丝还在吗？"]
        L3 -->|不在| F3["_stack_fault(NULL, L3 层)<br/>ISR 栈溢出<br/>无法指认肇事者"]
    end

    L3 -->|在| PICK["选出 next 线程"]

    PICK --> L2

    subgraph "L2：线程栈金丝（最准）"
        L2["next 线程栈底金丝还在吗？"]
        L2 -->|不在| F2["_stack_fault(next, L2 层)<br/>知道是谁溢出了"]
    end

    L2 -->|在| OK["正常派发"]
```

| 层 | 时机 | 检测什么 | 优势 |
|----|------|---------|------|
| **L1** | STMDB 之前 | SP 是否越过安全下界 | 最快，压栈前就拦住 |
| **L2** | 派发前 | 目标线程栈底金丝 | 最准，能检测渐进溢出 |
| **L3** | 调度决策前 | ISR 栈底金丝 | 保底，ISR 栈溢出会破坏调度本身 |

### 7.4 水位法：栈用了多少

栈初始化时，金丝区上方全部刷上固定魔数（水位漆）。运行时，函数调用和局部变量覆盖这些值。扫描时从栈底向上找第一个不是魔数的字——那就是栈水位。

```c
uint16_t used = te32r.stack_used(my_tcb);  // 返回已用字数
```

### 7.5 事故处理

栈溢出时，内核进入事故流程，**永不返回**：

```
记录现场 → th_stack_fault = tcb, th_stack_fault_site = 层级（L1 / L2 / L3）
用户钩子 → te_32r_stack_fault_hook()（恰一次，中断还开着，可以 UART 输出）
关中断   → 冻结，没人能再改现场
死循环   → trap 语义，调试器一挂即知
```

---

## 8. 数据结构一览

### 8.1 TCB：线程的身份证

每个线程有一个 TCB（Thread Control Block），字段全部是定长标量或内嵌节点：

```
字段              类型            说明
────────────────────────────────────────────────────────────
entry             void(*)(void)   线程入口函数
stack             uint32_t*       栈基址
stack_words       uint16_t        栈大小（字）
prio              uint8_t         固有优先级（最低档留给主上下文）
state             uint8_t         当前状态（ThreadState_t）
sp                uint32_t        上下文指针（C 读写，汇编通过 psc 间接访问）
wake_tick         uint64_t        绝对唤醒时刻
slice_end         uint64_t        时间片到期时刻
wait_obj          void*           等待的对象（队列/信号量/互斥锁/事件）
queue             Queue_t*        绑定邮箱（NULL = 无邮箱）
state_node        list_node_t     状态链节点（就绪/延时）
event_node        list_node_t     事件链节点（信号量/互斥锁/事件等待）
boost_prio        uint8_t         生效优先级（继承后）
notify_pending    uint8_t         通知待取标志
wait_mode         uint8_t         事件等待模式
_pad3             uint8_t         对齐填充
held_head         Mutex_t*        持有互斥锁单链头
wait_flags        uint32_t        事件等待位模式
notify            uint32_t        通知值
────────────────────────────────────────────────────────────
```

**字段顺序不能改！** 内核有编译期断言（A0x 组）锁定 TCB 的大小，改了编译直接报错。新字段只能往尾部加。

### 8.2 双向链表：内核的血管

TCB 内嵌两个链表节点，让同一个 TCB 可以同时挂在两条链上：

```mermaid
graph TB
    subgraph "TCB"
        SN["state_node<br/>（就绪链 / 延时链）"]
        EN["event_node<br/>（信号量等待链 / 互斥锁等待链）"]
    end

    SN --> RL["就绪链 ready[某档优先级]"]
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

一个无符号整数，每一位对应一档优先级，位被置位表示该档有就绪线程，清零表示该档空闲：

```
置位 ──→ 该档有就绪线程
清零 ──→ 该档空闲

本轮运行的档位 = 就绪位图中最高的被置位位置
                 （借助前导零计数一次算出，耗时与线程数无关）
```

**位图和链表的一致性**是内核的核心不变量——挂入就绪链时置位，摘除时如果链空了就清位，所有操作在同一个临界区里。

### 8.4 文件依赖图

```mermaid
graph TB
    USER["用户代码<br/>#include TE_32R.h"] --> DEV_H["TE_32R.h<br/>API + 枚举 + 数据结构"]
    DEV_H --> CFG["te_32r_config.h<br/>用户配置中心"]
    DEV_H --> PORT_H["te_32r_port.h<br/>移植层接口 + 调度语义"]
    DEV_H --> LIST_H["te_32r_list.h<br/>双向链表"]
    PORT_H --> PLAT["te_32r_platform.h<br/>平台聚合头（只做 include 汇总）"]
    PORT_H --> PCFG["te_32r_port_config.h<br/>芯片头 + 两个压帧字数 + 推导出的能力位"]
    PLAT --> CFG
    PLAT --> PCFG
    PLAT --> PSC_H["te_32r_psc.h<br/>psc 布局与偏移"]
    PLAT --> ASRT["te_32r_assert.h<br/>编译期断言"]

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

| 参数 | 含义 | 约束 |
|------|------|------|
| `TE_32R_ISR_STACK_WORDS` | ISR 专用栈大小（字） | 不得小于移植层派生的 `TE_32R_ISR_STACK_MIN_WORDS` |
| `TE_32R_THREAD_PRIO_LEVELS` | 优先级档数 | 必须是二的幂次，且不超过位图能表示的档数 |
| `TE_32R_THREAD_TIME_SLICE` | 同级时间片量子（tick） | 置零表示禁用时间片 |
| `TASK_MSG_QUEUE_SIZE` | 每线程消息队列容量（条数） | 至少一条 |
| `TASK_MSG_DATA_SIZE` | 每条消息最大字节数 | 至少一字节 |
| `TE_32R_IDLE_HOOK` | 空闲钩子开关 | 开或关 |
| `TE_32R_TICK_HOOK` | 滴答钩子开关 | 开或关 |

具体取值请以 `te_32r_config.h` 里的注释为准——本文档不给出数值，避免与你的编译器、平台、裁剪档位脱节。

### 9.2 每线程 RAM 由什么组成

| 组件 | 大小来源 | 说明 |
|------|---------|------|
| TCB | 固定，由编译期断言锁定 | 不可调，字段数与架构无关 |
| 栈 | `stack_words × 每字字节数` | 用户定义，不得低于 `TE_32R_THREAD_MIN_STACK_WORDS` |
| 队列 | 由容量与单条消息长度决定 | 不需要消息可传 `NULL`，此项不占 RAM |

队列开销与"容量 + 单条消息长度"成正比——想省 RAM 就减小这两项，或者干脆不绑队列。

### 9.3 RAM 预算怎么看

不同芯片、不同裁剪档位、不同编译器下，内核实测占用都会不同，所以这里不给绝对值，只给判断方法：

- **先算线程主体**：TCB + 栈是每个线程的固定成本，线程越多，这一项线性增长
- **再算可选设施**：队列、信号量、互斥锁、事件组都是按需分配，不用就不占
- **最后看内核自身**：未启用的模块在编译期就被裁掉，不会进入链接结果
- **瓶颈通常在栈，不在线程数**：栈开得过大是最常见的浪费，用 `stack_used()` 水位法实测后再定

实测手段：编译后看链接映射文件里的 RAM 占用，运行时用水位法看每个线程真实峰值。

### 9.4 编译期断言锁

内核的编译期断言按组分布，改错配置编译直接报错，不会拖到运行期才暴露：

| 组 | 断言内容 |
|----|---------|
| A0x 组 | psc 布局与大小锁、TCB 大小锁 |
| A1x 组 | 移植配置合法性：两个压帧字数上界、不可同时为零、各自为 0 或至少 4 字、金丝区深度下限、栈检测层级范围、汇编镜像常量与 C 配置一致 |
| A2x 组 | 线程配置与裁剪一致性：优先级档数范围与二的幂、ISR 栈不低于派生下界、时间片上界、优先级继承依赖互斥锁、裁剪档位范围 |
| A3x 组 | 消息队列配置：队列容量范围、单条消息字节数范围 |

---

## 10. 从源码到硬件

### 10.1 每个文件管什么

| 文件 | 职责 | 你会改吗？ |
|------|------|-----------|
| `TE_32R.h` | API 声明 + 枚举 + 用户可见数据结构 | 不会 |
| `TE_32R.c` | 调度器实现（调度决策 + 所有 API） | 不会 |
| `te_32r_internal.h` | TCB 完整定义 + 内部宏 | 不会 |
| `te_32r_config.h` | **用户配置中心**（含裁剪档位选择） | **会！** 日常只改这个 |
| `te_32r_port_config.h` | **芯片头入口** + 移植配置（栈帧字数等） | 移植时改 |
| `te_32r_platform.h` | 平台聚合头：只做 include 汇总 | 不会 |
| `te_32r_psc.h` | psc 通信区布局与偏移锁 | 不会 |
| `te_32r_assert.h` | 编译期断言总入口 | 不会 |
| `te_32r_port.h` | 移植层接口 + 编译器抽象宏 + 临界区宏 | 不会 |
| `te_32r_port_cm3.c` | Cortex-M3 移植实现 | 移植到新架构时改 |
| `te_32r_port_cm3_keil.s` | 上下文保存/恢复/迁移汇编 | 移植到新架构时改 |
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
    I --> J["te32r.systick_init(hz)<br/>启动 SysTick"]
    J --> K["第一次 PendSV<br/>调度器选出最高优先级线程"]
    K --> L["线程从 entry() 开始执行！"]
```

### 10.3 临界区

内核用**三段式宏**实现临界区：

```c
TE_32R_CRITICAL_VAR;          // 声明保存位（每个作用域一次）
TE_32R_ENTER_CRITICAL();      // 读状态寄存器，关中断
// ... 临界区代码 ...
TE_32R_EXIT_CRITICAL();       // 恢复进入前的状态
```

**为什么拆成三段？**

- 声明与进入分开，避免同一作用域出现两次变量声明
- 进入/退出是独立语句，`if (x) TE_32R_ENTER_CRITICAL();` 这类单语句体不会踩空
- 不会引入 `switch` 里的跳转陷阱

**为什么不用嵌套计数式？**

保存/恢复式更简单，不需要 TCB 里存嵌套深度。嵌套临界区也安全——内层退出时看到的状态是"进入前已关中断"，不会误开。

### 10.4 PendSV 优先级最低

PendSV 优先级设为**最低**，保证所有中断都比切换重要：

```
最高优先级   SysTick（不能被任何中断抢占）
...           UART / ADC / SPI 等外设中断
最低优先级   PendSV（所有中断处理完才切换）
```

这样中断响应延迟 ≤ 当前中断处理时间，不受调度影响。

### 10.5 移植到别的芯片

需要改的文件：

| 改什么 | 改哪里 |
|--------|--------|
| 芯片头文件 | `te_32r_port_config.h` 里的芯片头 `#include` |
| `PORT_HW_FRAME_WORDS` / `PORT_SW_FRAME_WORDS` | `te_32r_port_config.h`（C 端）与汇编文件（两端必须一致） |
| 能力位与栈阈值 | 无需手改，由上面两个物理量自动推导 |
| CLZ 指令 | `te_32r_port_cm3.c` 的 `port_clz()`（没有 CLZ 指令的架构用软件实现） |
| 汇编文件 | 重写 `PendSV_Handler` 和 `te_32r_ctx_migrate`（不同架构不同指令） |
| 中断控制 | `port_critical_enter/exit`、`port_request_dispatch` |

**不需要改的**：`TE_32R.c`、`te_32r_list.c`、`te_32r_msgq.c`、`te_32r_stack_fault.c`——这些是纯 C 机制层，和硬件无关。

---

> **本文到此结束。** 如果你想知道每个 API 怎么调、参数什么意思，请看《TE_32R 使用手册》。如果你想知道怎么把内核搬到一块新芯片上，请看《TE_32R 移植指南》。