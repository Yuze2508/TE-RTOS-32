/**
 * @file te_32r_config.h
 * @brief 用户配置中心 / User configuration center
 *
 * 用户唯一需要编辑的文件 / The only file users need to edit
 * 机制层和 port 层的宏不放这里 / Mechanism/port macros do not belong here
 */
#ifndef __TE_32R_CONFIG_H__
#define __TE_32R_CONFIG_H__

/* ======================================================================
 * 功能裁剪 / Feature culling
 * ======================================================================
 *
 * 先选档位，再按需覆盖单项 / Pick a profile, then override items individually
 * 关掉的模块：函数不编译、API 表成员不存在、调用即编译报错
 * / Disabled modules: not compiled, absent from the API table, calls fail at compile time
 */
#define TE_32R_PROFILE_MIN    1u   /**< 线程 + 延时 + 信号量 / Thread + delay + sem */
#define TE_32R_PROFILE_STD    2u   /**< + 队列 + 互斥 + 通知 / + queue + mutex + notify */
#define TE_32R_PROFILE_FULL   3u   /**< 全开（默认）/ All features (default) */

#ifndef TE_32R_PROFILE
#define TE_32R_PROFILE TE_32R_PROFILE_FULL
#endif

/* 未单独定义时按档位派生 / Derived from the profile unless overridden below */
#ifndef TE_32R_USE_MSGQ
#if TE_32R_PROFILE >= TE_32R_PROFILE_STD
#define TE_32R_USE_MSGQ 1u
#else
#define TE_32R_USE_MSGQ 0u
#endif
#endif

#ifndef TE_32R_USE_SEM
#define TE_32R_USE_SEM 1u
#endif

#ifndef TE_32R_USE_MUTEX
#if TE_32R_PROFILE >= TE_32R_PROFILE_STD
#define TE_32R_USE_MUTEX 1u
#else
#define TE_32R_USE_MUTEX 0u
#endif
#endif

/** @brief 优先级继承（依赖 USE_MUTEX）/ Priority inheritance (requires USE_MUTEX)
 *  @note 默认跟随互斥锁开关；单独置 1 而 USE_MUTEX=0 会触发编译期断言
 *        / Defaults to the mutex switch; forcing 1 while USE_MUTEX=0 trips an assert */
#ifndef TE_32R_USE_MUTEX_PI
#if TE_32R_USE_MUTEX
#define TE_32R_USE_MUTEX_PI 1u
#else
#define TE_32R_USE_MUTEX_PI 0u
#endif
#endif

#ifndef TE_32R_USE_NOTIFY
#if TE_32R_PROFILE >= TE_32R_PROFILE_STD
#define TE_32R_USE_NOTIFY 1u
#else
#define TE_32R_USE_NOTIFY 0u
#endif
#endif

#ifndef TE_32R_USE_EVENT
#if TE_32R_PROFILE >= TE_32R_PROFILE_FULL
#define TE_32R_USE_EVENT 1u
#else
#define TE_32R_USE_EVENT 0u
#endif
#endif

#ifndef TE_32R_USE_TIMER
#if TE_32R_PROFILE >= TE_32R_PROFILE_FULL
#define TE_32R_USE_TIMER 1u
#else
#define TE_32R_USE_TIMER 0u
#endif
#endif

/** @brief 栈水位法（DEADBEEF 底漆）/ Stack watermark (DEADBEEF fill)
 *  @note 关闭后 stack_used() 恒返回 0 / When off, stack_used() always returns 0 */
#ifndef TE_32R_USE_STACK_WATER
#define TE_32R_USE_STACK_WATER 1u
#endif

/**
 * @brief 栈溢出检测层级 / Stack overflow detection level
 *
 * 1 = L1 汇编边界检查 / asm bound check
 * 2 = + L2 线程栈金丝 / + thread stack canary
 * 3 = + L3 ISR 栈金丝 / + ISR stack canary (default)
 */
#ifndef TE_32R_GUARD_LEVEL
#define TE_32R_GUARD_LEVEL 3u
#endif

/* ======================================================================
 * 移植层配置 / Port configuration
 * ====================================================================== */

/**
 * @brief 中断专用栈大小（32 位字）/ ISR stack size in 32-bit words
 *
 * ISR 和 PendSV 里的调度决策都跑在这块栈上
 * / ISR and PendSV scheduling decisions run on this stack
 *
 * @note 这是可覆盖的移植量，不是纯应用参数：下界由移植配置派生为
 *       TE_32R_ISR_STACK_MIN_WORDS（金丝 + 两帧 + 调度余量），A21 校验不得低于它
 *       / This is an overridable port quantity, not a pure application knob: the floor
 *         is derived in the port config as TE_32R_ISR_STACK_MIN_WORDS
 *         (guard + both frames + dispatch margin), and A21 rejects anything below it
 *       在此之上按最坏中断嵌套深度加大 / Raise it above the floor per worst-case nesting
 *       仅在提供独立中断栈的后端有意义，单栈后端不声明此数组
 *       / Meaningful only on backends with a dedicated ISR stack; single-stack
 *         backends do not declare this array
 */
#ifndef TE_32R_ISR_STACK_WORDS
#define TE_32R_ISR_STACK_WORDS 128u
#endif

/* ======================================================================
 * 线程层配置 / Thread configuration
 * ====================================================================== */

/**
 * @brief 优先级级数 / Number of priority levels
 *
 * 0 级为主上下文，用户线程优先级范围：1~(本值-1)
 * / Level 0 is main context; user thread prio range: 1~(value-1)
 * 合法范围 2~32，且必须为 2 的幂 / Valid range 2~32, must be power of 2
 *
 * @note 8 级就绪链占 64 B；16 级占 128 B / 8 levels cost 64 B of ready lists; 16 cost 128 B
 */
#define TE_32R_THREAD_PRIO_LEVELS 8u

/**
 * @brief 同级时间片量子（tick 数）/ Same-priority time slice quantum in ticks
 *
 * 0 = 禁用时间片（同级 FIFO 语义）/ 0 = disable (same-prio FIFO)
 * 编译期常数，不能运行时改 / Compile-time constant, not runtime-changeable
 */
#define TE_32R_THREAD_TIME_SLICE 2u

/* ======================================================================
 * 消息队列配置 / Message queue configuration
 * ====================================================================== */

/** @brief 每个线程的消息队列容量（条数）/ Message queue capacity (entries) per thread */
#define TASK_MSG_QUEUE_SIZE 4

/** @brief 每条消息的最大字节数 / Maximum bytes per message */
#define TASK_MSG_DATA_SIZE 32

/* ======================================================================
 * 钩子配置 / Hook configuration
 * ====================================================================== */

/**
 * @brief 空闲钩子开关 / Idle hook enable
 *
 * 0 = 关闭（零开销）/ 0 = off (zero overhead)
 * 1 = 启用，用户需定义 void te_32r_on_idle(void) / 1 = on, user provides te_32r_on_idle
 *
 * 调用时机：无就绪线程、回到主上下文时（临界区外）
 * / Called when no ready threads, returning to main context (outside critical section)
 */
#define TE_32R_IDLE_HOOK 0u

/**
 * @brief 滴答钩子开关 / Tick hook enable
 *
 * 0 = 关闭（零开销）/ 0 = off (zero overhead)
 * 1 = 启用，用户需定义 void te_32r_on_tick(void) / 1 = on, user provides te_32r_on_tick
 *
 * 调用时机：SysTick ISR 中 tick++ 之后（ISR 上下文）
 * / Called after tick++ in SysTick ISR (ISR context)
 * @note 只能调 ISR-safe API / Only ISR-safe APIs allowed
 */
#define TE_32R_TICK_HOOK 0u

#endif /* __TE_32R_CONFIG_H__ */
