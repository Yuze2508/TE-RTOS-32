/**
 * @file te_32r_port_config.h
 * @brief 移植配置中心 / Port configuration center
 *
 * 移植到新架构时，改这个文件 + 汇编文件即可
 * / To port: edit this file + asm files
 * 机制层和用户层的宏不放这里 / Mechanism/user macros do not belong here
 */
#ifndef __TE_32R_PORT_CONFIG_H__
#define __TE_32R_PORT_CONFIG_H__

/* ---- 芯片头文件 / Chip header ---- */

/**
 * @brief 芯片头文件 / Device header
 *
 * 换芯片只改这一行 / Change this line only when switching devices
 * @note 需提供：SCB / SysTick / NVIC_SetPriority / __get_PRIMASK / __disable_irq
 *       / Must provide: SCB / SysTick / NVIC_SetPriority / __get_PRIMASK / __disable_irq
 */
#include "stm32f10x.h"

/* ---- 移植者只填这两个物理量 / The only two physical quantities a porter fills ---- */

/**
 * @brief 硬件压帧字数 / Hardware-pushed frame words
 *
 * 异常入口时由硬件自动压入、异常返回时由硬件自动弹出的字数
 * / Words the hardware pushes on exception entry and pops on exception return
 * @note CM3 为 8（R0-R3/R12/LR/PC/xPSR）；CM4+FPU 可能为 26；单栈架构填 0
 *       / 8 on CM3 (R0-R3/R12/LR/PC/xPSR); up to 26 with an FPU; 0 on single-stack cores
 */
#define PORT_HW_FRAME_WORDS       8u

/**
 * @brief 软件压帧字数 / Software-pushed frame words
 *
 * 切换上下文时由软件在汇编里额外压入、恢复时额外弹出的字数
 * / Words the software additionally pushes in asm on switch and pops on restore
 * @note CM3 为 8（R4-R11）；CM0 为 4（R4-R7）；带 FPU 的 callee-saved 另计；无软件帧填 0
 *       / 8 on CM3 (R4-R11); 4 on CM0 (R4-R7); extra with FPU callee-saved regs; 0 if no software frame
 */
#define PORT_SW_FRAME_WORDS       8u

/**
 * @brief 两宏组合的三种合法挡位 / Three legal gears formed by the two macros
 *
 *   仅硬件压帧：全自动挡（硬件帧已覆盖全部易失寄存器，无需软件帧）
 *                / hw only: fully automatic (the hardware frame covers every volatile register)
 *   硬件压帧 + 软件压帧：半自动挡（硬件压一部分，软件补齐其余）/ hw + sw: semi-automatic
 *                (the hardware pushes part of it, the software completes the rest)
 *   仅软件压帧：全手动挡（单栈架构，帧全靠软件搭）/ sw only: fully manual (single-stack cores)
 *   两者皆 0：非法，A13 编译期拦下 / both zero: illegal, blocked at compile time by A13
 *
 * @note 挡位不靠布尔开关声明，只靠这两个物理量组合推导，开关与物理量不可能失配
 *       / The gear is derived from the two quantities, not declared by boolean switches,
 *         so the switch can never disagree with the physical reality
 */

/* ---- 能力位由两个物理量推导，移植者不要改 / Capability bits derived from the two quantities ---- */

/**
 * @brief 双栈指针 / Dual stack pointers
 *
 * 硬件压帧必然伴随异常返回自动切栈，故由硬件压帧字数推导
 * / A hardware frame always comes with an automatic stack switch on return,
 *   so it is derived from the hardware frame size
 */
#define PORT_HAS_DUAL_STACK        ((PORT_HW_FRAME_WORDS > 0u) ? 1u : 0u)

/** @brief 硬件异常自动压帧 / Hardware auto exception frame */
#define PORT_HAS_HW_STACK_FRAME    ((PORT_HW_FRAME_WORDS > 0u) ? 1u : 0u)

/** @brief 异常返回自动切栈 / Auto stack switch on exception return */
#define PORT_HAS_EXC_RETURN        ((PORT_HW_FRAME_WORDS > 0u) ? 1u : 0u)

/**
 * @brief 汇编入口可做边界检查 / Bound check possible at the asm entry
 *
 * 双栈后端的切换入口是汇编，检查在压栈前完成
 * / Dual-stack backends enter the switch through asm, where the check runs before pushing
 */
#define PORT_HAS_ASM_BOUND_CHECK   PORT_HAS_DUAL_STACK

/**
 * @brief 金丝区深度（字数）/ Canary region depth in words
 *
 * @note 改此值后需同步两个汇编文件头常量表里的 TE_32R_GUARD_BYTES
 *       / Sync TE_32R_GUARD_BYTES in the constant table of both asm files
 */
#define TE_32R_GUARD_WORDS        4u

/**
 * @brief 栈对齐字节数 / Stack alignment in bytes
 *
 * 线程栈与中断栈的对齐要求：AAPCS 为 8，RISC-V psABI 为 16
 * / Alignment requirement for thread and ISR stacks: 8 for AAPCS, 16 for RISC-V psABI
 * @note 初始栈帧按此值向下取整，汇编入口压栈也须满足此值
 *       / Initial frames round down to this value; asm push must satisfy it too
 */
#define PORT_STACK_ALIGN_BYTES    8u

/* ---- 自动计算，移植者不要改 / Auto-computed, do not modify ---- */

/**
 * @brief L1 边界检查阈值（字节）/ L1 bound check threshold in bytes
 *
 * = 金丝区字节数 + 软件帧字节数
 * / = guard bytes + software frame bytes
 *
 * @note 不含硬件异常帧（异常入口时已压入 PSP）/ Excludes hardware exception frame (already pushed)
 *       汇编 include 里的 TE_32R_SP_LIMIT 与本值同式派生，A16a/A16b 锁住其两个输入
 *       / asm TE_32R_SP_LIMIT derives from the same formula; A16a/A16b lock its two inputs
 */
#define TE_32R_SP_LIMIT  (TE_32R_GUARD_WORDS * 4u + PORT_SW_FRAME_WORDS * 4u)

/**
 * @brief 线程栈最小字数 / Minimum thread stack size in words
 *
 * = 金丝 + 硬件压帧 + 软件压帧 + 运行余量(16)
 * / = guard + hw frame + sw frame + margin(16)
 *
 * @note 被抢占瞬间硬件异常帧与软件帧同时存在（PendSV 在异常帧下方再压软件帧），
 *       故两项都要计入 / At preemption both frames coexist (PendSV pushes the software frame
 *       below the hardware frame), so both must be counted
 */
#define TE_32R_THREAD_MIN_STACK_WORDS \
    (TE_32R_GUARD_WORDS + PORT_HW_FRAME_WORDS + PORT_SW_FRAME_WORDS + 16u)

/**
 * @brief 中断专用栈最小字数 / Minimum ISR stack size in words
 *
 * = 金丝 + 硬件压帧 + 软件压帧 + 调度决策余量(16)
 * / = guard + hw frame + sw frame + dispatch margin(16)
 *
 * @note 中断栈上跑 ISR 与 PendSV 里的调度决策，被抢占瞬间两种帧同时存在
 *       / ISRs and the PendSV dispatch decision run here; both frames coexist at preemption
 *       TE_32R_ISR_STACK_WORDS 可覆盖此下界，A21 负责校验不得低于它
 *       / TE_32R_ISR_STACK_WORDS may override this floor; A21 checks it stays above
 *       仅在提供独立中断栈的后端有意义 / Meaningful only on backends with a dedicated ISR stack
 */
#define TE_32R_ISR_STACK_MIN_WORDS \
    (TE_32R_GUARD_WORDS + PORT_HW_FRAME_WORDS + PORT_SW_FRAME_WORDS + 16u)

#endif /* __TE_32R_PORT_CONFIG_H__ */
