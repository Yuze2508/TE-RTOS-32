/**
 * @file te_32r_port_cm3.c
 * @brief TE_32R 移植层（Cortex-M3，STM32F1）/ TE_32R port layer (Cortex-M3, STM32F1)
 *
 * 只管硬件细节：触发切换、开关中断、搭初始栈帧
 * / Hardware details only: trigger switch, interrupt control, initial stack frame
 * 不含调度逻辑 / No scheduling logic
 */
#include "te_32r_port.h"

#if PORT_HAS_DUAL_STACK
/** @brief 中断专用栈（按 PORT_STACK_ALIGN_BYTES 对齐）/ ISR stack (aligned per PORT_STACK_ALIGN_BYTES) */
uint32_t te_32r_isr_stack[TE_32R_ISR_STACK_WORDS] PORT_ALIGNED(PORT_STACK_ALIGN_BYTES);
#endif

/**
 * @brief 请调度器来一趟 / Request dispatch
 *
 * 置位 PendSV 中断挂起位 / Set PendSV pending bit
 * @note PendSV 是挂起型，连续请求硬件自动合并 / PendSV is pending-type; hardware merges repeated requests
 */
void port_request_dispatch(void)
{
    SCB->ICSR |= SCB_ICSR_PENDSVSET_Msk;
}

/**
 * @brief 进入临界区（保存/恢复式）/ Enter critical section (save/restore)
 * @return 旧中断状态 / Previous interrupt state
 * @note 嵌套安全——内层 EXIT 看到旧状态是关中断的，不会误开
 *       / Nesting-safe: inner EXIT sees PRIMASK=1, won't mistakenly enable
 */
uint32_t port_critical_enter(void)
{
    uint32_t pm = __get_PRIMASK();
    __disable_irq();
    return pm;
}

/** @brief 退出临界区 / Exit critical section
 *  @param primask_on_entry  旧中断状态 / Previous interrupt state */
void port_critical_exit(uint32_t primask_on_entry)
{
    if (!primask_on_entry) {
        __enable_irq();
    }
}

/** @brief 无条件关中断 / Unconditionally disable interrupts
 *  @note 事故路径用，不需要恢复 / Used in fault path, no need to restore */
void port_critical_disable(void)
{
    __disable_irq();
}

/** @brief 前导零计数（ARM CLZ 指令）/ Count leading zeros (ARM CLZ instruction) */
uint32_t port_clz(uint32_t v)
{
    return (uint32_t)__CLZ(v);
}

#if PORT_HAS_DUAL_STACK
/** @brief 读进程栈指针 / Read process stack pointer (ARM PSP) */
uintptr_t port_get_psp(void)
{
    return (uintptr_t)__get_PSP();
}
#endif

/**
 * @brief 调度后端初始化 / Dispatch backend init
 *
 * PendSV 优先级设最低，所有中断都比切换重要
 * / PendSV at lowest priority; all interrupts are more important than context switch
 */
void port_dispatch_backend_init(void)
{
    NVIC_SetPriority(PendSV_IRQn, 0xFFu);
}

/**
 * @brief 配系统节拍 / Configure SysTick
 * @param hz  节拍频率 / Tick frequency in Hz
 *
 * @note 必须先调 SysTick_Config 再设优先级——SysTick_Config 内部会设最低优先级
 *       / Must call SysTick_Config first, then set priority (SysTick_Config overrides it)
 */
void port_systick_init(uint32_t hz)
{
    (void)SysTick_Config(SystemCoreClock / hz);
    NVIC_SetPriority(SysTick_IRQn, 0u);
}

/**
 * @brief 搭初始栈帧 / Build initial stack frame
 *
 * 给新线程造一个"伪造的"栈帧，让 PendSV 弹栈后线程从入口开始执行
 * / Build a fake stack frame so PendSV pop starts the thread from its entry
 *
 * 栈帧布局（高地址 → 低地址）/ Stack frame layout (high → low):
 *   xPSR = 0x01000000 (Thumb 位) / Thumb bit
 *   PC   = entry | 1 (保 Thumb 状态) / ensure Thumb state
 *   LR   = trap | 1 (兜底返回：线程体不该返回，返回则进 _thread_trap → 关中断停机)
 *          / trap: if thread returns, enters _thread_trap → disable IRQ then halt
 *   R12, R3-R0 = 0  (硬件异常帧 / hardware exception frame)
 *   R11-R4 = 0      (callee-saved 帧 / callee-saved frame)
 *
 * @param entry  线程入口 / Thread entry
 * @param trap   兜底返回地址 / Trap return address
 * @param stack  栈基址 / Stack base
 * @param words  栈大小（字）/ Stack size in words
 * @return 初始 SP / Initial SP
 */
uintptr_t port_thread_stack_init(void (*entry)(void), void (*trap)(void),
                                 uint32_t *stack, uint16_t words)
{
    uint32_t *sp = &stack[words];
    sp = (uint32_t *)(((uintptr_t)sp) & ~(uintptr_t)(PORT_STACK_ALIGN_BYTES - 1u));
                                /* 按后端要求对齐 / align as the backend requires */
    *--sp = 0x01000000u;                        /* xPSR：Thumb 位 / Thumb bit */
    *--sp = ((uint32_t)entry) | 1u;             /* PC */
    *--sp = ((uint32_t)trap) | 1u;              /* LR：兜底返回 / Trap return */
    *--sp = 0u;                                 /* R12 */
    *--sp = 0u;                                 /* R3 */
    *--sp = 0u;                                 /* R2 */
    *--sp = 0u;                                 /* R1 */
    *--sp = 0u;                                 /* R0 */
#if PORT_SW_FRAME_WORDS > 0u
    {   /* 软件帧 / software frame */
        uint16_t i;
        for (i = 0u; i < PORT_SW_FRAME_WORDS; i++) { *--sp = 0u; }
    }
#endif
    return (uintptr_t)sp;
}
