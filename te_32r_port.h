/**
 * @file te_32r_port.h
 * @brief 移植层接口 / Port layer interface
 *
 * 调度语义 / Scheduling semantics:
 *   抢占只发生在优先级边界 / Preemption only at priority boundaries
 *   同级线程可轮转（主动让出或时间片到期）/ Same-prio threads may rotate (yield or time-slice)
 *   主上下文 = 裸 main 循环，0 级，无 TCB / Main context = bare main, level 0, no TCB
 *
 * 线程纪律 / Thread discipline:
 *   等待必须用阻塞表达，禁止忙等 / Must use blocking, no busy-wait
 *
 * 优先级反转 / Priority inversion:
 *   delay/queue_receive 不排斥他人，经典互斥反转结构性不存在
 *   / delay/queue_receive don't exclude others; classic inversion structurally absent
 *   互斥锁带优先级继承 / Mutex has priority inheritance
 */
#ifndef __TE_32R_PORT_H__
#define __TE_32R_PORT_H__

#include "te_32r_platform.h"
#include "te_32r_config.h"
#include "te_32r_port_config.h"

/* ======================================================================
 * 编译器抽象宏 / Compiler abstraction macros
 * ======================================================================
 * 机制层和 port 层不许裸写 __attribute__、__weak、__INLINE
 * / Mechanism/port layers must use these macros, not raw compiler extensions
 */

#if defined(__STDC_VERSION__) && (__STDC_VERSION__ >= 199901L)
    #define PORT_INLINE inline
#else
    #define PORT_INLINE __inline
#endif

#if defined(__CC_ARM) || defined(__ARMCC_VERSION)
    #define PORT_WEAK  __weak
#elif defined(__GNUC__)
    #define PORT_WEAK  __attribute__((weak))
#else
    #define PORT_WEAK  /* fallback: 无 weak，用户必须提供定义 */
#endif

#define PORT_ALIGNED(n) __attribute__((aligned(n)))

/* ======================================================================
 * port_* 函数族 / port_* function family (impl in te_32r_port_cm3.c)
 * ====================================================================== */

/** @brief 请调度器来一趟（置位 PendSV）/ Request dispatch (set PendSV pending) */
void port_request_dispatch(void);

/** @brief 进入临界区（保存/恢复式）/ Enter critical section (save/restore) */
uint32_t port_critical_enter(void);

/** @brief 退出临界区 / Exit critical section */
void port_critical_exit(uint32_t primask_on_entry);

/** @brief 无条件关中断 / Unconditionally disable interrupts */
void port_critical_disable(void);

/** @brief 调度后端初始化（设 PendSV 最低优先级）/ Dispatch backend init (PendSV lowest prio) */
void port_dispatch_backend_init(void);

/** @brief 配系统节拍 / Configure SysTick */
void port_systick_init(uint32_t hz);

/**
 * @brief 前导零计数 / Count leading zeros
 * @param v  输入值 / Input value
 * @return 前导零数量 / Number of leading zeros
 * @note 位图 O(1) 派发用 / Used for O(1) bitmap dispatch
 */
uint32_t port_clz(uint32_t v);

/**
 * @brief 读进程栈指针 / Read process stack pointer
 * @note 双栈后端私有，机制层不得调用 / Private to dual-stack backends; mechanism must not call
 */
#if PORT_HAS_DUAL_STACK
uintptr_t port_get_psp(void);
#endif

/**
 * @brief 搭初始栈帧 / Build initial stack frame
 * @param entry  线程入口 / Thread entry
 * @param trap   兜底返回地址 / Trap return address
 * @param stack  栈基址 / Stack base
 * @param words  栈大小（字）/ Stack size in words
 * @return 初始 SP（已按 PORT_STACK_ALIGN_BYTES 对齐）/ Initial SP (aligned to PORT_STACK_ALIGN_BYTES)
 */
uintptr_t port_thread_stack_init(void (*entry)(void), void (*trap)(void),
                                 uint32_t *stack, uint16_t words);

/**
 * @brief 上下文迁移 / Context migration
 * @param isr_top  中断栈顶地址 / ISR stack top address
 *
 * 把 PSP 从主上下文切到中断专用栈 / Switch PSP from main context to ISR stack
 * @note 双栈后端私有，仅由 port_context_bootstrap 调用
 *       / Private to dual-stack backends; called only from port_context_bootstrap
 */
#if PORT_HAS_DUAL_STACK
void te_32r_ctx_migrate(uintptr_t isr_top);
#endif

/* ======================================================================
 * th_current / th_main_sp — 映射到 psc 字段 / Mapped to psc fields
 * ======================================================================
 * 机制层 C 代码照常用，实际存储在 psc 里 / Mechanism code uses these; storage is in psc
 */
#define th_current  (*(void * volatile *)&te_32r_psc.current)
#define th_main_sp  (te_32r_psc.main_sp)

/* ======================================================================
 * port ↔ 机制层接口（汇编 IMPORT，严禁改名）/ port ↔ mechanism interface (asm IMPORT)
 * ====================================================================== */

/** @brief 调度决策 / Schedule decision (called by PendSV, result in psc.target_sp) */
void te_32r_schedule(void);

/** @brief 栈溢出事故入口（永不返回）/ Stack overflow fault entry (never returns) */
extern void _stack_fault(void *tcb, uint32_t site);

/* ======================================================================
 * 临界区 / Critical section
 * ======================================================================
 * 三段式 / Three-part form:
 *   TE_32R_CRITICAL_VAR;     声明状态变量 / declare the state variable
 *   TE_32R_ENTER_CRITICAL(); 保存并关中断 / save and disable IRQ
 *   TE_32R_EXIT_CRITICAL();  恢复 / restore
 *
 * @note 变量声明与关中断分离，多处临界区互不冲突，不惧 if 单语句体与 switch 跳转
 *       / Declaration split from entry: sites don't collide, safe in single-statement
 *         if bodies and switch jumps
 *       嵌套临界区安全（保存/恢复式）/ Nested critical sections are safe (save/restore)
 */
#define TE_32R_CRITICAL_VAR      uint32_t __te_32r_primask
#define TE_32R_ENTER_CRITICAL()  __te_32r_primask = port_critical_enter()
#define TE_32R_EXIT_CRITICAL()   port_critical_exit(__te_32r_primask)

/* ======================================================================
 * 栈 / Stack
 * ====================================================================== */

/**
 * @brief 中断专用栈 / ISR stack
 *
 * 只有提供独立中断栈的后端才存在；无专用栈的后端不声明此数组
 * / Exists only on backends with a dedicated ISR stack; backends without
 *   one do not declare this array
 */
#if PORT_HAS_DUAL_STACK
extern uint32_t te_32r_isr_stack[TE_32R_ISR_STACK_WORDS];
#endif

/* ======================================================================
 * 启动引导 / Context bootstrap
 * ======================================================================
 * 机制层按 VAR → APPLY 两段式调用（与本文件临界区的 VAR → ENTER → EXIT 同构）
 * / The mechanism layer calls VAR → APPLY (same shape as the VAR → ENTER → EXIT idiom above)
 * 具体做什么由后端决定；单栈后端两段都展开为空，机制层无需任何条件编译
 * / The body belongs to the backend; both expand to nothing on single-stack backends,
 *   so the mechanism layer needs no conditionals
 */
#if PORT_HAS_DUAL_STACK
/** @brief 引导所需的局部变量 / Locals required by the bootstrap */
#define PORT_CONTEXT_BOOTSTRAP_VAR \
    uintptr_t te_32r_boot_top = (uintptr_t)&te_32r_isr_stack[TE_32R_ISR_STACK_WORDS]

/** @brief 执行引导：主上下文迁到进程栈 + 记录主上下文 SP / Apply: move main context to process stack + record main SP
 *  @note 用逗号表达式而非 do{}while(0)，避免多出复合语句的代码
 *        / Comma expression instead of do{}while(0) to avoid compound-statement overhead */
#define PORT_CONTEXT_BOOTSTRAP_APPLY() \
    (te_32r_ctx_migrate(te_32r_boot_top), \
     te_32r_psc.main_sp = port_get_psp())
#else
#define PORT_CONTEXT_BOOTSTRAP_VAR
#define PORT_CONTEXT_BOOTSTRAP_APPLY()   ((void)0)
#endif

#endif /* __TE_32R_PORT_H__ */
