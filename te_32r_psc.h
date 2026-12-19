/**
 * @file te_32r_psc.h
 * @brief 上下文切换通信区（psc）/ Context switch communication area (psc)
 *
 * 汇编与 C 之间唯一的数据通道 / Sole data channel between asm and C
 * 汇编不直接访问 TCB / Asm never touches TCB directly
 *
 * @note 字段顺序不能改！汇编按偏移量访问 / Field order must not change; asm accesses by offset
 *       新字段只能往尾部加 / New fields may only be appended
 */
#ifndef __TE_32R_PSC_H__
#define __TE_32R_PSC_H__

#include <stdint.h>
#include <stddef.h>

struct te_32r_psc {
    void * volatile current;          /**< 当前线程 TCB；NULL = 主上下文 / Current thread; NULL = main context */
    uint32_t * volatile stack_base;   /**< 当前线程栈底（L1 检查用）/ Stack base for L1 check */
    uintptr_t volatile saved_sp;      /**< 保存的 SP（汇编写 → C 读）/ Saved SP (asm write → C read) */
    uintptr_t volatile target_sp;     /**< 目标 SP（C 写 → 汇编读）/ Target SP (C write → asm read) */
    uintptr_t volatile main_sp;       /**< 主上下文 SP / Main context SP */
};

/** @brief psc 全局实例 / psc global instance (asm IMPORT) */
extern struct te_32r_psc te_32r_psc;

/**
 * @brief psc 字段偏移 / psc field offsets (asm EQU/.equ)
 *
 * 由结构体布局直接计算，不再手写数字；汇编端常量由 A01a~A01e 编译期锁死
 * / Derived from the struct layout instead of hand-written numbers;
 *   the asm-side constants are locked by compile-time asserts A01a~A01e
 */
/** @{ */
#define TE_32R_PSC_CURRENT_OFFS    ((uint32_t)offsetof(struct te_32r_psc, current))
#define TE_32R_PSC_STACK_BASE_OFFS ((uint32_t)offsetof(struct te_32r_psc, stack_base))
#define TE_32R_PSC_SAVED_SP_OFFS   ((uint32_t)offsetof(struct te_32r_psc, saved_sp))
#define TE_32R_PSC_TARGET_SP_OFFS  ((uint32_t)offsetof(struct te_32r_psc, target_sp))
#define TE_32R_PSC_MAIN_SP_OFFS    ((uint32_t)offsetof(struct te_32r_psc, main_sp))
/** @} */

#endif /* __TE_32R_PSC_H__ */
