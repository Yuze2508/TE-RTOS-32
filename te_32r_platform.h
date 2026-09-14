/**
 * @file te_32r_platform.h
 * @brief 平台头 + 编译期断言总入口 / Platform header + compile-time assert entry
 *
 * ① 包含芯片头文件 / Include chip header
 * ② 集中放编译期断言 / Centralized compile-time asserts
 * ③ 引入用户配置和移植配置 / Include user and port configs
 */
#ifndef __TE_32R_PLATFORM_H__
#define __TE_32R_PLATFORM_H__

#include "stm32f10x.h"
#include "te_32r_config.h"
#include "te_32r_port_config.h"

/* ======================================================================
 * 上下文切换通信区（psc）/ Context switch communication area
 * ======================================================================
 *
 * 汇编和 C 之间唯一的数据通道 / Sole data channel between asm and C
 * 汇编不直接访问 TCB / Asm does not access TCB directly
 *
 * @note 字段顺序不能改！汇编按偏移量访问 / Field order must not change; asm accesses by offset
 *       新字段只能往尾部加 / New fields may only be appended
 */
struct te_32r_psc {
    void * volatile current;          /**< 当前线程 TCB；NULL = 主上下文 / Current thread; NULL = main context */
    uint32_t * volatile stack_base;   /**< 当前线程栈底（L1 检查用）/ Stack base for L1 check */
    uint32_t volatile saved_sp;       /**< 保存的 SP（汇编写 → C 读）/ Saved SP (asm write → C read) */
    uint32_t volatile target_sp;      /**< 目标 SP（C 写 → 汇编读）/ Target SP (C write → asm read) */
    uint32_t volatile main_sp;        /**< 主上下文 SP / Main context SP */
};

/** @brief psc 全局实例 / psc global instance (asm IMPORT) */
extern struct te_32r_psc te_32r_psc;

/** @name psc 字段偏移常量 / psc field offset constants (asm EQU/.equ) */
/** @{ */
#define TE_32R_PSC_CURRENT_OFFS    0u
#define TE_32R_PSC_STACK_BASE_OFFS 4u
#define TE_32R_PSC_SAVED_SP_OFFS   8u
#define TE_32R_PSC_TARGET_SP_OFFS  12u
#define TE_32R_PSC_MAIN_SP_OFFS    16u
/** @} */

/* ======================================================================
 * 编译期断言总入口 / Compile-time assert entry
 * ======================================================================
 *
 * 手法：负数组长度技巧（C90 兼容）/ Negative array size trick (C90 compatible)
 * 编号规则：A01~A99 / Numbering: A01~A99
 *   A0x  psc 布局锁 / psc layout locks
 *   A1x  移植配置闸 / port config gates
 *   A2x  线程配置闸 / thread config gates
 *   A3x  消息队列配置闸 / queue config gates
 * ====================================================================== */

/** @brief A01: psc 大小锁 / psc size lock */
typedef char _te_32r_assert_A01_psc_size[
    (sizeof(struct te_32r_psc) == 20u) ? 1 : -1];

/** @brief A10: callee-saved 数量下界 / callee-saved count floor (CM0 min = 4) */
typedef char _te_32r_assert_A10_callee_saved_floor[
    (PORT_CALLEE_SAVED_WORDS >= 4u) ? 1 : -1];

/** @brief A11: callee-saved 数量上界 / callee-saved count ceiling */
typedef char _te_32r_assert_A11_callee_saved_ceil[
    (PORT_CALLEE_SAVED_WORDS <= 26u) ? 1 : -1];

/** @brief A12: 金丝区深度下界 / guard words floor (0 disables L2) */
typedef char _te_32r_assert_A12_guard_words[
    (TE_32R_GUARD_WORDS >= 1u) ? 1 : -1];

/** @brief A20: 优先级级数合法范围 + 2 的幂 / Prio levels range + power-of-2 */
typedef char _te_32r_assert_A20_prio_levels[
    (TE_32R_THREAD_PRIO_LEVELS >= 2u && TE_32R_THREAD_PRIO_LEVELS <= 32u) ? 1 : -1];
typedef char _te_32r_assert_A20a_prio_is_pow2[
    ((TE_32R_THREAD_PRIO_LEVELS & (TE_32R_THREAD_PRIO_LEVELS - 1u)) == 0u) ? 1 : -1];

/** @brief A21: ISR 栈大小下界 / ISR stack size floor */
typedef char _te_32r_assert_A21_isr_stack_min[
    (TE_32R_ISR_STACK_WORDS >= 36u) ? 1 : -1];

/** @brief A22: 时间片量子上界 / Time slice ceiling (sanity gate) */
typedef char _te_32r_assert_A22_time_slice_ceil[
    (TE_32R_THREAD_TIME_SLICE <= 1000u) ? 1 : -1];

/** @brief A30: 队列容量合法范围 / Queue size range (uint8_t container) */
typedef char _te_32r_assert_A30_queue_size[
    (TASK_MSG_QUEUE_SIZE >= 1u && TASK_MSG_QUEUE_SIZE <= 255u) ? 1 : -1];

/** @brief A31: 单条消息最大字节数合法范围 / Message data size range (uint8_t len) */
typedef char _te_32r_assert_A31_msg_data_size[
    (TASK_MSG_DATA_SIZE >= 1u && TASK_MSG_DATA_SIZE <= 255u) ? 1 : -1];

#endif /* __TE_32R_PLATFORM_H__ */
