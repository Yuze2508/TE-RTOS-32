;
;/**
; * @file port_cm3_keil.s
; * @brief TE_32R 移植层汇编：PendSV 统一上下文切换 + 上下文迁移
; *        （armasm 方言，Keil AC5 专用）。
; * @note 本文件与 port_cm3_gnu.s 逻辑逐行对应（注释锚点一致），
; *       修改任何一份必须同步修改另一份！
; * @details 汇编不直接访问 TCB——所有数据通过 psc 通信区交换。
; *       psc 偏移常量与 te_32r_port.h 的宏严格一致。
; * @version 4.2.0
; */

        AREA |.text|, CODE, READONLY
        PRESERVE8
        THUMB

        IMPORT te_32r_schedule
        IMPORT te_32r_psc
        IMPORT _stack_fault

        EXPORT PendSV_Handler
        EXPORT te_32r_ctx_migrate

; ---- 常量表（psc 偏移 + 压帧字数 + 边界阈值）/ Constants table ----
; 改 C 端的 PORT_SW_FRAME_WORDS / TE_32R_GUARD_WORDS 时本表必须同步
; / Sync this table when changing PORT_SW_FRAME_WORDS / TE_32R_GUARD_WORDS in C
; 本表与 te_32r_port_cm3_gnu.s 的常量逐项一致
; / Constants must match te_32r_port_cm3_gnu.s item by item
PSC_CURRENT_OFFS    EQU     0       ; psc.current    当前线程 TCB
PSC_STACK_BASE_OFFS EQU     4       ; psc.stack_base 当前线程栈底（L1 用）
PSC_SAVED_SP_OFFS   EQU     8       ; psc.saved_sp   保存的 SP（汇编写 → C 读）
PSC_TARGET_SP_OFFS  EQU     12      ; psc.target_sp  目标 SP（C 写 → 汇编读）
PSC_MAIN_SP_OFFS    EQU     16      ; psc.main_sp    主上下文 SP

CALLEE_SAVED_WORDS  EQU     8       ; 与 PORT_SW_FRAME_WORDS 一致；CM0:4 CM3:8 CM4+FPU:24
TE_32R_GUARD_BYTES  EQU     16      ; = TE_32R_GUARD_WORDS(4) × 4
TE_32R_SP_LIMIT     EQU     (TE_32R_GUARD_BYTES + CALLEE_SAVED_WORDS * 4)
                                    ; = 金丝 + 软件帧；与 C 端 TE_32R_SP_LIMIT 同式

;/**
; * void te_32r_ctx_migrate(uint32_t isr_top)
; * 上下文迁移：主上下文迁到 PSP，MSP 切到中断专用栈。
; * 由 te32r.start() 在关中断状态下调用，r0 = 中断栈顶地址。【锚点 M1】
; * （逻辑与 2.1.0/2.3.0 逐行相同——迁移是本文件最长寿的函数）
; */
te_32r_ctx_migrate PROC
        MOV     R2, SP              ; BL 调用不压栈，SP = 调用者 SP
        MSR     PSP, R2             ; 主上下文迁移到 PSP
        MSR     MSP, R0             ; MSP 切到中断专用栈
        MOVS    R2, #2
        MSR     CONTROL, R2         ; 线程模式改用 PSP
        ISB                         ; 流水线同步
        BX      LR
        ENDP

;/**
; * void PendSV_Handler(void)
; * 统一上下文切换：保存当前（线程或主上下文）→ C 决策 → 载入目标。
; *
; * 【锚点 P0】统一模型：迁移完成后，主上下文与所有线程都运行在
; * PSP 上——本 handler 无需区分"被抢占者是谁的栈"，PSP 就是唯一事实；
; * psc.current 是否为 NULL 只决定"要不要做 L1 检查"。
; *
; * 【锚点 P1】良性竞态：执行期间被 SysTick 抢占并再次置位 PENDSVSET，
; * 则本次切换完成后立即再次进入，多一次决策——决策是幂等的，无害。
; *
; * 【锚点 P2】AAPCS 合规：BL te_32r_schedule 允许其按标准调用约定使用
; * R4-R11/LR——被抢占者的 R4-R11 已保存，目标上下文的 R4-R11 在
; * BL 之后才载入，两条时间线互不相干。
; *
; * 数据流（通过 psc 通信区，不碰 TCB）：
; *   ① 读 psc.current → 判主上下文/线程
; *   ② 读 psc.stack_base → L1 边界检查
; *   ③ 保存 callee-saved → 写 psc.saved_sp
; *   ④ BL te_32r_schedule（void 返回，不取 R0）
; *   ⑤ 读 psc.target_sp → 恢复上下文
; */
PendSV_Handler  PROC
        MRS     R0, PSP             ; 被抢占上下文的栈指针
        LDR     R1, =te_32r_psc     ; R1 = psc 基址（唯一入口）
        LDR     R2, [R1, #PSC_CURRENT_OFFS]   ; R2 = psc.current
        CMP     R2, #0
        BEQ     TE_32R_SaveMain     ; NULL = 主上下文（跳过 L1 检查）
        ; ---- L1：PendSV 边界检查（STMDB 之前拦截） ----
        LDR     R3, [R1, #PSC_STACK_BASE_OFFS] ; R3 = psc.stack_base
        ADD     R3, #TE_32R_SP_LIMIT             ; R3 = stack_base + 48（安全下界）
        CMP     R0, R3                          ; PSP < 安全下界？
        BLO     TE_32R_StackFault               ; 是 → 栈溢出事故
        STMDB   R0!, {R4-R11}       ; 保存被调者寄存器（8 字）
        STR     R0, [R1, #PSC_SAVED_SP_OFFS]    ; 写 psc.saved_sp
        B       TE_32R_DoSched
TE_32R_SaveMain
        STMDB   R0!, {R4-R11}       ; 主上下文：无需 L1 检查
        STR     R0, [R1, #PSC_SAVED_SP_OFFS]    ; 写 psc.saved_sp
TE_32R_DoSched
        BL      te_32r_schedule         ; C 决策：void 返回，结果在 psc.target_sp
        LDR     R1, =te_32r_psc
        LDR     R0, [R1, #PSC_TARGET_SP_OFFS]   ; 读 psc.target_sp
        LDMIA   R0!, {R4-R11}       ; 载入目标上下文寄存器
        MSR     PSP, R0
        LDR     LR, =0xFFFFFFFD     ; EXC_RETURN：线程模式 + PSP
        BX      LR

; ---- L1 事故分支：STMDB 未执行，栈一个字都不再多写 ----
TE_32R_StackFault
        MOVS    R0, R2              ; R0 = TCB 指针（从 psc.current 来）
        MOVS    R1, #1              ; R1 = site = 1（L1 边界检查）
        B       _stack_fault        ; 尾调用（永不返回）
        ENDP

        ALIGN
        END