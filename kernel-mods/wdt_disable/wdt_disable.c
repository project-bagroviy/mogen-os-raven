/* SPDX-License-Identifier: GPL-2.0-or-later */
// wdt_disable.c — MOGEN OS: отключение APC Watchdog через EL3 SMC.
//
// РЕВЕРС exynos-pd_el3.ko (rmw_priv_reg):
//   SMC function ID (x0) = 0x82000504
//   x1 = адрес защищённого регистра (pmu_base + offset)
//   x2 = операция: 1=set, 2=read-modify-write, (3=get)
//   x3 = маска
//   x4 = значение
//
// Регистры (реверс s3c2410_wdt.ko, drv_data_gs101_cl0/cl1):
//   PMU база 0x17460000
//   CL0 mask_reset +0x1244 bit2, cnt_en +0x1220 bit8
//   CL1 mask_reset +0x1444 bit2, cnt_en +0x1420 bit7
//
// Прямой ioremap+writel опасен: TZASC может закрыть PMU из Non-Secure.
// Поэтому используем SMC — тот же путь, что и стоковый драйвер.
#include <linux/module.h>
#include <linux/kernel.h>
#include <linux/arm-smccc.h>

#define SMC_RMW_PRIV_REG   0x82000504UL

#define PMU_BASE           0x17460000

#define CL0_MASK_RESET     (PMU_BASE + 0x1244)
#define CL1_MASK_RESET     (PMU_BASE + 0x1444)
#define CL0_CNT_EN         (PMU_BASE + 0x1220)
#define CL1_CNT_EN         (PMU_BASE + 0x1420)

#define MASK_BIT           2
#define CL0_CNT_BIT        8
#define CL1_CNT_BIT        7

/* RMW через EL3: вернуть результат SMC */
static u32 priv_rmw(u32 addr, u32 mask, u32 val)
{
    struct arm_smccc_res res;
    arm_smccc_smc(SMC_RMW_PRIV_REG, addr, 2, mask, val, 0, 0, 0, &res);
    return (u32)res.a0;
}

static int __init wdt_disable_init(void)
{
    u32 r0, r1, r2, r3;

    pr_info("wdt_disable: MOGEN OS — EL3 SMC path (id=0x%lx)\n", SMC_RMW_PRIV_REG);

    /* 1. Маскируем reset: ставим BIT(2) в CLUSTERx_NONCPU_INT_EN */
    r0 = priv_rmw(CL0_MASK_RESET, (1u << MASK_BIT), (1u << MASK_BIT));
    r1 = priv_rmw(CL1_MASK_RESET, (1u << MASK_BIT), (1u << MASK_BIT));
    pr_info("wdt_disable: mask_reset CL0 rc=0x%x CL1 rc=0x%x\n", r0, r1);

    /* 2. Гасим счётчики: сбрасываем cnt_en_bit */
    r2 = priv_rmw(CL0_CNT_EN, (1u << CL0_CNT_BIT), 0);
    r3 = priv_rmw(CL1_CNT_EN, (1u << CL1_CNT_BIT), 0);
    pr_info("wdt_disable: cnt_en CL0 rc=0x%x CL1 rc=0x%x\n", r2, r3);

    pr_info("wdt_disable: DONE — APC WDT masked via EL3\n");
    return 0;
}

static void __exit wdt_disable_exit(void)
{
    pr_info("wdt_disable: exit\n");
}

module_init(wdt_disable_init);
module_exit(wdt_disable_exit);
MODULE_LICENSE("GPL");
MODULE_DESCRIPTION("MOGEN OS: disable APC watchdog via EL3 SMC");
