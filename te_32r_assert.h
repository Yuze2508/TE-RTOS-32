/**
 * @file te_32r_assert.h
 * @brief 编译期断言总入口 / Compile-time assert entry
 *
 * 手法：负数组长度技巧（C90 兼容）/ Negative array size trick (C90 compatible)
 * 配置错误编译即失败 / Misconfiguration fails the build
 *
 * 编号规则 / Numbering:
 *   A0x  psc 布局锁 / psc layout locks
 *   A1x  移植配置与后端能力位 / port config + backend capability bits
 *   A2x  线程配置与裁剪一致性 / thread config + culling consistency
 *   A3x  消息队列配置 / queue config
 */
#ifndef __TE_32R_ASSERT_H__
#define __TE_32R_ASSERT_H__

#include "te_32r_psc.h"
#include "te_32r_config.h"
#include "te_32r_port_config.h"

/**
 * @brief A01a~A01e: psc 逐字段偏移锁 / psc per-field offset locks
 *
 * 汇编按固定偏移访问 psc，此处逐字段锁定，任何布局变化都会编译失败
 * / Asm accesses psc at fixed offsets; each field is locked here so any
 *   layout change fails the build
 * @note 32 位目标下五个偏移依次为 0 / 4 / 8 / 12 / 16
 *       / On 32-bit targets the five offsets are 0 / 4 / 8 / 12 / 16
 */
typedef char _te_32r_assert_A01a_psc_current[
    (offsetof(struct te_32r_psc, current) == 0u) ? 1 : -1];
typedef char _te_32r_assert_A01b_psc_stack_base[
    (offsetof(struct te_32r_psc, stack_base) == 4u) ? 1 : -1];
typedef char _te_32r_assert_A01c_psc_saved_sp[
    (offsetof(struct te_32r_psc, saved_sp) == 8u) ? 1 : -1];
typedef char _te_32r_assert_A01d_psc_target_sp[
    (offsetof(struct te_32r_psc, target_sp) == 12u) ? 1 : -1];
typedef char _te_32r_assert_A01e_psc_main_sp[
    (offsetof(struct te_32r_psc, main_sp) == 16u) ? 1 : -1];

/** @brief A10: 软件帧字数上界 / Software frame ceiling */
typedef char _te_32r_assert_A10_sw_frame_ceil[
    (PORT_SW_FRAME_WORDS <= 26u) ? 1 : -1];

/** @brief A11: 硬件压帧字数上界 / Hardware frame ceiling */
typedef char _te_32r_assert_A11_hw_frame_ceil[
    (PORT_HW_FRAME_WORDS <= 26u) ? 1 : -1];

/** @brief A12: 金丝区深度下界 / guard words floor (0 disables L2) */
typedef char _te_32r_assert_A12_guard_words[
    (TE_32R_GUARD_WORDS >= 1u) ? 1 : -1];

/**
 * @brief A13: 两个压帧字数不可同时为 0 / The two frame sizes must not both be zero
 *
 * 都为 0 意味着既没有硬件帧也没有软件帧，切换时无处保存上下文
 * / Both zero means neither hardware nor software preserves context on a switch
 */
typedef char _te_32r_assert_A13_frame_not_empty[
    ((PORT_HW_FRAME_WORDS + PORT_SW_FRAME_WORDS) > 0u) ? 1 : -1];

/** @brief A14: 硬件压帧为 0 或至少 4 字 / Hardware frame is either 0 or at least 4 words */
typedef char _te_32r_assert_A14_hw_frame_quantum[
    ((PORT_HW_FRAME_WORDS == 0u) || (PORT_HW_FRAME_WORDS >= 4u)) ? 1 : -1];

/** @brief A15: 软件帧为 0 或至少 4 字 / Software frame is either 0 or at least 4 words */
typedef char _te_32r_assert_A15_sw_frame_quantum[
    ((PORT_SW_FRAME_WORDS == 0u) || (PORT_SW_FRAME_WORDS >= 4u)) ? 1 : -1];

/** @brief A17: 栈溢出检测层级合法范围 / Guard level range */
typedef char _te_32r_assert_A17_guard_level[
    (TE_32R_GUARD_LEVEL >= 1u && TE_32R_GUARD_LEVEL <= 3u) ? 1 : -1];

/** @brief A20: 优先级级数合法范围 + 2 的幂 / Prio levels range + power-of-2 */
typedef char _te_32r_assert_A20_prio_levels[
    (TE_32R_THREAD_PRIO_LEVELS >= 2u && TE_32R_THREAD_PRIO_LEVELS <= 32u) ? 1 : -1];
typedef char _te_32r_assert_A20a_prio_is_pow2[
    ((TE_32R_THREAD_PRIO_LEVELS & (TE_32R_THREAD_PRIO_LEVELS - 1u)) == 0u) ? 1 : -1];

/**
 * @brief A21: ISR 栈大小下界 / ISR stack size floor
 *
 * 下界由移植配置派生（金丝 + 两帧 + 调度余量），用户可在其上按中断嵌套深度加大
 * / The floor is derived from the port config (guard + both frames + dispatch margin);
 *   users may raise it further per their worst-case nesting
 * 仅在后端提供中断专用栈时成立；无专用栈的后端不参与编译
 * / Only meaningful when the backend provides a dedicated ISR stack;
 *   backends without one skip this assert
 */
#if PORT_HAS_DUAL_STACK
typedef char _te_32r_assert_A21_isr_stack_min[
    (TE_32R_ISR_STACK_WORDS >= TE_32R_ISR_STACK_MIN_WORDS) ? 1 : -1];
#endif

/** @brief A22: 时间片量子上界 / Time slice ceiling (sanity gate) */
typedef char _te_32r_assert_A22_time_slice_ceil[
    (TE_32R_THREAD_TIME_SLICE <= 1000u) ? 1 : -1];

/** @brief A23: 优先级继承依赖互斥锁 / PI requires mutex module */
#if TE_32R_USE_MUTEX_PI
typedef char _te_32r_assert_A23_pi_needs_mutex[
    (TE_32R_USE_MUTEX == 1u) ? 1 : -1];
#endif

/** @brief A24: 裁剪档位合法范围 / Profile range */
typedef char _te_32r_assert_A24_profile[
    (TE_32R_PROFILE >= TE_32R_PROFILE_MIN && TE_32R_PROFILE <= TE_32R_PROFILE_FULL) ? 1 : -1];

/** @brief A30: 队列容量合法范围 / Queue size range (uint8_t container) */
#if TE_32R_USE_MSGQ
typedef char _te_32r_assert_A30_queue_size[
    (TASK_MSG_QUEUE_SIZE >= 1u && TASK_MSG_QUEUE_SIZE <= 255u) ? 1 : -1];

/** @brief A31: 单条消息最大字节数合法范围 / Message data size range (uint8_t len) */
typedef char _te_32r_assert_A31_msg_data_size[
    (TASK_MSG_DATA_SIZE >= 1u && TASK_MSG_DATA_SIZE <= 255u) ? 1 : -1];
#endif

#endif /* __TE_32R_ASSERT_H__ */
