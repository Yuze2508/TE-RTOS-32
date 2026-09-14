@/**
@ * @file port_cm3_gnu.s
@ * @brief TE_32R 移植层汇编：PendSV 统一上下文切换 + 上下文迁移
@ *        （GNU 语法，适用于 arm-none-eabi-gcc / armclang(AC6)）。
@ * @note 与 port_cm3_keil.s 逻辑逐行对应（注释锚点一致），
@ *       修改任何一份必须同步修改另一份！
@ * @details 汇编不直接访问 TCB——所有数据通过 psc 通信区交换。
@ *       psc 偏移常量与 te_32r_port.h 的宏严格一致。
@ * @version 4.2.0
@ */
        .syntax unified
        .cpu cortex-m3
        .thumb

        .extern te_32r_schedule
        .extern te_32r_psc
        .extern _stack_fault

        .global PendSV_Handler
        .global te_32r_ctx_migrate

        .section .text, "ax"

@ ---- psc 通信区字段偏移（与 te_32r_port.h 宏严格一致） ----
        .equ PSC_CURRENT_OFFS, 0       @ psc.current   当前线程 TCB
        .equ PSC_STACK_BASE_OFFS, 4    @ psc.stack_base 当前线程栈底（L1 用）
        .equ PSC_SAVED_SP_OFFS, 8      @ psc.saved_sp   保存的 SP（汇编写 → C 读）
        .equ PSC_TARGET_SP_OFFS, 12    @ psc.target_sp  目标 SP（C 写 → 汇编读）
        .equ PSC_MAIN_SP_OFFS, 16      @ psc.main_sp    主上下文 SP

@ ---- 架构定制区：移植者只需改这一个数字 ----
@ ★ 改此值后必须同步修改 te_32r_port_config.h 中 PORT_CALLEE_SAVED_WORDS
        .equ CALLEE_SAVED_WORDS, 8       @ CM0:4  CM3:8  CM4+FPU:24

@ ---- 自动计算区：移植者不要修改 ----
        .equ TE_32R_GUARD_BYTES, 16      @ = TE_32R_GUARD_WORDS(4) × 4  ★ 改金丝深度后必须同步改 te_32r_port_config.h
        .equ TE_32R_SP_LIMIT, (TE_32R_GUARD_BYTES + CALLEE_SAVED_WORDS * 4)
                                    @ ★ C 端 TE_32R_SP_LIMIT 必须与此值一致

@/** 【锚点 M1】语义与 armasm 版完全相同。 */
        .thumb_func
te_32r_ctx_migrate:
        MOV     R2, SP
        MSR     PSP, R2
        MSR     MSP, R0
        MOVS    R2, #2
        MSR     CONTROL, R2
        ISB
        BX      LR

@/** 【锚点 P0/P1/P2】说明与 armasm 版完全相同，勿在此处"修复"。
@ * 数据流（通过 psc 通信区，不碰 TCB）：
@ *   ① 读 psc.current → 判主上下文/线程
@ *   ② 读 psc.stack_base → L1 边界检查
@ *   ③ 保存 callee-saved → 写 psc.saved_sp
@ *   ④ BL te_32r_schedule（void 返回，不取 R0）
@ *   ⑤ 读 psc.target_sp → 恢复上下文
@ */
        .thumb_func
PendSV_Handler:
        MRS     R0, PSP
        LDR     R1, =te_32r_psc
        LDR     R2, [R1, #PSC_CURRENT_OFFS]
        CMP     R2, #0
        BEQ     TE_32R_SaveMain
        @ ---- L1：PendSV 边界检查（STMDB 之前拦截） ----
        LDR     R3, [R1, #PSC_STACK_BASE_OFFS]
        ADD     R3, #TE_32R_SP_LIMIT
        CMP     R0, R3
        BLO     TE_32R_StackFault
        STMDB   R0!, {R4-R11}
        STR     R0, [R1, #PSC_SAVED_SP_OFFS]
        B       TE_32R_DoSched
TE_32R_SaveMain:
        STMDB   R0!, {R4-R11}
        STR     R0, [R1, #PSC_SAVED_SP_OFFS]
TE_32R_DoSched:
        BL      te_32r_schedule
        LDR     R1, =te_32r_psc
        LDR     R0, [R1, #PSC_TARGET_SP_OFFS]
        LDMIA   R0!, {R4-R11}
        MSR     PSP, R0
        LDR     LR, =0xFFFFFFFD
        BX      LR

@ ---- L1 事故分支：STMDB 未执行，栈一个字都不再多写 ----
TE_32R_StackFault:
        MOVS    R0, R2
        MOVS    R1, #1
        B       _stack_fault

        .ltorg                  @ 文字池显式落位
        .balign 4               @ 绕开两种汇编器 align 语义差异的经典坑