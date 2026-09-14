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

/* ---- 移植者可改 / Port-configurable ---- */

/**
 * @brief 手动压栈的 callee-saved 寄存器数量（字）/ Callee-saved register count in words
 *
 * CM0:4  CM3:8  CM4+FPU:24  RV32:20
 *
 * @note 改此值后必须同步改汇编文件里的 CALLEE_SAVED_WORDS 和 STMDB/LDMIA 列表
 *       / Must sync asm CALLEE_SAVED_WORDS and STMDB/LDMIA register list
 */
#define PORT_CALLEE_SAVED_WORDS   8u    /* ★ 汇编 CALLEE_SAVED_WORDS 必须与此值一致 */

/**
 * @brief 金丝区深度（字数）/ Canary region depth in words
 *
 * @note 改此值后汇编里的 TE_32R_GUARD_BYTES 也要同步改
 *       / Must sync asm TE_32R_GUARD_BYTES
 */
#define TE_32R_GUARD_WORDS        4u

/* ---- 自动计算，移植者不要改 / Auto-computed, do not modify ---- */

/**
 * @brief L1 边界检查阈值（字节）/ L1 bound check threshold in bytes
 *
 * = 金丝区字节数 + callee-saved 预留字节数
 * / = guard bytes + callee-saved bytes
 *
 * @note 不含硬件异常帧（异常入口时已压入 PSP）/ Excludes hardware exception frame (already pushed)
 *       汇编里的 TE_32R_SP_LIMIT 必须与此值一致 / asm TE_32R_SP_LIMIT must match
 */
#define TE_32R_SP_LIMIT  (TE_32R_GUARD_WORDS * 4u + PORT_CALLEE_SAVED_WORDS * 4u)
                                    /* ★ 汇编 TE_32R_SP_LIMIT 必须与此值一致 */

/**
 * @brief 线程栈最小字数 / Minimum thread stack size in words
 *
 * = 金丝 + 硬件异常帧(8) + callee-saved + 运行余量(16)
 * / = guard + hw frame(8) + callee-saved + margin(16)
 *
 * @note 异常帧和 callee-saved 轮流使用同一片区域，不叠加
 *       / Exception frame and callee-saved share the same region, not additive
 */
#define TE_32R_THREAD_MIN_STACK_WORDS \
    (TE_32R_GUARD_WORDS + 8u + PORT_CALLEE_SAVED_WORDS + 16u)

#endif /* __TE_32R_PORT_CONFIG_H__ */
