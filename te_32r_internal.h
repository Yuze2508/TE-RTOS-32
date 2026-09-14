/**
 * @file te_32r_internal.h
 * @brief 内核内部头文件 / Kernel internal header
 *
 * 用户不要直接 #include 此文件 / Users must not include this file directly
 * TCB 完整定义、内部宏、布局断言锁、跨 .c 内部函数声明
 * / Full TCB definition, internal macros, layout asserts, cross-.c declarations
 */
#ifndef __TE_32R_INTERNAL_H__
#define __TE_32R_INTERNAL_H__

#include "TE_32R.h"
#include "te_32r_list.h"
#include <string.h>

/* ======================================================================
 * TCB 完整定义 / Full TCB definition (kernel-only)
 * ======================================================================
 * @note 字段顺序不能改！C 侧静态断言锁定 sp 偏移量
 *       / Field order must not change! Static assert locks sp offset
 *       新字段只能往尾部加 / New fields may only be appended
 */
struct __te_32r_thread {
    void (*entry)(void);              /**< 线程入口 / Thread entry */
    uint32_t *stack;                  /**< 栈基址 / Stack base */
    uint16_t stack_words;             /**< 栈大小（字）/ Stack size in words */
    uint8_t prio;                     /**< 固有优先级 / Inherent priority */
    uint8_t state;                    /**< 线程状态 / Thread state (ThreadState_t) */
    uint32_t sp;                      /**< 上下文指针 / Context pointer (C r/w, asm via psc) */
    uint64_t wake_tick;               /**< 绝对唤醒时刻 / Absolute wake tick */
    uint64_t slice_end;               /**< 当前量子到期时刻 / Current slice expiration */
    void *wait_obj;                   /**< 等待的对象 / Waited object (queue/sem/mutex/event, by state) */
    TE_32R_Queue_t *queue;            /**< 绑定邮箱 / Bound queue */
    te_32r_list_node_t state_node;    /**< 状态链节点 / State list node (ready/delayed) */
    te_32r_list_node_t event_node;    /**< 事件链节点 / Event list node (sem/mutex/event wait) */
    uint8_t             boost_prio;   /**< 生效优先级 / Effective priority (after inheritance) */
    uint8_t             notify_pending;/**< 通知待取标志 / Notification pending flag */
    uint8_t             wait_mode;    /**< 事件等待模式 / Event wait mode (AND/OR/CLEAR) */
    uint8_t             _pad3[1u];    /**< 对齐填充 / Alignment padding */
    struct __te_32r_mutex *held_head; /**< 持有互斥锁单链头 / Held-mutex chain head */
    uint32_t            wait_flags;   /**< 事件等待位模式 / Event wait bit pattern */
    uint32_t            notify;       /**< 线程通知值 / Thread notification value */
};

/** @brief TCB 大小断言锁 / TCB size assert lock
 *  TE_32R_THREAD_WORDS 和实际 sizeof 必须一致 / Must match TE_32R_THREAD_WORDS */
typedef char _te_32r_assert_A02_tcb_words[
    (sizeof(struct __te_32r_thread) == TE_32R_THREAD_WORDS * 4u) ? 1 : -1];

/* ======================================================================
 * 机制层内部宏 / Mechanism-internal macros
 * ====================================================================== */

/** @brief 金丝魔数 / Canary magic number (written at stack bottom) */
#define TE_32R_GUARD_MAGIC  0xC0DECAFEu

/** @brief 水位法底漆魔数 / Watermark magic number (DEADBEEF fill) */
#define TE_32R_WATER_MAGIC  0xDEADBEEFu

/**
 * @brief 时间比较 / Tick comparison
 * @param now   当前 tick / Current tick
 * @param next  目标 tick / Target tick
 * @return now >= next（已到期或已过）/ now >= next (expired or past)
 * @note 64 位 tick 域永不溢出 / 64-bit tick domain never wraps
 */
#define TICK_TIMEOUT(now, next) ((now) >= (next))

/* ======================================================================
 * 跨编译单元内部函数声明 / Cross-translation-unit internal declarations
 * ====================================================================== */

/** @brief L3：ISR 栈金丝校验（临界区外调用）/ L3: ISR stack canary check (outside critical section)
 *  @return 1 通过 / pass, 0 溢出 / overflow */
uint8_t te_32r_check_isr_guard(void);

/** @brief L2：线程栈金丝校验（临界区内调用）/ L2: Thread stack canary check (inside critical section)
 *  @param t  线程 TCB / Thread TCB
 *  @return 1 通过 / pass, 0 溢出 / overflow */
uint8_t te_32r_check_thread_guard(TE_32R_Thread_t *t);

/** @brief 给线程栈刷金丝 + 水位法底漆 / Paint canary + watermark on thread stack */
void te_32r_paint_guard(uint32_t *stack, uint16_t words);

/** @brief 给 ISR 栈刷金丝 / Paint canary on ISR stack */
void te_32r_paint_isr_guard(void);

/** @brief 复位消息队列 / Reset message queue */
void te_32r_msgq_reset(TE_32R_Queue_t *q);

/** @brief 写入一条消息（拷贝语义）/ Enqueue message (copy semantics)
 *  @return 1 成功 / success, 0 队满或超长 / full or too long */
uint8_t te_32r_msgq_enqueue(TE_32R_Queue_t *q, const void *data, uint16_t len);

/** @brief 读取一条消息 / Dequeue message
 *  @param q    队列 / Queue
 *  @param data 缓冲区 / Buffer
 *  @param len  入参=缓冲区大小，出参=实际字节数 / in=buffer size, out=actual bytes
 *  @return 1 成功 / success, 0 队空 / empty */
uint8_t te_32r_msgq_dequeue(TE_32R_Queue_t *q, void *data, uint16_t *len);

#endif /* __TE_32R_INTERNAL_H__ */
