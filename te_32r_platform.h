/**
 * @file te_32r_platform.h
 * @brief 平台聚合头 / Platform aggregate header
 *
 * 兼容旧引用：内部代码包含本文件即获得全部平台定义
 * / Backward-compatible: internal code including this file gets everything
 *
 * 实际内容已拆分 / Actual content split into:
 *   te_32r_psc.h     psc 布局与偏移 / psc layout and offsets
 *   te_32r_assert.h  编译期断言 / compile-time asserts
 *   te_32r_port_config.h  芯片头 + 移植配置 + 能力位 / chip header + port config + capability bits
 */
#ifndef __TE_32R_PLATFORM_H__
#define __TE_32R_PLATFORM_H__

#include "te_32r_config.h"
#include "te_32r_port_config.h"
#include "te_32r_psc.h"
#include "te_32r_assert.h"

#endif /* __TE_32R_PLATFORM_H__ */
