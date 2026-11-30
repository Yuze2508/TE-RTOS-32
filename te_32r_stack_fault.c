/**
 * @file te_32r_stack_fault.c
 * @brief 栈溢出检测与事故兜底 / Stack overflow detection and fault handling
 *
 * 三条检测路径汇入同一个事故入口 / Three detection paths converge to one fault entry:
 *   L1：PendSV 汇编边界检查（SP 超过栈底 + SP_LIMIT）/ PendSV asm bound check
 *   L2：线程栈金丝校验（派发前）/ Thread stack canary check (before dispatch)
 *   L3：ISR 栈金丝校验（每次调度决策前）/ ISR stack canary check (before each schedule)
 *
 * L1 最快：压栈前即拦截 / L1 is fastest: catches before push
 * L2 最准：能检测渐进溢出 / L2 is most accurate: catches gradual overflow
 * L3 保底：ISR 栈溢出会破坏调度本身 / L3 is safety net: ISR overflow corrupts scheduling
 */
#include "te_32r_internal.h"

/** @brief 肇事线程 TCB；NULL = ISR 栈溢出（无法指认线程）/ Faulting thread TCB; NULL if ISR stack overflow */
void * volatile th_stack_fault = NULL;

/** @brief 事故检测点：1=L1 2=L2 3=L3 / Fault detection site: 1=L1 2=L2 3=L3 */
uint32_t volatile th_stack_fault_site = 0u;

/**
 * @brief 统一事故入口（L1/L2/L3 三路径汇流）/ Unified fault entry (L1/L2/L3 converge)
 *
 * 次序：记录现场 → 用户钩子 → 关中断 → 死循环
 * / Order: record → hook → disable interrupts → dead-loop
 * @note 永不返回 / Never returns
 */
void _stack_fault(void *tcb, uint32_t site)
{
    th_stack_fault = tcb;
    th_stack_fault_site = site;
    te_32r_stack_fault_hook();
    port_critical_disable();
    for (;;) { }
}

/** @brief 栈溢出事故用户钩子（weak 默认空实现）/ Stack overflow fault user hook (weak default is empty) */
PORT_WEAK void te_32r_stack_fault_hook(void) { }

/**
 * @brief L3：ISR 栈金丝校验 / L3: ISR stack canary check
 *
 * 在临界区外调用 / Called outside critical section
 * @return 1 通过 / pass, 0 溢出 / overflow
 */
uint8_t te_32r_check_isr_guard(void)
{
    uint8_t gi;
    for (gi = 0u; gi < TE_32R_GUARD_WORDS; gi++) {
        if (te_32r_isr_stack[gi] != TE_32R_GUARD_MAGIC) {
            return 0u;
        }
    }
    return 1u;
}

/**
 * @brief L2：线程栈金丝校验 / L2: Thread stack canary check
 *
 * 在临界区内调用 / Called inside critical section
 * @param t  线程 TCB / Thread TCB
 * @return 1 通过 / pass, 0 溢出 / overflow
 */
uint8_t te_32r_check_thread_guard(TE_32R_Thread_t *t)
{
    uint8_t gi;
    for (gi = 0u; gi < TE_32R_GUARD_WORDS; gi++) {
        if (t->stack[gi] != TE_32R_GUARD_MAGIC) {
            return 0u;
        }
    }
    return 1u;
}

/**
 * @brief 线程栈金丝刷漆 + 水位法底漆 / Paint canary + watermark on thread stack
 *
 * 栈底 TE_32R_GUARD_WORDS 字刷金丝魔数，其余刷水位法底漆
 * / Bottom TE_32R_GUARD_WORDS words get canary magic; rest get watermark magic
 */
void te_32r_paint_guard(uint32_t *stack, uint16_t words)
{
    uint16_t i;
    for (i = 0u; i < TE_32R_GUARD_WORDS; i++) {
        stack[i] = TE_32R_GUARD_MAGIC;
    }
    for (; i < words; i++) {
        stack[i] = TE_32R_WATER_MAGIC;
    }
}

/** @brief ISR 栈金丝刷入 / Paint canary on ISR stack */
void te_32r_paint_isr_guard(void)
{
    uint8_t gi;
    for (gi = 0u; gi < TE_32R_GUARD_WORDS; gi++) {
        te_32r_isr_stack[gi] = TE_32R_GUARD_MAGIC;
    }
}
