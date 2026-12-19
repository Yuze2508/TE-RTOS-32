/**
 * @file TE_32R.c
 * @brief 调度器实现 / Scheduler implementation
 *
 * 纯抢占内核 + 同级时间片轮转 / Preemptive kernel + round-robin for same priority
 *
 * 分层 / Layered design:
 *   SysTick — 推进时间轴并请求调度 / advances tick and requests dispatch
 *   PendSV  — 汇编存取上下文，C 决策（te_32r_schedule）/ asm context, C decision
 *   主上下文 — 裸 main 循环，0 级 / bare main, level 0
 *
 * 就绪结构：循环单链 + 位图，O(1) 派发 / Ready: circular list + bitmap, O(1) dispatch
 */
#include "te_32r_internal.h"

#if TE_32R_IDLE_HOOK
extern void te_32r_on_idle(void);
#endif
#if TE_32R_TICK_HOOK
extern void te_32r_on_tick(void);
#endif

#if TE_32R_USE_TIMER
static void _timer_tick(void);
#endif

/* ============================================================================
 * 私有数据 / Private data
 * ==========================================================================*/

/** @brief 调度器私有数据 / Scheduler private data */
static struct {
    volatile uint64_t tick;       /**< 时间轴 / Tick counter (SysTick writes) */
    uint8_t started;              /**< 启动闸 / Started gate */
} te_32r_data = {0};

/** @brief 线程层私有数据 / Thread layer private data
 *
 * 状态与容器对应 / State-to-container mapping:
 *   READY              → ready[prio] (state_node)
 *   DELAYED            → delayed (state_node, ascending wake_tick)
 *   RUNNING            → 不在任何链上 / Not on any list
 *   WAIT_QUEUE         → 不在任何链上 / Not on any list
 *   WAIT_QUEUE_TIMEOUT → delayed (state_node)
 *   WAIT_SEM           → sem.wait (event_node, descending prio)
 *   WAIT_SEM_TIMEOUT   → delayed (state_node) + sem.wait (event_node)
 *   WAIT_MUTEX         → mutex.wait (event_node, descending prio)
 *   WAIT_MUTEX_TIMEOUT → delayed (state_node) + mutex.wait (event_node)
 */
static struct {
    te_32r_list_t ready[TE_32R_THREAD_PRIO_LEVELS]; /**< 就绪链 / Ready lists */
    uint32_t      ready_map;                         /**< 位图 / Bitmap */
    te_32r_list_t delayed;                           /**< 延时链 / Delayed list */
    uint8_t count;               /**< 已创建线程数 / Created thread count */
    volatile uint8_t trap_hit;   /**< 线程体非法返回次数 / Thread body illegal return count */
} th;

/** @brief 上下文切换通信区 / Context switch communication area (asm IMPORT, do not rename) */
struct te_32r_psc te_32r_psc = { NULL, NULL, 0u, 0u, 0u };

/* ============================================================================
 * 线程层核心 / Thread layer core
 * ==========================================================================*/

/** @brief 线程体非法返回兜底：关中断 → 记录 → 钩子 → 停机
 *  Thread body illegal return trap: disable IRQ → record → hook → halt */
static void _thread_trap(void)
{
    port_critical_disable();              /* 先关中断：此后不可能被任何线程抢占 / Disable IRQ first: no preemption */
    th.trap_hit++;
    te_32r_thread_return_hook();
    for (;;) { }
}

/** @brief 线程体非法返回用户钩子（weak 默认空实现）
 *  Thread-return user hook (weak default is empty) */
PORT_WEAK void te_32r_thread_return_hook(void) { }

/**
 * @brief 线程挂入优先级就绪链尾 / Enqueue thread to tail of priority ready list
 * @param t  线程 / Thread
 * @note 调用者必须已持有临界区 / Caller must hold critical section
 */
static void _th_ready_enqueue(TE_32R_Thread_t *t)
{
    uint8_t p = t->boost_prio;
    te_32r_list_insert_tail(&th.ready[p], &t->state_node);
    th.ready_map |= 1u << p;
}

/**
 * @brief 从指定优先级就绪链头取出线程 / Dequeue thread from head of priority ready list
 * @param p  优先级 / Priority
 * @return 线程 TCB；链空返回 NULL / Thread TCB; NULL if empty
 * @note 调用者必须已持有临界区 / Caller must hold critical section
*       链空时清位图 / Clears bitmap bit when list becomes empty
 */
static TE_32R_Thread_t *_th_ready_dequeue(uint8_t p)
{
    te_32r_list_node_t *node = te_32r_list_remove_head(&th.ready[p]);
    if (node == NULL) return NULL;
    if (th.ready[p].head == NULL) {
        th.ready_map &= ~(1u << p);
    }
    return node->owner;
}

/**
 * @brief 从信号量等待链摘除指定线程 / Remove thread from semaphore wait list
 * @param sem  信号量 / Semaphore
 * @param t    线程 / Thread
 * @note 调用者必须已持有临界区 / Caller must hold critical section
 */
#if TE_32R_USE_SEM
static void _sem_wait_remove(TE_32R_Sem_t *sem, TE_32R_Thread_t *t)
{
    te_32r_list_remove(&sem->wait, &t->event_node);
}
#endif /* TE_32R_USE_SEM */

#if TE_32R_USE_MUTEX
static void _mutex_recalc_boost(TE_32R_Thread_t *t);
#endif

/**
 * @brief 延时链扫描：到期线程搬到就绪链 / Delayed list scan: move expired threads to ready
 *
 * 延时链按 wake_tick 升序排列，遇到第一个未到期节点即可早退
 * / Delayed list is ascending by wake_tick; early exit on first unexpired node
 *
 * WAIT_*_TIMEOUT 线程到期时，同时从对应的等待链摘除
 * / WAIT_*_TIMEOUT threads are also removed from their respective wait lists
 */
static void _delayed_wake(void)
{
    TE_32R_CRITICAL_VAR;
    TE_32R_ENTER_CRITICAL();
    {
        te_32r_list_node_t *node = th.delayed.head;
        while (node != NULL) {
            TE_32R_Thread_t *t = node->owner;
            if (TICK_TIMEOUT(te_32r_data.tick, t->wake_tick)) {
                te_32r_list_node_t *next_node = node->next;
                te_32r_list_remove(&th.delayed, node);
#if TE_32R_USE_SEM
                if (t->state == TH_ST_WAIT_SEM_TIMEOUT) {
                    _sem_wait_remove((TE_32R_Sem_t *)t->wait_obj, t);
                }
#endif
#if TE_32R_USE_MUTEX
                if (t->state == TH_ST_WAIT_MUTEX_TIMEOUT) {
                    TE_32R_Mutex_t *mutex = (TE_32R_Mutex_t *)t->wait_obj;
                    te_32r_list_remove(&mutex->wait, &t->event_node);
                    if (mutex->owner != NULL) {
                        _mutex_recalc_boost(mutex->owner);
                    }
                }
#endif
#if TE_32R_USE_EVENT
                if (t->state == TH_ST_WAIT_EVENT_TIMEOUT) {
                    TE_32R_Event_t *evt = (TE_32R_Event_t *)t->wait_obj;
                    te_32r_list_remove(&evt->wait, &t->event_node);
                }
#endif
                t->wait_obj = NULL;
                t->state = TH_ST_READY;
                _th_ready_enqueue(t);
                node = next_node;
            } else {
                break;
            }
        }
    }
    TE_32R_EXIT_CRITICAL();
}

/**
 * @brief 从延时链摘除指定线程 / Remove thread from delayed list
 * @param t  线程 / Thread
 * @note 调用者必须已持有临界区 / Caller must hold critical section
 */
static void _delayed_remove(TE_32R_Thread_t *t)
{
    te_32r_list_remove(&th.delayed, &t->state_node);
}

/**
 * @brief 取最高优先级就绪线程的链头（窥视，不摘除）/ Peek at highest-prio ready thread (no removal)
 * @return 线程 TCB；无就绪线程返回 NULL / Thread TCB; NULL if no ready threads
 * @note 调用者必须已持有临界区 / Caller must hold critical section
 */
static TE_32R_Thread_t *_th_ready_front(void)
{
    if (th.ready_map != 0u) {
        uint8_t p = 31u - port_clz(th.ready_map);
        return th.ready[p].head->owner;
    }
    return NULL;
}

/**
 * @brief 调度决策 / Schedule decision
 *
 * PendSV handler 调用，结果写 psc.target_sp，汇编从 psc 读
 * / Called by PendSV; result in psc.target_sp, asm reads it
 *
 * 流程 / Flow:
 *   1. 搬 saved_sp 到 prev->sp 或 main_sp / Move saved_sp to prev->sp or main_sp
 *   2. _delayed_wake() 扫延时链 / Scan delayed list
 *   3. L3 ISR 栈金丝校验 / L3 ISR stack canary check
 *   4. 决策：prev RUNNING → 比较候选优先级，同级判断时间片
 *      / Decision: prev RUNNING → compare candidate prio, same-prio checks time slice
 *      prev 非RUNNING → 直接摘候选上 CPU / prev not RUNNING → dispatch candidate
 *   5. L2 线程栈金丝校验 / L2 thread stack canary check
 *   6. 写 psc.target_sp / Write psc.target_sp
 *
 * @note SLICE=0 时时间片代码被编译剔除，恢复同级 FIFO 语义
 *       / SLICE=0 compiles out time-slice code, restoring same-prio FIFO
 */
void te_32r_schedule(void)
{
    TE_32R_Thread_t *prev = (TE_32R_Thread_t *)th_current;
    TE_32R_Thread_t *next;

    if (prev != NULL) {
        prev->sp = te_32r_psc.saved_sp;
    } else {
        te_32r_psc.main_sp = te_32r_psc.saved_sp;
    }

    _delayed_wake();

#if TE_32R_GUARD_LEVEL >= 3u
    /* L3：ISR 栈金丝校验 / L3: ISR stack canary check (outside critical section) */
    if (!te_32r_check_isr_guard()) {
        _stack_fault(NULL, 3u);
    }
#endif

    TE_32R_CRITICAL_VAR;
    TE_32R_ENTER_CRITICAL();
    if ((prev != NULL) && (prev->state == TH_ST_RUNNING)) {
        next = _th_ready_front();
        if ((next == NULL) || (next->boost_prio < prev->boost_prio)) {
            te_32r_psc.target_sp = prev->sp;  /* 空切换 / No switch */
            TE_32R_EXIT_CRITICAL();
            return;
        }
        if (next->boost_prio == prev->boost_prio) {
#if TE_32R_THREAD_TIME_SLICE != 0
            if (!TICK_TIMEOUT(te_32r_data.tick, prev->slice_end))
#endif
            {
                te_32r_psc.target_sp = prev->sp;  /* 同级量子未到期 / Same-prio slice not expired */
                TE_32R_EXIT_CRITICAL();
                return;
            }
            /* 量子到期：轮转 / Slice expired: round-robin */
        }
        /* 轮转与真抢占：降级入链尾 + 摘候选 / Rotate or preempt: requeue prev + dispatch candidate */
        prev->state = TH_ST_READY;
        _th_ready_enqueue(prev);
    } else {
        next = _th_ready_front();
    }
    if (next != NULL) {
#if TE_32R_GUARD_LEVEL >= 2u
        /* L2：线程栈金丝校验 / L2: thread stack canary check (inside critical section) */
        if (!te_32r_check_thread_guard(next)) {
            TE_32R_EXIT_CRITICAL();
            _stack_fault((void *)next, 2u);
        }
#endif
        next = _th_ready_dequeue(next->boost_prio);
        next->state = TH_ST_RUNNING;
#if TE_32R_THREAD_TIME_SLICE != 0
        next->slice_end = te_32r_data.tick + TE_32R_THREAD_TIME_SLICE;
#endif
        th_current = (void *)next;
        te_32r_psc.target_sp = next->sp;
        te_32r_psc.stack_base = next->stack;
        TE_32R_EXIT_CRITICAL();
        return;
    }
    th_current = NULL;                        /* 主上下文 / Main context */
    te_32r_psc.target_sp = te_32r_psc.main_sp;
    te_32r_psc.stack_base = NULL;
    TE_32R_EXIT_CRITICAL();
#if TE_32R_IDLE_HOOK
    te_32r_on_idle();
#endif
}

/* ============================================================================
 * 调度器核心 / Scheduler core
 * ==========================================================================*/

/** @brief 推进时间轴 + 请求调度 / Advance tick + request dispatch */
static void _tick(void)
{
    if (!te_32r_data.started) return;
    te_32r_data.tick++;
#if TE_32R_USE_TIMER
    _timer_tick();
#endif
#if TE_32R_TICK_HOOK
    te_32r_on_tick();
#endif
    port_request_dispatch();
}

/**
 * @brief 读取当前 tick / Read current tick
 * @return 当前 tick 值 / Current tick value
 * @note 64 位 tick 在 32 位 CM3 上非原子读，需临界区保护
 *       / 64-bit tick is non-atomic on 32-bit CM3; critical section required
 */
static uint64_t _tick_get(void)
{
    uint64_t val;
    TE_32R_CRITICAL_VAR;
    TE_32R_ENTER_CRITICAL();
    val = te_32r_data.tick;
    TE_32R_EXIT_CRITICAL();
    return val;
}

/**
 * @brief 最近一次定时唤醒的绝对 tick / Nearest scheduled wake tick
 * @return 延时链头的 wake_tick；链空返回 UINT64_MAX / Head wake_tick; UINT64_MAX if empty
 * @note 用于 tickless idle / Used for tickless idle
 */
static uint64_t _next_wake(void)
{
    uint64_t val;
    TE_32R_CRITICAL_VAR;
    TE_32R_ENTER_CRITICAL();
    if (th.delayed.head != NULL) {
        val = th.delayed.head->owner->wake_tick;
    } else {
        val = UINT64_MAX;
    }
    TE_32R_EXIT_CRITICAL();
    return val;
}

/* ============================================================================
 * 线程 API / Thread API
 * ==========================================================================*/

/**
 * @brief 创建线程 / Create thread
 * @param t    TCB 实例 / TCB instance
 * @param cfg  用户配置 / User configuration
 * @return OK / ERR_PARAM / ERR_MULTIPLE_REGISTRATION / ERR_QUEUE_BOUND
 *
 * 校验配置 → 写入 TCB → 刷栈底漆 → 绑队列 → 构造初始栈帧 → 挂就绪链
 * / Validate → write TCB → paint stack → bind queue → init frame → enqueue ready
 *
 * @note 启动前注册不 pend；启动后注册立即 pend
 *       / Before start: no pend; after start: immediate pend
 */
static TE_32R_state_t _create(TE_32R_Thread_t *t, const TE_32R_Config_t *cfg)
{
    if (t == NULL || cfg == NULL) return ERR_PARAM;
    if (cfg->entry == NULL || cfg->stack == NULL) {
        return ERR_PARAM;
    }
    if (t->state != TH_ST_DORMANT) return ERR_MULTIPLE_REGISTRATION;
    if (cfg->prio == 0u || cfg->prio >= TE_32R_THREAD_PRIO_LEVELS) {
        return ERR_PARAM;
    }
    if (cfg->stack_words < TE_32R_THREAD_MIN_STACK_WORDS) return ERR_PARAM;

#if (TE_32R_GUARD_LEVEL >= 2u) || (TE_32R_USE_STACK_WATER)
    te_32r_paint_guard(cfg->stack, cfg->stack_words);
#endif

    TE_32R_CRITICAL_VAR;
    TE_32R_ENTER_CRITICAL();
    if (t->state != TH_ST_DORMANT) {
        TE_32R_EXIT_CRITICAL();
        return ERR_MULTIPLE_REGISTRATION;
    }
#if TE_32R_USE_MSGQ
    if (cfg->queue != NULL) {
        if (cfg->queue->bound_owner != NULL && cfg->queue->bound_owner != (void *)t) {
            TE_32R_EXIT_CRITICAL();
            return ERR_QUEUE_BOUND;
        }
    }
#endif
    t->entry       = cfg->entry;
    t->stack       = cfg->stack;
    t->stack_words = cfg->stack_words;
    t->prio        = cfg->prio;
#if TE_32R_USE_MSGQ
    t->queue       = cfg->queue;
#else
    t->queue       = NULL;
#endif
    t->wake_tick   = 0u;
    t->wait_obj   = NULL;
    t->slice_end   = 0u;
    te_32r_list_node_init(&t->state_node, t);
    te_32r_list_node_init(&t->event_node, t);
    t->boost_prio  = cfg->prio;
    t->notify_pending = 0u;
    t->wait_mode   = 0u;
    t->held_head   = NULL;
    t->wait_flags  = 0u;
    t->notify      = 0u;
#if TE_32R_USE_MSGQ
    if (cfg->queue != NULL) {
        te_32r_msgq_reset(t->queue);
        t->queue->bound_owner = (void *)t;
    }
#endif
    t->sp = port_thread_stack_init(t->entry, _thread_trap, t->stack, t->stack_words);
    t->state = TH_ST_READY;
    _th_ready_enqueue(t);
    th.count++;
    TE_32R_EXIT_CRITICAL();

    if (te_32r_data.started) {
        port_request_dispatch();
    }
    return OK;
}

/**
 * @brief 线程延时阻塞 / Thread delay
 * @param ticks  延时 tick 数；0 为安全无操作 / Delay ticks; 0 is safe no-op
 * @return OK / ERR_CONTEXT
 * @note 仅线程上下文 / Thread context only
 */
static TE_32R_state_t _delay(uint32_t ticks)
{
    TE_32R_Thread_t *t = (TE_32R_Thread_t *)th_current;
    if (t == NULL) return ERR_CONTEXT;
    if (ticks == 0u) return OK;

    TE_32R_CRITICAL_VAR;
    TE_32R_ENTER_CRITICAL();
    t->wake_tick = te_32r_data.tick + ticks;
    t->state = TH_ST_DELAYED;
    te_32r_list_insert_by_wake(&th.delayed, &t->state_node);
    TE_32R_EXIT_CRITICAL();

    port_request_dispatch();
    return OK;
}

/**
 * @brief 绝对相位延时 / Delay until absolute tick
 * @param abs_tick  绝对唤醒时刻 / Absolute wake tick
 * @return OK / ERR_CONTEXT
 * @note 仅线程上下文；abs_tick 已过则直接返回 / Thread context only; returns immediately if past
 */
static TE_32R_state_t _delay_until(uint64_t abs_tick)
{
    TE_32R_Thread_t *t = (TE_32R_Thread_t *)th_current;
    if (t == NULL) return ERR_CONTEXT;

    {
        uint64_t now;
        TE_32R_CRITICAL_VAR;
        TE_32R_ENTER_CRITICAL();
        now = te_32r_data.tick;
        TE_32R_EXIT_CRITICAL();
        if (now >= abs_tick) return OK;
    }

    TE_32R_CRITICAL_VAR;
    TE_32R_ENTER_CRITICAL();
    t->wake_tick = abs_tick;
    t->state = TH_ST_DELAYED;
    te_32r_list_insert_by_wake(&th.delayed, &t->state_node);
    TE_32R_EXIT_CRITICAL();

    port_request_dispatch();
    return OK;
}

/**
 * @brief 让出 CPU，排到同级就绪链尾 / Yield CPU, re-queue at tail of same-prio list
 * @return OK / ERR_CONTEXT
 * @note 仅线程上下文 / Thread context only
 */
static TE_32R_state_t _yield(void)
{
    TE_32R_Thread_t *t = (TE_32R_Thread_t *)th_current;
    if (t == NULL) return ERR_CONTEXT;

    TE_32R_CRITICAL_VAR;
    TE_32R_ENTER_CRITICAL();
    t->state = TH_ST_READY;
    _th_ready_enqueue(t);
    TE_32R_EXIT_CRITICAL();

    port_request_dispatch();
    return OK;
}

/** @brief 当前线程 TCB；主上下文返回 NULL / Current thread TCB; NULL if main context */
static TE_32R_Thread_t *_self(void)
{
    return (TE_32R_Thread_t *)th_current;
}

/**
 * @brief 栈水位（DEADBEEF 扫描法）/ Stack watermark (DEADBEEF scan)
 * @param t  线程 TCB / Thread TCB
 * @return 已用字数；DORMANT 返回 0 / Used words; 0 if DORMANT
 */
static uint16_t _stack_used(TE_32R_Thread_t *t)
{
#if TE_32R_USE_STACK_WATER
    uint16_t i = TE_32R_GUARD_WORDS;
    if (t == NULL || t->state == TH_ST_DORMANT) return 0u;
    while (i < t->stack_words && t->stack[i] == TE_32R_WATER_MAGIC) {
        i++;
    }
    return (uint16_t)(t->stack_words - i);
#else
    (void)t;
    return 0u;
#endif
}

/** @brief 已创建线程总数 / Total created thread count */
static uint8_t _count(void)
{
    return th.count;
}

#if TE_32R_USE_MSGQ
/**
 * @brief 发消息到目标线程的绑定队列 / Send message to target's bound queue
 * @param target  目标线程 / Target thread
 * @param data    消息数据 / Message data
 * @param len     消息长度 / Message length
 * @return OK / ERR_PARAM / ERR_OVERFLOW / ERR_FULL / ERR_NO_QUEUE / ERR_MULTIPLE_REGISTRATION
 * @note 任何上下文可调（含 ISR），不阻塞 / Any context including ISR; non-blocking
 *
 * 唤醒链路：入队成功且目标处于等待态 → 搬入就绪链 → pend 调度
 * / Wake path: enqueue success + target waiting → move to ready → pend
 * 一队一主保证最多一个等待者 / One-queue-per-thread ensures at most one waiter
 */
static TE_32R_state_t _queue_send(TE_32R_Thread_t *target,
                                   const void *data, uint16_t len)
{
    TE_32R_state_t ret;
    uint8_t result;
    uint8_t need_pend = 0u;

    if (target == NULL || data == NULL || len == 0u) return ERR_PARAM;
    if (len > TASK_MSG_DATA_SIZE) return ERR_OVERFLOW;

    TE_32R_CRITICAL_VAR;
    TE_32R_ENTER_CRITICAL();
    if (target->state == TH_ST_DORMANT) {
        ret = ERR_MULTIPLE_REGISTRATION;
    } else if (target->queue == NULL) {
        ret = ERR_NO_QUEUE;
    } else {
        result = te_32r_msgq_enqueue(target->queue, data, len);
        if (result != 0u) {
            ret = OK;
            if (target->state == TH_ST_WAIT_QUEUE) {
                target->wait_obj = NULL;
                target->state = TH_ST_READY;
                _th_ready_enqueue(target);
                need_pend = 1u;
            } else if (target->state == TH_ST_WAIT_QUEUE_TIMEOUT) {
                /* 消息先于超时到达：摘延时链再入就绪链 / Message before timeout: remove from delayed, enqueue ready */
                _delayed_remove(target);
                target->wait_obj = NULL;
                target->state = TH_ST_READY;
                _th_ready_enqueue(target);
                need_pend = 1u;
            }
        } else {
            ret = ERR_FULL;
        }
    }
    TE_32R_EXIT_CRITICAL();

    if (need_pend != 0u) {
        port_request_dispatch();
    }
    return ret;
}

/**
 * @brief 从本线程绑定队列收消息（阻塞式）/ Receive from bound queue (blocking)
 * @param data  接收缓冲区 / Receive buffer
 * @param len   输出实际长度 / Output actual length
 * @return OK / ERR_CONTEXT / ERR_PARAM / ERR_NO_QUEUE
 * @note 仅线程上下文；空则阻塞 / Thread context only; blocks if empty
 *
 * 阻塞-唤醒-重试循环 / Block-wake-retry loop:
 *   查队列 → 有消息则出队返回；空则阻塞等待 → 唤醒后重试
 *   / Check queue → dequeue if available; block if empty → retry on wake
 */
static TE_32R_state_t _queue_receive(void *data, uint16_t *len)
{
    TE_32R_Thread_t *t = (TE_32R_Thread_t *)th_current;
    uint8_t result;
    if (t == NULL) return ERR_CONTEXT;
    if (data == NULL || len == NULL) return ERR_PARAM;
    if (t->queue == NULL) return ERR_NO_QUEUE;

    for (;;) {
        TE_32R_CRITICAL_VAR;
        TE_32R_ENTER_CRITICAL();
        result = te_32r_msgq_dequeue(t->queue, data, len);
        if (result != 0u) {
            TE_32R_EXIT_CRITICAL();
            return OK;
        }
        t->wait_obj = t->queue;
        t->state = TH_ST_WAIT_QUEUE;
        TE_32R_EXIT_CRITICAL();

        port_request_dispatch();
    }
}

/**
 * @brief 带超时收消息 / Receive from bound queue with timeout
 * @param data   接收缓冲区 / Receive buffer
 * @param len    输出实际长度 / Output actual length
 * @param ticks  超时 tick 数；0 = 无限等待 / Timeout ticks; 0 = wait forever
 * @return OK / ERR_TIMEOUT / ERR_CONTEXT / ERR_PARAM / ERR_NO_QUEUE
 * @note 仅线程上下文 / Thread context only
 *
 * 消息与超时两条唤醒路径的赛跑，由唤醒后重新查队列统一裁决
 * / Message vs timeout race resolved by re-checking queue after wake
 * 出队成功 = 消息赢；出队失败 = 超时赢
 * / Dequeue success = message wins; dequeue failure = timeout wins
 */
static TE_32R_state_t _queue_receive_to(void *data, uint16_t *len,
                                         uint32_t ticks)
{
    TE_32R_Thread_t *t = (TE_32R_Thread_t *)th_current;
    uint8_t result;
    if (t == NULL) return ERR_CONTEXT;
    if (data == NULL || len == NULL) return ERR_PARAM;
    if (t->queue == NULL) return ERR_NO_QUEUE;

    for (;;) {
        {
            TE_32R_CRITICAL_VAR;
            TE_32R_ENTER_CRITICAL();
            result = te_32r_msgq_dequeue(t->queue, data, len);
            if (result != 0u) {
                TE_32R_EXIT_CRITICAL();
                return OK;
            }
            if (ticks == 0u) {
                t->wait_obj = t->queue;
                t->state = TH_ST_WAIT_QUEUE;
            } else {
                t->wake_tick = te_32r_data.tick + ticks;
                t->wait_obj = t->queue;
                t->state = TH_ST_WAIT_QUEUE_TIMEOUT;
                te_32r_list_insert_by_wake(&th.delayed, &t->state_node);
            }
            TE_32R_EXIT_CRITICAL();
        }

        port_request_dispatch();

        {
            TE_32R_CRITICAL_VAR;
            TE_32R_ENTER_CRITICAL();
            result = te_32r_msgq_dequeue(t->queue, data, len);
            TE_32R_EXIT_CRITICAL();
        }
        if (result != 0u) {
            return OK;
        }
        if (ticks != 0u) {
            return ERR_TIMEOUT;
        }
    }
}

#endif /* TE_32R_USE_MSGQ */

#if TE_32R_USE_SEM
/* ============================================================================
 * 信号量 API / Semaphore API
 * ==========================================================================*/

/**
 * @brief 从信号量等待链唤醒最高优先级线程 / Wake highest-prio waiter from semaphore wait list
 * @param sem  信号量 / Semaphore
 * @note 调用者必须已持有临界区 / Caller must hold critical section
 */
static void _sem_post_wake(TE_32R_Sem_t *sem)
{
    te_32r_list_node_t *node = te_32r_list_peek(&sem->wait);
    if (node != NULL) {
        TE_32R_Thread_t *best = node->owner;
        te_32r_list_remove(&sem->wait, node);

        if (best->state == TH_ST_WAIT_SEM_TIMEOUT) {
            _delayed_remove(best);
        }
        best->wait_obj = NULL;
        best->state = TH_ST_READY;
        _th_ready_enqueue(best);
    }
}

/** @brief 初始化信号量 / Initialize semaphore */
void te_32r_sem_init(TE_32R_Sem_t *sem, uint16_t initial_count)
{
    sem->count = initial_count;
    sem->_pad = 0u;
    te_32r_list_init(&sem->wait);
}

/**
 * @brief 等信号量 / Wait for semaphore
 * @param sem  信号量 / Semaphore
 * @return OK / ERR_CONTEXT / ERR_PARAM
 * @note 仅线程上下文；阻塞-唤醒-重试循环 / Thread context only; block-wake-retry loop
 */
static TE_32R_state_t _sem_wait(TE_32R_Sem_t *sem)
{
    TE_32R_Thread_t *t = (TE_32R_Thread_t *)th_current;
    if (t == NULL) return ERR_CONTEXT;
    if (sem == NULL) return ERR_PARAM;

    for (;;) {
        TE_32R_CRITICAL_VAR;
        TE_32R_ENTER_CRITICAL();
        if (sem->count > 0u) {
            sem->count--;
            TE_32R_EXIT_CRITICAL();
            return OK;
        }
        t->wait_obj = sem;
        t->state = TH_ST_WAIT_SEM;
        te_32r_list_insert_by_prio(&sem->wait, &t->event_node);
        TE_32R_EXIT_CRITICAL();

        port_request_dispatch();
    }
}

/**
 * @brief 带超时等信号量 / Wait for semaphore with timeout
 * @param sem    信号量 / Semaphore
 * @param ticks  超时 tick 数；0 = 无限等待 / Timeout ticks; 0 = wait forever
 * @return OK / ERR_TIMEOUT / ERR_CONTEXT / ERR_PARAM
 * @note 仅线程上下文 / Thread context only
 */
static TE_32R_state_t _sem_wait_to(TE_32R_Sem_t *sem, uint32_t ticks)
{
    TE_32R_Thread_t *t = (TE_32R_Thread_t *)th_current;
    if (t == NULL) return ERR_CONTEXT;
    if (sem == NULL) return ERR_PARAM;

    for (;;) {
        {
            TE_32R_CRITICAL_VAR;
            TE_32R_ENTER_CRITICAL();
            if (sem->count > 0u) {
                sem->count--;
                TE_32R_EXIT_CRITICAL();
                return OK;
            }
            if (ticks == 0u) {
                t->wait_obj = sem;
                t->state = TH_ST_WAIT_SEM;
                te_32r_list_insert_by_prio(&sem->wait, &t->event_node);
            } else {
                t->wake_tick = te_32r_data.tick + ticks;
                t->wait_obj = sem;
                t->state = TH_ST_WAIT_SEM_TIMEOUT;
                te_32r_list_insert_by_prio(&sem->wait, &t->event_node);
                te_32r_list_insert_by_wake(&th.delayed, &t->state_node);
            }
            TE_32R_EXIT_CRITICAL();
        }

        port_request_dispatch();

        {
            TE_32R_CRITICAL_VAR;
            TE_32R_ENTER_CRITICAL();
            if (sem->count > 0u) {
                sem->count--;
                TE_32R_EXIT_CRITICAL();
                return OK;
            }
            TE_32R_EXIT_CRITICAL();
        }
        if (ticks != 0u) {
            return ERR_TIMEOUT;
        }
    }
}

/**
 * @brief 释放信号量 / Post semaphore
 * @param sem  信号量 / Semaphore
 * @return OK / ERR_PARAM
 * @note 任何上下文可调（含 ISR）/ Any context including ISR
 *
 * token 先落账 count++，再唤醒等待者（标准计数信号量语义）
 * / Token is first credited to count, then waiter is woken (standard counting semaphore)
 */
static TE_32R_state_t _sem_post(TE_32R_Sem_t *sem)
{
    uint8_t need_pend = 0u;

    if (sem == NULL) return ERR_PARAM;

    TE_32R_CRITICAL_VAR;
    TE_32R_ENTER_CRITICAL();
    if (sem->count < 0xFFFFu)
    {
        sem->count++;
    }
    if (sem->wait.head != NULL)
    {
        _sem_post_wake(sem);
        need_pend = 1u;
    }
    TE_32R_EXIT_CRITICAL();

    if (need_pend != 0u)
    {
        port_request_dispatch();
    }
    return OK;
}

#endif /* TE_32R_USE_SEM */

#if TE_32R_USE_MUTEX
/* ============================================================================
 * 互斥锁 API / Mutex API
 * ==========================================================================*/

/**
 * @brief 重算线程的生效优先级 / Recalculate thread's effective priority
 * @param t  线程 / Thread
 *
 * boost_prio = max(prio, 所有持有互斥锁的等待链头优先级)
 * / boost_prio = max(prio, highest waiter prio across all held mutexes)
 * @note 调用者必须已持有临界区 / Caller must hold critical section
 */
static void _mutex_recalc_boost(TE_32R_Thread_t *t)
{
    uint8_t new_boost = t->prio;
    TE_32R_Mutex_t *m = t->held_head;

    while (m != NULL) {
        if (m->wait.head != NULL) {
            uint8_t waiter_prio = m->wait.head->owner->prio;
            if (waiter_prio > new_boost) {
                new_boost = waiter_prio;
            }
        }
        m = m->next_held;
    }

    if (new_boost == t->boost_prio) return;

    if (t->state == TH_ST_READY) {
        uint8_t old_boost = t->boost_prio;
        te_32r_list_remove(&th.ready[old_boost], &t->state_node);
        if (th.ready[old_boost].head == NULL) {
            th.ready_map &= ~(1u << old_boost);
        }
        t->boost_prio = new_boost;
        te_32r_list_insert_tail(&th.ready[new_boost], &t->state_node);
        th.ready_map |= 1u << new_boost;
    } else {
        t->boost_prio = new_boost;
    }
}

/**
 * @brief 优先级继承：提升持有者 / Priority inheritance: boost owner
 * @param mutex   互斥锁 / Mutex
 * @param waiter  等待者 / Waiter
 * @note 调用者必须已持有临界区 / Caller must hold critical section
 */
static void _mutex_boost_inherit(TE_32R_Mutex_t *mutex, TE_32R_Thread_t *waiter)
{
    TE_32R_Thread_t *owner = mutex->owner;
    if (owner == NULL) return;
    if (waiter->prio <= owner->boost_prio) return;

    if (owner->state == TH_ST_READY) {
        uint8_t old_boost = owner->boost_prio;
        te_32r_list_remove(&th.ready[old_boost], &owner->state_node);
        if (th.ready[old_boost].head == NULL) {
            th.ready_map &= ~(1u << old_boost);
        }
        owner->boost_prio = waiter->prio;
        te_32r_list_insert_tail(&th.ready[waiter->prio], &owner->state_node);
        th.ready_map |= 1u << waiter->prio;
    } else {
        owner->boost_prio = waiter->prio;
    }
}

/** @brief 初始化互斥锁 / Initialize mutex */
void te_32r_mutex_init(TE_32R_Mutex_t *mutex)
{
    mutex->owner = NULL;
    mutex->owner_orig_prio = 0u;
    mutex->nest_count = 0u;
    te_32r_list_init(&mutex->wait);
    mutex->next_held = NULL;
}

/**
 * @brief 获取互斥锁（阻塞式）/ Lock mutex (blocking)
 * @param mutex  互斥锁 / Mutex
 * @return OK / ERR_CONTEXT / ERR_PARAM
 * @note 仅线程上下文；支持嵌套；被他人持有时触发优先级继承
 *       / Thread context only; nesting; priority inheritance when contested
 */
static TE_32R_state_t _mutex_lock(TE_32R_Mutex_t *mutex)
{
    TE_32R_Thread_t *t = (TE_32R_Thread_t *)th_current;
    if (t == NULL) return ERR_CONTEXT;
    if (mutex == NULL) return ERR_PARAM;

    for (;;) {
        TE_32R_CRITICAL_VAR;
        TE_32R_ENTER_CRITICAL();
        if (mutex->owner == NULL) {
            mutex->owner = t;
            mutex->owner_orig_prio = t->boost_prio;
            mutex->nest_count = 1u;
            mutex->next_held = t->held_head;
            t->held_head = mutex;
            TE_32R_EXIT_CRITICAL();
            return OK;
        }
        if (mutex->owner == t) {
            mutex->nest_count++;
            TE_32R_EXIT_CRITICAL();
            return OK;
        }
        t->wait_obj = mutex;
        t->state = TH_ST_WAIT_MUTEX;
        te_32r_list_insert_by_prio(&mutex->wait, &t->event_node);
        _mutex_boost_inherit(mutex, t);
        TE_32R_EXIT_CRITICAL();

        port_request_dispatch();
    }
}

/**
 * @brief 带超时获取互斥锁 / Lock mutex with timeout
 * @param mutex  互斥锁 / Mutex
 * @param ticks  超时 tick 数；0 = 无限等待 / Timeout ticks; 0 = wait forever
 * @return OK / ERR_TIMEOUT / ERR_CONTEXT / ERR_PARAM
 * @note 仅线程上下文 / Thread context only
 */
static TE_32R_state_t _mutex_lock_to(TE_32R_Mutex_t *mutex, uint32_t ticks)
{
    TE_32R_Thread_t *t = (TE_32R_Thread_t *)th_current;
    if (t == NULL) return ERR_CONTEXT;
    if (mutex == NULL) return ERR_PARAM;

    for (;;) {
        {
            TE_32R_CRITICAL_VAR;
            TE_32R_ENTER_CRITICAL();
            if (mutex->owner == NULL) {
                mutex->owner = t;
                mutex->owner_orig_prio = t->boost_prio;
                mutex->nest_count = 1u;
                mutex->next_held = t->held_head;
                t->held_head = mutex;
                TE_32R_EXIT_CRITICAL();
                return OK;
            }
            if (mutex->owner == t) {
                mutex->nest_count++;
                TE_32R_EXIT_CRITICAL();
                return OK;
            }
            if (ticks == 0u) {
                t->wait_obj = mutex;
                t->state = TH_ST_WAIT_MUTEX;
                te_32r_list_insert_by_prio(&mutex->wait, &t->event_node);
                _mutex_boost_inherit(mutex, t);
            } else {
                t->wake_tick = te_32r_data.tick + ticks;
                t->wait_obj = mutex;
                t->state = TH_ST_WAIT_MUTEX_TIMEOUT;
                te_32r_list_insert_by_prio(&mutex->wait, &t->event_node);
                te_32r_list_insert_by_wake(&th.delayed, &t->state_node);
                _mutex_boost_inherit(mutex, t);
            }
            TE_32R_EXIT_CRITICAL();
        }

        port_request_dispatch();

        {
            TE_32R_CRITICAL_VAR;
            TE_32R_ENTER_CRITICAL();
            if (mutex->owner == NULL) {
                mutex->owner = t;
                mutex->owner_orig_prio = t->boost_prio;
                mutex->nest_count = 1u;
                mutex->next_held = t->held_head;
                t->held_head = mutex;
                TE_32R_EXIT_CRITICAL();
                return OK;
            }
            if (mutex->owner == t) {
                mutex->nest_count++;
                TE_32R_EXIT_CRITICAL();
                return OK;
            }
            TE_32R_EXIT_CRITICAL();
        }
        if (ticks != 0u) {
            return ERR_TIMEOUT;
        }
    }
}

/**
 * @brief 释放互斥锁 / Unlock mutex
 * @param mutex  互斥锁 / Mutex
 * @return OK / ERR_NOT_OWNER / ERR_CONTEXT / ERR_PARAM
 * @note 仅持有者线程可调 / Only the owning thread may call
 *
 * 嵌套未归零 → 递减；归零 → 摘除持有链 → 重算 boost → 唤醒最高优先级等待者
 * / Nested: decrement; otherwise: unchain → recalc boost → wake highest-prio waiter
 */
static TE_32R_state_t _mutex_unlock(TE_32R_Mutex_t *mutex)
{
    TE_32R_Thread_t *t = (TE_32R_Thread_t *)th_current;
    uint8_t need_pend = 0u;

    if (t == NULL) return ERR_CONTEXT;
    if (mutex == NULL) return ERR_PARAM;
    if (mutex->owner != t) return ERR_NOT_OWNER;

    TE_32R_CRITICAL_VAR;
    TE_32R_ENTER_CRITICAL();
    mutex->nest_count--;
    if (mutex->nest_count > 0u) {
        TE_32R_EXIT_CRITICAL();
        return OK;
    }

    {
        TE_32R_Mutex_t **pp = &t->held_head;
        while (*pp != NULL) {
            if (*pp == mutex) {
                *pp = mutex->next_held;
                break;
            }
            pp = &(*pp)->next_held;
        }
        mutex->next_held = NULL;
    }
    mutex->owner = NULL;

    _mutex_recalc_boost(t);

    if (mutex->wait.head != NULL) {
        te_32r_list_node_t *node = te_32r_list_peek(&mutex->wait);
        TE_32R_Thread_t *best = node->owner;
        te_32r_list_remove(&mutex->wait, node);

        if (best->state == TH_ST_WAIT_MUTEX_TIMEOUT) {
            _delayed_remove(best);
        }
        best->wait_obj = NULL;
        best->state = TH_ST_READY;
        mutex->owner = best;
        mutex->owner_orig_prio = best->boost_prio;
        mutex->nest_count = 0u;
        mutex->next_held = best->held_head;
        best->held_head = mutex;
        _th_ready_enqueue(best);
        need_pend = 1u;
    }
    TE_32R_EXIT_CRITICAL();

    if (need_pend != 0u) {
        port_request_dispatch();
    }
    return OK;
}

#endif /* TE_32R_USE_MUTEX */

#if TE_32R_USE_EVENT
/* ============================================================================
 * 事件标志组 / Event flags
 * ==========================================================================*/

/**
 * @brief 初始化事件标志组 / Initialize event flag group
 * @param evt  事件标志组 / Event flag group
 */
static void _event_init(TE_32R_Event_t *evt)
{
    evt->flags = 0u;
    te_32r_list_init(&evt->wait);
}

/**
 * @brief 检查当前 flags 是否满足等待条件 / Check if current flags satisfy wait condition
 * @param flags  当前标志 / Current flags
 * @param bits   等待位 / Wait bits
 * @param mode   等待模式 / Wait mode
 * @return 1 满足 / satisfied, 0 不满足 / not satisfied
 */
static uint8_t _event_match(uint32_t flags, uint32_t bits, uint8_t mode)
{
    if (bits == 0u) return 0u;
    if ((mode & TE_32R_EVENT_AND) != 0u) {
        return ((flags & bits) == bits) ? 1u : 0u;
    }
    return ((flags & bits) != 0u) ? 1u : 0u;
}

/**
 * @brief 设置事件标志位 / Set event flag bits
 * @param evt   事件标志组 / Event flag group
 * @param bits  要设置的位 / Bits to set
 * @return 设置前的 flags / Previous flags
 * @note 遍历等待链唤醒满足条件者 / Walk wait list, wake satisfied threads
 */
static uint32_t _event_set(TE_32R_Event_t *evt, uint32_t bits)
{
    uint32_t prev;
    uint32_t clear_bits = 0u;
    uint8_t need_pend = 0u;

    TE_32R_CRITICAL_VAR;
    TE_32R_ENTER_CRITICAL();
    prev = evt->flags;
    evt->flags |= bits;

    {
        te_32r_list_node_t *node = evt->wait.head;
        while (node != NULL) {
            te_32r_list_node_t *next_node = node->next;
            TE_32R_Thread_t *t = node->owner;
            if (_event_match(evt->flags, t->wait_flags, t->wait_mode) != 0u) {
                te_32r_list_remove(&evt->wait, node);
                if (t->state == TH_ST_WAIT_EVENT_TIMEOUT) {
                    _delayed_remove(t);
                }
                if ((t->wait_mode & TE_32R_EVENT_CLEAR) != 0u) {
                    clear_bits |= t->wait_flags;
                }
                t->state = TH_ST_READY;
                _th_ready_enqueue(t);
                need_pend = 1u;
            }
            node = next_node;
        }
    }
    evt->flags &= ~clear_bits;
    TE_32R_EXIT_CRITICAL();

    if (need_pend != 0u) {
        port_request_dispatch();
    }
    return prev;
}

/**
 * @brief 带超时等待事件标志 / Wait for event flags with timeout
 * @param evt   事件标志组 / Event flag group
 * @param bits  等待的位模式 / Bit pattern
 * @param mode  等待模式 / Wait mode
 * @param ticks 超时 tick 数；0 = 无限等待 / Timeout ticks; 0 = wait forever
 * @return OK / ERR_TIMEOUT / ERR_CONTEXT / ERR_PARAM
 * @note 仅线程上下文 / Thread context only
 */
static TE_32R_state_t _event_wait_to(TE_32R_Event_t *evt, uint32_t bits,
                                      uint8_t mode, uint32_t ticks)
{
    TE_32R_Thread_t *t = (TE_32R_Thread_t *)th_current;
    if (t == NULL) return ERR_CONTEXT;
    if (evt == NULL || bits == 0u) return ERR_PARAM;
    if ((mode & TE_32R_EVENT_AND) == 0u && (mode & TE_32R_EVENT_OR) == 0u) {
        return ERR_PARAM;
    }

    for (;;) {
        {
            TE_32R_CRITICAL_VAR;
            TE_32R_ENTER_CRITICAL();
            if (_event_match(evt->flags, bits, mode) != 0u) {
                if ((mode & TE_32R_EVENT_CLEAR) != 0u) {
                    evt->flags &= ~bits;
                }
                TE_32R_EXIT_CRITICAL();
                return OK;
            }
            t->wait_flags = bits;
            t->wait_mode  = mode;
            if (ticks == 0u) {
                t->wait_obj = evt;
                t->state = TH_ST_WAIT_EVENT;
                te_32r_list_insert_by_prio(&evt->wait, &t->event_node);
            } else {
                t->wake_tick = te_32r_data.tick + ticks;
                t->wait_obj = evt;
                t->state = TH_ST_WAIT_EVENT_TIMEOUT;
                te_32r_list_insert_by_prio(&evt->wait, &t->event_node);
                te_32r_list_insert_by_wake(&th.delayed, &t->state_node);
            }
            TE_32R_EXIT_CRITICAL();
        }

        port_request_dispatch();

        {
            TE_32R_CRITICAL_VAR;
            TE_32R_ENTER_CRITICAL();
            if (t->wait_obj != NULL) {
                if ((mode & TE_32R_EVENT_CLEAR) != 0u) {
                    evt->flags &= ~bits;
                }
                t->wait_obj = NULL;
                TE_32R_EXIT_CRITICAL();
                return OK;
            }
            TE_32R_EXIT_CRITICAL();
            if (ticks != 0u) { return ERR_TIMEOUT; }
        }
    }
}

/**
 * @brief 等待事件标志（无限等待）/ Wait for event flags (wait forever)
 * @param evt   事件标志组 / Event flag group
 * @param bits  等待的位模式 / Bit pattern
 * @param mode  等待模式 / Wait mode
 * @return OK / ERR_CONTEXT / ERR_PARAM
 * @note 仅线程上下文 / Thread context only
 */
static TE_32R_state_t _event_wait(TE_32R_Event_t *evt, uint32_t bits, uint8_t mode)
{
    return _event_wait_to(evt, bits, mode, 0u);
}

/**
 * @brief 清除事件标志位 / Clear event flag bits
 * @param evt   事件标志组 / Event flag group
 * @param bits  要清除的位 / Bits to clear
 * @return 清除前的 flags / Previous flags
 */
static uint32_t _event_clear(TE_32R_Event_t *evt, uint32_t bits)
{
    uint32_t prev;
    TE_32R_CRITICAL_VAR;
    TE_32R_ENTER_CRITICAL();
    prev = evt->flags;
    evt->flags &= ~bits;
    TE_32R_EXIT_CRITICAL();
    return prev;
}

#endif /* TE_32R_USE_EVENT */

#if TE_32R_USE_TIMER
/* ============================================================================
 * 软件定时器 / Software timer
 * ==========================================================================*/

/** @brief 定时器单链头 / Timer singly-linked list head */
static TE_32R_Timer_t *timer_list = NULL;

/**
 * @brief 初始化软件定时器 / Initialize software timer
 * @param timer    定时器实例 / Timer instance
 * @param callback 回调函数（ISR 上下文执行）/ Callback (runs in ISR context)
 * @param arg      回调参数 / Callback argument
 * @param period   周期（tick 数）；0 = 单次 / Period in ticks; 0 = one-shot
 */
static void _timer_init(TE_32R_Timer_t *timer, void (*callback)(void *arg),
                         void *arg, uint32_t period)
{
    timer->callback = callback;
    timer->arg      = arg;
    timer->period   = period;
    timer->expire   = 0u;
    timer->active   = 0u;
    timer->next     = NULL;
}

/**
 * @brief 按 expire 升序插入定时器链 / Insert timer into list by ascending expire
 * @param timer  定时器 / Timer
 * @note 调用者必须已持有临界区 / Caller must hold critical section
 */
static void _timer_insert(TE_32R_Timer_t *timer)
{
    TE_32R_Timer_t **pp = &timer_list;
    while (*pp != NULL) {
        if (timer->expire < (*pp)->expire) {
            break;
        }
        pp = &(*pp)->next;
    }
    timer->next = *pp;
    *pp = timer;
}

/**
 * @brief 从定时器链摘除 / Remove timer from list
 * @param timer  定时器 / Timer
 * @note 调用者必须已持有临界区 / Caller must hold critical section
 */
static void _timer_remove(TE_32R_Timer_t *timer)
{
    TE_32R_Timer_t **pp = &timer_list;
    while (*pp != NULL) {
        if (*pp == timer) {
            *pp = timer->next;
            timer->next = NULL;
            return;
        }
        pp = &(*pp)->next;
    }
}

/**
 * @brief 启动软件定时器 / Start software timer
 * @param timer  定时器 / Timer
 * @return OK / ERR_PARAM
 * @note 已激活则先摘除再重插 / If active, remove then re-insert
 */
static TE_32R_state_t _timer_start(TE_32R_Timer_t *timer)
{
    if (timer == NULL || timer->callback == NULL) return ERR_PARAM;

    TE_32R_CRITICAL_VAR;
    TE_32R_ENTER_CRITICAL();
    if (timer->active != 0u) {
        _timer_remove(timer);
    }
    timer->expire = te_32r_data.tick + timer->period;
    timer->active = 1u;
    _timer_insert(timer);
    TE_32R_EXIT_CRITICAL();
    return OK;
}

/**
 * @brief 停止软件定时器 / Stop software timer
 * @param timer  定时器 / Timer
 * @return OK / ERR_PARAM
 */
static TE_32R_state_t _timer_stop(TE_32R_Timer_t *timer)
{
    if (timer == NULL) return ERR_PARAM;

    TE_32R_CRITICAL_VAR;
    TE_32R_ENTER_CRITICAL();
    if (timer->active != 0u) {
        _timer_remove(timer);
        timer->active = 0u;
    }
    TE_32R_EXIT_CRITICAL();
    return OK;
}

/**
 * @brief 重置软件定时器（重新计时）/ Reset software timer (restart timing)
 * @param timer  定时器 / Timer
 * @return OK / ERR_PARAM
 */
static TE_32R_state_t _timer_reset(TE_32R_Timer_t *timer)
{
    if (timer == NULL || timer->callback == NULL) return ERR_PARAM;

    TE_32R_CRITICAL_VAR;
    TE_32R_ENTER_CRITICAL();
    if (timer->active != 0u) {
        _timer_remove(timer);
    }
    timer->expire = te_32r_data.tick + timer->period;
    timer->active = 1u;
    _timer_insert(timer);
    TE_32R_EXIT_CRITICAL();
    return OK;
}

/**
 * @brief 定时器到期检查与回调 / Timer expiry check and callback
 *
 * 遍历定时器链，到期则调回调；周期定时器重新插入
 * / Walk timer list, call callback on expiry; periodic timers re-insert
 * @note 跑在 ISR 上下文 / Runs in ISR context
 */
static void _timer_tick(void)
{
    TE_32R_Timer_t *t = timer_list;
    while (t != NULL) {
        if (t->expire > te_32r_data.tick) break;
        TE_32R_Timer_t *next = t->next;
        t->next = NULL;
        timer_list = next;
        t->active = 0u;
        t->callback(t->arg);
        if (t->period != 0u && t->active == 0u) {
            t->expire = te_32r_data.tick + t->period;
            t->active = 1u;
            _timer_insert(t);
        }
        t = next;
    }
}

#endif /* TE_32R_USE_TIMER */

#if TE_32R_USE_NOTIFY
/* ============================================================================
 * 线程通知 / Thread notification
 * ==========================================================================*/

/**
 * @brief 向目标线程发送通知 / Send notification to target thread
 * @param target  目标线程 / Target thread
 * @param value   通知值（覆写语义）/ Notification value (overwrite)
 * @return OK / ERR_PARAM
 * @note 任何上下文可调（含 ISR）/ Any context including ISR
 */
static TE_32R_state_t _notify(TE_32R_Thread_t *target, uint32_t value)
{
    uint8_t need_pend = 0u;
    if (target == NULL) return ERR_PARAM;

    TE_32R_CRITICAL_VAR;
    TE_32R_ENTER_CRITICAL();
    target->notify = value;
    target->notify_pending = 1u;

    if (target->state == TH_ST_WAIT_NOTIFY || target->state == TH_ST_WAIT_NOTIFY_TIMEOUT) {
        if (target->state == TH_ST_WAIT_NOTIFY_TIMEOUT) {
            _delayed_remove(target);
        }
        target->wait_obj = (void *)1u;
        target->state = TH_ST_READY;
        _th_ready_enqueue(target);
        need_pend = 1u;
    }
    TE_32R_EXIT_CRITICAL();

    if (need_pend != 0u) {
        port_request_dispatch();
    }
    return OK;
}

/**
 * @brief 带超时等待线程通知 / Wait for thread notification with timeout
 * @param value  输出通知值 / Output notification value
 * @param ticks  超时 tick 数；0 = 无限等待 / Timeout ticks; 0 = wait forever
 * @return OK / ERR_TIMEOUT / ERR_CONTEXT / ERR_PARAM
 * @note 仅线程上下文 / Thread context only
 */
static TE_32R_state_t _notify_wait_to(uint32_t *value, uint32_t ticks)
{
    TE_32R_Thread_t *t = (TE_32R_Thread_t *)th_current;
    if (t == NULL) return ERR_CONTEXT;
    if (value == NULL) return ERR_PARAM;

    for (;;) {
        {
            TE_32R_CRITICAL_VAR;
            TE_32R_ENTER_CRITICAL();
            if (t->notify_pending != 0u) {
                *value = t->notify;
                t->notify_pending = 0u;
                TE_32R_EXIT_CRITICAL();
                return OK;
            }
            if (ticks == 0u) {
                t->state = TH_ST_WAIT_NOTIFY;
            } else {
                t->wake_tick = te_32r_data.tick + ticks;
                t->state = TH_ST_WAIT_NOTIFY_TIMEOUT;
                te_32r_list_insert_by_wake(&th.delayed, &t->state_node);
            }
            TE_32R_EXIT_CRITICAL();
        }

        port_request_dispatch();

        {
            TE_32R_CRITICAL_VAR;
            TE_32R_ENTER_CRITICAL();
            if (t->notify_pending != 0u) {
                *value = t->notify;
                t->notify_pending = 0u;
                t->wait_obj = NULL;
                TE_32R_EXIT_CRITICAL();
                return OK;
            }
            TE_32R_EXIT_CRITICAL();
            if (ticks != 0u) { return ERR_TIMEOUT; }
        }
    }
}

/**
 * @brief 等待线程通知（无限等待）/ Wait for thread notification (wait forever)
 * @param value  输出通知值 / Output notification value
 * @return OK / ERR_CONTEXT / ERR_PARAM
 * @note 仅线程上下文 / Thread context only
 */
static TE_32R_state_t _notify_wait(uint32_t *value)
{
    return _notify_wait_to(value, 0u);
}

#endif /* TE_32R_USE_NOTIFY */

/* ============================================================================
 * 系统 API / System API
 * ==========================================================================*/

/**
 * @brief 配 SysTick / Configure SysTick
 * @param hz  时钟频率（Hz）/ Clock frequency in Hz
 * @note 在 start() 之后调用 / Call after start()
 */
static void _systick_init(uint32_t hz)
{
    port_systick_init(hz);
}

/**
 * @brief 启动调度器 / Start scheduler
 *
 * 初始化线程层 + 后端上下文引导 + 启动即调度
 * / Init thread layer + backend context bootstrap + immediate dispatch
 * @note 引导内容由后端决定，机制层只做 VAR → APPLY 两段式调用
 *       / The bootstrap body belongs to the backend; the mechanism layer only calls VAR → APPLY
 */
static void _start(void)
{
    PORT_CONTEXT_BOOTSTRAP_VAR;
    uint32_t pm = port_critical_enter();

    te_32r_data.started = 1u;
    port_dispatch_backend_init();
    PORT_CONTEXT_BOOTSTRAP_APPLY();
    port_critical_exit(pm);

    port_request_dispatch();
}

/** @brief 调度器初始化：清零全部内部状态 / Scheduler init: zero all internal state (call before start) */
void TE_32R_Init(void)
{
    uint8_t p;

    TE_32R_CRITICAL_VAR;
    TE_32R_ENTER_CRITICAL();
    te_32r_data.tick = 0u;
    te_32r_data.started = 0u;

    th.delayed.head = NULL;
    th.delayed.count = 0u;
    th.count = 0u;
    th.trap_hit = 0u;
    for (p = 0u; p < TE_32R_THREAD_PRIO_LEVELS; p++) {
        th.ready[p].head = NULL;
        th.ready[p].count = 0u;
    }
    th.ready_map = 0u;
    te_32r_psc.current = NULL;
    te_32r_psc.stack_base = NULL;
    te_32r_psc.saved_sp = 0u;
    te_32r_psc.target_sp = 0u;
    te_32r_psc.main_sp = 0u;

#if TE_32R_GUARD_LEVEL >= 3u
    te_32r_paint_isr_guard();
#endif

    TE_32R_EXIT_CRITICAL();
}

/* ============================================================================
 * API 实例 / API instance
 * ==========================================================================*/

/** @brief 全局 API 实例 / Global API instance */
const TE_32R_API_t te32r = {
    .start                   = _start,
    .tick                    = _tick,
    .tick_get                = _tick_get,
    .next_wake               = _next_wake,
    .systick_init            = _systick_init,

    .create                  = _create,
    .delay                   = _delay,
    .delay_until             = _delay_until,
    .yield                   = _yield,
    .self                    = _self,
    .stack_used              = _stack_used,
    .count                   = _count,
#if TE_32R_USE_MSGQ
    .queue_send              = _queue_send,
    .queue_receive           = _queue_receive,
    .queue_receive_to        = _queue_receive_to,
#endif

#if TE_32R_USE_SEM
    .sem_init                = te_32r_sem_init,
    .sem_wait                = _sem_wait,
    .sem_wait_to             = _sem_wait_to,
    .sem_post                = _sem_post,
#endif

#if TE_32R_USE_MUTEX
    .mutex_init              = te_32r_mutex_init,
    .mutex_lock              = _mutex_lock,
    .mutex_lock_to           = _mutex_lock_to,
    .mutex_unlock            = _mutex_unlock,
#endif

#if TE_32R_USE_EVENT
    .event_init              = _event_init,
    .event_set               = _event_set,
    .event_wait              = _event_wait,
    .event_wait_to           = _event_wait_to,
    .event_clear             = _event_clear,
#endif

#if TE_32R_USE_TIMER
    .timer_init              = _timer_init,
    .timer_start             = _timer_start,
    .timer_stop              = _timer_stop,
    .timer_reset             = _timer_reset,
#endif

#if TE_32R_USE_NOTIFY
    .notify                  = _notify,
    .notify_wait             = _notify_wait,
    .notify_wait_to          = _notify_wait_to,
#endif
};
