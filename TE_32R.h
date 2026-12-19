/**
 * @file TE_32R.h
 * @brief TE_32R RTOS 用户入口 / User-facing API header
 *
 * 纯抢占内核 + 同级时间片轮转 / Preemptive kernel + round-robin for same priority
 *
 * 三层模型 / Three-layer model:
 *   ISR   — SysTick 推进时间轴并请求调度 / advances tick and requests dispatch
 *   线程  — N 个抢占线程，优先级 1~(PRIO_LEVELS-1)，同级可时间片轮转
 *           / N preemptive threads, prio 1~(PRIO_LEVELS-1), same-prio round-robin
 *   主上下文 — 裸 main 循环，0 级，无 TCB / bare main loop, level 0, no TCB
 *
 * 切换机制 / Switch mechanism:
 *   PendSV 为唯一内核入口，上下文存取在汇编，调度决策在 C
 *   / PendSV is the sole kernel entry; asm does context save/restore, C does scheduling
 *
 * 就绪结构：循环单链 + 位图，O(1) 派发 / Ready structure: circular list + bitmap, O(1) dispatch
 *
 * 这是用户唯一的 #include 入口 / This is the only #include users need
 */
#ifndef __TE_32R_H__
#define __TE_32R_H__

#include "te_32r_config.h"
#include "te_32r_port.h"
#include "te_32r_list.h"
#include <stdint.h>

#ifndef NULL
#define NULL ((void *)0)
#endif

/* ======================================================================
 * 枚举类型 / Enum types
 * ====================================================================== */

/**
 * @brief 线程状态 / Thread state
 *
 * RUNNING / WAIT_QUEUE 时不在任何链上 / Not on any list when RUNNING or WAIT_QUEUE
 * WAIT_*_TIMEOUT 状态物理上挂在延时链，wait_obj 记录等待对象
 * / WAIT_*_TIMEOUT states are physically on the delayed list; wait_obj records the target
 * 两条唤醒路径（事件到达 / 超时）的赛跑由唤醒后重查统一裁决
 * / Two wake paths (event / timeout) are resolved by re-checking after wake
 */
typedef enum {
    TH_ST_DORMANT = 0,          /**< 未创建 / Not created (TCB must be zeroed) */
    TH_ST_READY,                /**< 在就绪链上 / On ready list */
    TH_ST_RUNNING,              /**< 正在占用 CPU / Running on CPU */
    TH_ST_DELAYED,              /**< 在延时链上 / On delayed list */
    TH_ST_WAIT_QUEUE,           /**< 阻塞等队列消息 / Blocked waiting for queue message */
    TH_ST_WAIT_QUEUE_TIMEOUT,   /**< 超时等队列 / Timed wait for queue (on delayed list) */
    TH_ST_WAIT_SEM,             /**< 等信号量 / Waiting for semaphore */
    TH_ST_WAIT_SEM_TIMEOUT,     /**< 超时等信号量 / Timed wait for semaphore */
    TH_ST_WAIT_MUTEX,           /**< 等互斥锁 / Waiting for mutex */
    TH_ST_WAIT_MUTEX_TIMEOUT,   /**< 超时等互斥锁 / Timed wait for mutex */
    TH_ST_WAIT_EVENT,           /**< 等事件标志组 / Waiting for event flags */
    TH_ST_WAIT_EVENT_TIMEOUT,   /**< 超时等事件标志组 / Timed wait for event flags */
    TH_ST_WAIT_NOTIFY,          /**< 等线程通知 / Waiting for thread notification */
    TH_ST_WAIT_NOTIFY_TIMEOUT   /**< 超时等线程通知 / Timed wait for notification */
} ThreadState_t;

/**
 * @brief 返回值 / Return status codes (errors are negative)
 */
typedef enum {
    OK = 1,
    ERR_PARAM = -1,                     /**< 参数错误 / Invalid parameter */
    ERR_MULTIPLE_REGISTRATION = -2,     /**< 重复注册 / Already registered */
    ERR_FULL = -3,                      /**< 队列满 / Queue full */
    ERR_EMPTY = -4,                     /**< 队列空 / Queue empty */
    ERR_OVERFLOW = -5,                  /**< 消息过长 / Message too long */
    ERR_NO_QUEUE = -6,                  /**< 未绑定队列 / No queue bound */
    ERR_QUEUE_BOUND = -7,               /**< 队列绑定冲突 / Queue binding conflict */
    ERR_CONTEXT = -8,                   /**< 调用上下文非法 / Illegal calling context */
    ERR_TIMEOUT = -9,                   /**< 超时 / Timeout expired */
    ERR_NOT_OWNER = -10                 /**< 非持有者释放 / Not the mutex owner */
} TE_32R_state_t;

/* ======================================================================
 * 数据结构 / Data structures
 * ====================================================================== */

/**
 * @brief 线程 TCB（不透明句柄）/ Thread TCB (opaque handle)
 *
 * 用户通过 TE_32R_THREAD_DEF 宏定义实例 / Users define instances via TE_32R_THREAD_DEF
 * 内部定义在 te_32r_internal.h / Internal definition in te_32r_internal.h
 */
typedef struct __te_32r_thread TE_32R_Thread_t;
typedef struct __te_32r_mutex  TE_32R_Mutex_t;
typedef struct __te_32r_queue  TE_32R_Queue_t;
typedef struct __te_32r_sem    TE_32R_Sem_t;
typedef struct __te_32r_event  TE_32R_Event_t;
typedef struct __te_32r_timer  TE_32R_Timer_t;

/**
 * @brief TCB 大小（字数）/ TCB size in words
 *
 * 供 TE_32R_THREAD_DEF 宏用，与 te_32r_internal.h 中 struct 大小同步
 * / For TE_32R_THREAD_DEF macro; synced with struct in te_32r_internal.h
 * 内部有静态断言锁定 / Locked by static assert
 */
#define TE_32R_THREAD_WORDS 20u

/**
 * @brief 定义线程 TCB 实例 / Define a thread TCB instance
 *
 * C 前向声明无法定义对象，此宏分配正确大小的存储
 * / C forward decl can't define objects; this macro allocates correct storage
 *
 * @param name  TCB 实例名 / TCB instance name
 *
 * 用法 / Usage:
 *   TE_32R_THREAD_DEF(worker);
 *   te32r.create(worker, &cfg);
 */
#define TE_32R_THREAD_DEF(name) \
    uint32_t name##_buf[TE_32R_THREAD_WORDS]; \
    TE_32R_Thread_t *name = (TE_32R_Thread_t *)name##_buf

/**
 * @brief 消息队列 / Message queue
 *
 * 用户按需定义实例，必须清零 / User-defined instance, must be zeroed
 * 一队一主：一个队列只能绑定一个线程 / One queue per thread binding
 */
#if TE_32R_USE_MSGQ
struct __te_32r_queue {
    uint8_t buffer[TASK_MSG_QUEUE_SIZE][TASK_MSG_DATA_SIZE];
    uint8_t len[TASK_MSG_QUEUE_SIZE];
    uint8_t head;
    uint8_t tail;
    uint8_t count;
    void *bound_owner;   /**< 已绑定的线程 / Bound thread */
};
#endif /* TE_32R_USE_MSGQ */

/**
 * @brief 计数信号量 / Counting semaphore
 *
 * 用户按需定义实例，须先调 te32r.sem_init 初始化
 * / User-defined instance; call te32r.sem_init first
 *
 * count: 当前可用信号数 / Current available count
 * wait:  等待链，按 prio 降序 / Wait list, descending by prio
 */
#if TE_32R_USE_SEM
struct __te_32r_sem {
    uint16_t count;                  /**< 当前计数值 / Current count */
    uint16_t _pad;                   /**< 对齐填充 / Alignment padding */
    te_32r_list_t wait;              /**< 等待链 / Wait list (descending prio) */
};
#endif /* TE_32R_USE_SEM */

/**
 * @brief 互斥锁（带优先级继承）/ Mutex with priority inheritance
 *
 * 用户按需定义实例，须先调 te32r.mutex_init 初始化
 * / User-defined instance; call te32r.mutex_init first
 *
 * 优先级继承：高优先级等待者阻塞时，持有者 boost_prio 临时提升
 * / Priority inheritance: owner's boost_prio is raised when a higher-prio waiter blocks
 */
#if TE_32R_USE_MUTEX
struct __te_32r_mutex {
    TE_32R_Thread_t *owner;          /**< 当前持有者；NULL = 未锁定 / Current owner; NULL = unlocked */
    uint8_t          owner_orig_prio;/**< 持有者获取锁时的生效优先级 / Owner's boost_prio at lock time */
    uint8_t          nest_count;     /**< 嵌套获取计数 / Nesting count */
    te_32r_list_t    wait;           /**< 等待链 / Wait list (descending prio) */
    struct __te_32r_mutex *next_held;/**< 持有者单链 / Held-mutex chain for same owner */
};
#endif /* TE_32R_USE_MUTEX */

/**
 * @brief 事件标志组 / Event flag group
 *
 * 用户按需定义实例，须先调 te32r.event_init 初始化
 * / User-defined instance; call te32r.event_init first
 *
 * flags: 32 位标志位 / 32-bit flag bits
 * wait:  等待链，按 prio 降序 / Wait list, descending by prio
 */
#if TE_32R_USE_EVENT
struct __te_32r_event {
    uint32_t flags;                  /**< 当前标志位 / Current flags */
    te_32r_list_t wait;              /**< 等待链 / Wait list (descending prio) */
};

/** @name 事件标志组等待模式 / Event wait modes */
/** @{ */
#define TE_32R_EVENT_AND       0x01u   /**< 所有指定位都置 1 才唤醒 / All bits must be set */
#define TE_32R_EVENT_OR        0x02u   /**< 任一指定位置 1 就唤醒 / Any bit set */
#define TE_32R_EVENT_CLEAR     0x04u   /**< 唤醒后自动清除匹配的位 / Auto-clear matching bits on wake */
/** @} */
#endif /* TE_32R_USE_EVENT */

/**
 * @brief 软件定时器 / Software timer
 *
 * 用户按需定义实例，须先调 te32r.timer_init 初始化
 * / User-defined instance; call te32r.timer_init first
 *
 * 回调在 ISR 上下文执行，必须 ISR-safe / Callback runs in ISR context, must be ISR-safe
 * period=0 为单次，period>0 为周期 / period=0: one-shot; period>0: periodic
 */
#if TE_32R_USE_TIMER
struct __te_32r_timer {
    void (*callback)(void *arg);     /**< 回调函数（ISR 上下文）/ Callback (ISR context) */
    void *arg;                       /**< 回调参数 / Callback argument */
    uint32_t period;                 /**< 周期（tick）；0 = 单次 / Period in ticks; 0 = one-shot */
    uint64_t expire;                 /**< 到期时刻 / Expiration tick */
    uint8_t active;                  /**< 活跃标志 / Active flag */
    TE_32R_Timer_t *next;            /**< 定时器单链 / Timer list (ascending expire) */
};
#endif /* TE_32R_USE_TIMER */

/**
 * @brief 线程配置结构体 / Thread configuration
 *
 * 用户填写，调 te32r.create() 传入 / Filled by user, passed to te32r.create()
 */
typedef struct {
    void (*entry)(void);              /**< 线程入口 / Thread entry function */
    uint32_t *stack;                  /**< 栈基址 / Stack base address */
    uint16_t stack_words;             /**< 栈大小（字）/ Stack size in words */
    uint8_t prio;                     /**< 优先级 1~PRIO_LEVELS-1 / Priority */
#if TE_32R_USE_MSGQ
    TE_32R_Queue_t *queue;            /**< 绑定邮箱；NULL = 无 / Bound queue; NULL = none */
#endif
} TE_32R_Config_t;

/**
 * @brief 调度器 API 结构体（只读，放在 ROM 里）/ Scheduler API (const, in ROM)
 *
 * 上下文规则 / Context rules:
 *   create / queue_send / sem_post / event_set / notify — 任何上下文（含 ISR）
 *   delay / delay_until / yield / queue_receive / sem_wait / mutex_lock / event_wait / notify_wait — 仅线程
 */
typedef struct {
    /* ---- 系统 / System ---- */
    void (*start)(void);
    void (*tick)(void);
    uint64_t (*tick_get)(void);
    uint64_t (*next_wake)(void);
    void (*systick_init)(uint32_t hz);

    /* ---- 线程 / Thread ---- */

    /**
     * @brief 创建线程 / Create thread
     * @param t    TCB 实例 / TCB instance
     * @param cfg  用户配置 / User configuration
     * @return OK / ERR_PARAM / ERR_MULTIPLE_REGISTRATION / ERR_QUEUE_BOUND
     * @note 任何上下文可调（含 ISR）/ Callable from any context including ISR
     * @warning 线程入口必须是死循环，禁止 return。
     *          若 return，内核先关中断、记录 trap_hit、调用
     *          te_32r_thread_return_hook()，随后停机。
     *          注意：此处次序为"关中断优先"，与栈溢出事故
     *          （记录→钩子→关中断）刻意相反——本路径运行于线程模式，
     *          不先关中断会被更高优先级线程抢占，导致停机失败。
     *          / Thread entry must never return. On return, the kernel disables
     *          interrupts first, records trap_hit, calls
     *          te_32r_thread_return_hook(), then halts.
     *          Note: the order here is "IRQ off first", deliberately opposite
     *          to the stack fault path (record→hook→IRQ off), because this
     *          path runs in thread mode and would otherwise be preempted.
     */
    TE_32R_state_t (*create)(TE_32R_Thread_t *t, const TE_32R_Config_t *cfg);

    /**
     * @brief 线程延时阻塞 / Thread delay
     * @param ticks  延时 tick 数；0 为安全无操作 / Delay ticks; 0 is safe no-op
     * @return OK / ERR_CONTEXT
     * @note 仅线程上下文 / Thread context only
     */
    TE_32R_state_t (*delay)(uint32_t ticks);

    /**
     * @brief 绝对相位延时 / Delay until absolute tick
     * @param abs_tick  绝对唤醒时刻 / Absolute wake tick
     * @return OK / ERR_CONTEXT
     * @note 仅线程上下文；abs_tick 已过则直接返回 / Thread context only; returns immediately if abs_tick is past
     */
    TE_32R_state_t (*delay_until)(uint64_t abs_tick);

    /**
     * @brief 让出 CPU，排到同级就绪链尾 / Yield CPU, re-queue at tail of same-prio list
     * @return OK / ERR_CONTEXT
     * @note 仅线程上下文 / Thread context only
     */
    TE_32R_state_t (*yield)(void);

    /**
     * @brief 取当前线程 TCB / Get current thread TCB
     * @return 当前线程 TCB；主上下文返回 NULL / Current thread; NULL if main context
     */
    TE_32R_Thread_t *(*self)(void);

    /**
     * @brief 栈水位（DEADBEEF 扫描法）/ Stack watermark (DEADBEEF scan)
     * @param t  线程 TCB / Thread TCB
     * @return 已用字数；DORMANT 返回 0 / Used words; 0 if DORMANT
     */
    uint16_t (*stack_used)(TE_32R_Thread_t *t);

    /**
     * @brief 已创建线程总数 / Total created thread count
     * @return 线程数 / Thread count
     */
    uint8_t (*count)(void);

#if TE_32R_USE_MSGQ
    /**
     * @brief 发消息到目标线程的绑定队列 / Send message to target's bound queue
     * @param target  目标线程 / Target thread
     * @param data    消息数据 / Message data
     * @param len     消息长度 / Message length
     * @return OK / ERR_PARAM / ERR_OVERFLOW / ERR_FULL / ERR_NO_QUEUE / ERR_MULTIPLE_REGISTRATION
     * @note 任何上下文可调（含 ISR），不阻塞 / Any context including ISR; non-blocking
     */
    TE_32R_state_t (*queue_send)(TE_32R_Thread_t *target,
                                 const void *data, uint16_t len);

    /**
     * @brief 从本线程绑定队列收消息（阻塞式）/ Receive from bound queue (blocking)
     * @param data  接收缓冲区 / Receive buffer
     * @param len   输出实际长度 / Output actual length
     * @return OK / ERR_CONTEXT / ERR_PARAM / ERR_NO_QUEUE
     * @note 仅线程上下文；空则阻塞 / Thread context only; blocks if empty
     */
    TE_32R_state_t (*queue_receive)(void *data, uint16_t *len);

    /**
     * @brief 带超时收消息 / Receive from bound queue with timeout
     * @param data   接收缓冲区 / Receive buffer
     * @param len    输出实际长度 / Output actual length
     * @param ticks  超时 tick 数；0 = 无限等待 / Timeout ticks; 0 = wait forever
     * @return OK / ERR_TIMEOUT / ERR_CONTEXT / ERR_PARAM / ERR_NO_QUEUE
     * @note 仅线程上下文 / Thread context only
     */
    TE_32R_state_t (*queue_receive_to)(void *data, uint16_t *len,
                                       uint32_t ticks);
#endif /* TE_32R_USE_MSGQ */

    /* ---- 信号量 / Semaphore ---- */
#if TE_32R_USE_SEM

    /**
     * @brief 初始化信号量 / Initialize semaphore
     * @param sem            信号量实例 / Semaphore instance
     * @param initial_count  初始计数值 / Initial count
     */
    void (*sem_init)(TE_32R_Sem_t *sem, uint16_t initial_count);

    /**
     * @brief 等信号量 / Wait for semaphore
     * @param sem  信号量实例 / Semaphore instance
     * @return OK / ERR_CONTEXT / ERR_PARAM
     * @note 仅线程上下文；count>0 减 1 继续，否则阻塞 / Thread context only
     */
    TE_32R_state_t (*sem_wait)(TE_32R_Sem_t *sem);

    /**
     * @brief 带超时等信号量 / Wait for semaphore with timeout
     * @param sem    信号量实例 / Semaphore instance
     * @param ticks  超时 tick 数；0 = 无限等待 / Timeout ticks; 0 = wait forever
     * @return OK / ERR_TIMEOUT / ERR_CONTEXT / ERR_PARAM
     * @note 仅线程上下文 / Thread context only
     */
    TE_32R_state_t (*sem_wait_to)(TE_32R_Sem_t *sem, uint32_t ticks);

    /**
     * @brief 释放信号量 / Post semaphore
     * @param sem  信号量实例 / Semaphore instance
     * @return OK / ERR_PARAM
     * @note 任何上下文可调（含 ISR）/ Any context including ISR
     */
    TE_32R_state_t (*sem_post)(TE_32R_Sem_t *sem);
#endif /* TE_32R_USE_SEM */

    /* ---- 互斥锁 / Mutex ---- */
#if TE_32R_USE_MUTEX

    /**
     * @brief 初始化互斥锁 / Initialize mutex
     * @param mutex  互斥锁实例 / Mutex instance
     */
    void (*mutex_init)(TE_32R_Mutex_t *mutex);

    /**
     * @brief 获取互斥锁（阻塞式）/ Lock mutex (blocking)
     * @param mutex  互斥锁实例 / Mutex instance
     * @return OK / ERR_CONTEXT / ERR_PARAM
     * @note 仅线程上下文；支持嵌套获取；被他人持有时触发优先级继承
     *       / Thread context only; nesting supported; priority inheritance when contested
     */
    TE_32R_state_t (*mutex_lock)(TE_32R_Mutex_t *mutex);

    /**
     * @brief 带超时获取互斥锁 / Lock mutex with timeout
     * @param mutex  互斥锁实例 / Mutex instance
     * @param ticks  超时 tick 数；0 = 无限等待 / Timeout ticks; 0 = wait forever
     * @return OK / ERR_TIMEOUT / ERR_CONTEXT / ERR_PARAM
     * @note 仅线程上下文 / Thread context only
     */
    TE_32R_state_t (*mutex_lock_to)(TE_32R_Mutex_t *mutex, uint32_t ticks);

    /**
     * @brief 释放互斥锁 / Unlock mutex
     * @param mutex  互斥锁实例 / Mutex instance
     * @return OK / ERR_NOT_OWNER / ERR_CONTEXT / ERR_PARAM
     * @note 仅持有者线程可调 / Only the owning thread may call
     */
    TE_32R_state_t (*mutex_unlock)(TE_32R_Mutex_t *mutex);
#endif /* TE_32R_USE_MUTEX */

    /* ---- 事件标志组 / Event flags ---- */
#if TE_32R_USE_EVENT

    /**
     * @brief 初始化事件标志组 / Initialize event flag group
     * @param evt  事件标志组实例 / Event flag group instance
     */
    void (*event_init)(TE_32R_Event_t *evt);

    /**
     * @brief 设置事件标志位 / Set event flag bits
     * @param evt   事件标志组实例 / Event flag group instance
     * @param bits  要设置的位 / Bits to set
     * @return 设置前的 flags / Previous flags
     * @note 任何上下文可调（含 ISR）/ Any context including ISR
     */
    uint32_t (*event_set)(TE_32R_Event_t *evt, uint32_t bits);

    /**
     * @brief 等待事件标志（阻塞式）/ Wait for event flags (blocking)
     * @param evt   事件标志组实例 / Event flag group instance
     * @param bits  等待的位模式 / Bit pattern to wait for
     * @param mode  TE_32R_EVENT_AND / TE_32R_EVENT_OR，可组合 TE_32R_EVENT_CLEAR
     * @return OK / ERR_CONTEXT / ERR_PARAM
     * @note 仅线程上下文 / Thread context only
     */
    TE_32R_state_t (*event_wait)(TE_32R_Event_t *evt, uint32_t bits, uint8_t mode);

    /**
     * @brief 带超时等待事件标志 / Wait for event flags with timeout
     * @param evt   事件标志组实例 / Event flag group instance
     * @param bits  等待的位模式 / Bit pattern to wait for
     * @param mode  等待模式 / Wait mode
     * @param ticks 超时 tick 数；0 = 无限等待 / Timeout ticks; 0 = wait forever
     * @return OK / ERR_TIMEOUT / ERR_CONTEXT / ERR_PARAM
     * @note 仅线程上下文 / Thread context only
     */
    TE_32R_state_t (*event_wait_to)(TE_32R_Event_t *evt, uint32_t bits,
                                    uint8_t mode, uint32_t ticks);

    /**
     * @brief 清除事件标志位 / Clear event flag bits
     * @param evt   事件标志组实例 / Event flag group instance
     * @param bits  要清除的位 / Bits to clear
     * @return 清除前的 flags / Previous flags
     * @note 任何上下文可调 / Any context
     */
    uint32_t (*event_clear)(TE_32R_Event_t *evt, uint32_t bits);
#endif /* TE_32R_USE_EVENT */

    /* ---- 软件定时器 / Software timer ---- */
#if TE_32R_USE_TIMER

    /**
     * @brief 初始化软件定时器 / Initialize software timer
     * @param timer    定时器实例 / Timer instance
     * @param callback 回调函数（ISR 上下文，必须 ISR-safe）/ Callback (ISR context, must be ISR-safe)
     * @param arg      回调参数 / Callback argument
     * @param period   周期（tick）；0 = 单次 / Period in ticks; 0 = one-shot
     */
    void (*timer_init)(TE_32R_Timer_t *timer, void (*callback)(void *arg),
                       void *arg, uint32_t period);

    /**
     * @brief 启动/重启定时器 / Start/restart timer
     * @param timer  定时器实例 / Timer instance
     * @return OK / ERR_PARAM
     * @note 任何上下文可调（含 ISR）/ Any context including ISR
     */
    TE_32R_state_t (*timer_start)(TE_32R_Timer_t *timer);

    /**
     * @brief 停止定时器 / Stop timer
     * @param timer  定时器实例 / Timer instance
     * @return OK / ERR_PARAM
     * @note 任何上下文可调（含 ISR）/ Any context including ISR
     */
    TE_32R_state_t (*timer_stop)(TE_32R_Timer_t *timer);

    /**
     * @brief 重置定时器（等价 stop + start）/ Reset timer (equivalent to stop + start)
     * @param timer  定时器实例 / Timer instance
     * @return OK / ERR_PARAM
     */
    TE_32R_state_t (*timer_reset)(TE_32R_Timer_t *timer);
#endif /* TE_32R_USE_TIMER */

    /* ---- 线程通知 / Thread notification ---- */
#if TE_32R_USE_NOTIFY

    /**
     * @brief 向目标线程发送通知 / Send notification to target thread
     * @param target  目标线程 / Target thread
     * @param value   通知值（覆写语义）/ Notification value (overwrite semantics)
     * @return OK / ERR_PARAM
     * @note 任何上下文可调（含 ISR）/ Any context including ISR
     */
    TE_32R_state_t (*notify)(TE_32R_Thread_t *target, uint32_t value);

    /**
     * @brief 等待线程通知（阻塞式）/ Wait for thread notification (blocking)
     * @param value  输出通知值 / Output notification value
     * @return OK / ERR_CONTEXT / ERR_PARAM
     * @note 仅线程上下文 / Thread context only
     */
    TE_32R_state_t (*notify_wait)(uint32_t *value);

    /**
     * @brief 带超时等待线程通知 / Wait for thread notification with timeout
     * @param value  输出通知值 / Output notification value
     * @param ticks  超时 tick 数；0 = 无限等待 / Timeout ticks; 0 = wait forever
     * @return OK / ERR_TIMEOUT / ERR_CONTEXT / ERR_PARAM
     * @note 仅线程上下文 / Thread context only
     */
    TE_32R_state_t (*notify_wait_to)(uint32_t *value, uint32_t ticks);
#endif /* TE_32R_USE_NOTIFY */
} TE_32R_API_t;

/* ======================================================================
 * 外部声明 / External declarations
 * ====================================================================== */
extern const TE_32R_API_t te32r;
void TE_32R_Init(void);

/* ======================================================================
 * 栈溢出事故诊断 / Stack overflow fault diagnostics
 * ======================================================================
 *
 * te_32r_stack_fault_hook() 由用户提供（覆盖 weak 默认空实现）
 * / User provides te_32r_stack_fault_hook() (overrides weak default)
 *
 * 钩子约束 / Hook constraints:
 *   禁自行改变中断状态 / Do not alter interrupt state
 *   禁调用内核 API / Do not call kernel APIs
 *   禁不返回 / Must return (dead-loop is entered after hook returns)
 *   许：读 th_stack_fault / th_stack_fault_site 做诊断输出
 *   / May read th_stack_fault / th_stack_fault_site for diagnostic output
 *
 * 金丝深度 = TE_32R_GUARD_WORDS，编译期常数 / Canary depth = TE_32R_GUARD_WORDS, compile-time constant
 * ====================================================================== */

/** @brief 肇事线程 TCB；NULL = ISR 栈溢出（无法指认线程）/ Faulting thread TCB; NULL if ISR stack overflow */
extern void * volatile th_stack_fault;

/** @brief 事故检测点：1=L1 边界检查 2=L2 金丝 3=L3 ISR 栈金丝
 *  Fault detection site: 1=L1 bound check 2=L2 canary 3=L3 ISR stack canary */
extern uint32_t volatile th_stack_fault_site;

/** @brief 栈溢出事故用户钩子（weak 默认空实现）/ Stack overflow fault user hook (weak default is empty) */
extern void te_32r_stack_fault_hook(void);

/** @brief 线程体非法返回钩子（weak 默认空实现）
 *  Thread-return hook (weak default empty)
 *  @note 调用时中断已关闭、系统随即停机；钩子内须用轮询方式输出，
 *        禁止改变中断状态、禁止调用内核 API，且必须返回。
 *        / Called with IRQs already disabled right before halt; use polling
 *        output inside. Do not touch interrupt state, do not call kernel APIs,
 *        and always return. */
extern void te_32r_thread_return_hook(void);

#endif /* __TE_32R_H__ */
