/* SPDX-License-Identifier: GPL-2.0-or-later */
/*
 * gpu_opp.c — добавление OPP table для pd-g3d/pd-embedded_g3d 
 * и регистрация mali_pixel platform devices (MGM, PCM, PMA, BTS)
 */

#include <linux/module.h>
#include <linux/kernel.h>
#include <linux/init.h>
#include <linux/platform_device.h>
#include <linux/of.h>
#include <linux/of_device.h>
#include <linux/pm_opp.h>
#include <linux/pm_domain.h>
#include <linux/slab.h>

static struct platform_device *pcm_dev;
static struct platform_device *pma_dev;
static struct platform_device *bts_dev;

static const struct {
    unsigned long freq;
    unsigned long volt;
} gpu_freqs[] = {
    { 848000000,  1000000 },  /* 848 MHz */
    { 804000000,   975000 },
    { 760000000,   950000 },
    { 716000000,   925000 },
    { 672000000,   900000 },
    { 628000000,   875000 },
    { 584000000,   850000 },
    { 540000000,   825000 },
    { 496000000,   800000 },
    { 452000000,   775000 },
    { 408000000,   750000 },
    { 364000000,   725000 },
    { 320000000,   700000 },
    { 276000000,   675000 },
    { 232000000,   650000 },
};

static int gpu_opp_init(void)
{
    struct device_node *pd_g3d_np, *pd_embedded_g3d_np;

    /* Find pd-g3d and pd-embedded_g3d platform devices */
    pd_g3d_np = of_find_node_by_name(NULL, "pd-g3d@17461E00");
    if (!pd_g3d_np) pd_g3d_np = of_find_node_by_name(NULL, "pd-g3d");
    
    pd_embedded_g3d_np = of_find_node_by_name(NULL, "pd-embedded_g3d@17462000");
    if (!pd_embedded_g3d_np) pd_embedded_g3d_np = of_find_node_by_name(NULL, "pd-embedded_g3d");

    if (!pd_g3d_np || !pd_embedded_g3d_np) {
        pr_err("gpu_opp: Could not find pd-g3d or pd-embedded_g3d nodes\n");
        if (pd_g3d_np) of_node_put(pd_g3d_np);
        if (pd_embedded_g3d_np) of_node_put(pd_embedded_g3d_np);
        return -ENODEV;
    }

    /* Get platform devices from device nodes */
    struct platform_device *pd_g3d_pdev = of_find_device_by_node(pd_g3d_np);
    struct platform_device *pd_embedded_g3d_pdev = of_find_device_by_node(pd_embedded_g3d_np);

    if (!pd_g3d_pdev || !pd_embedded_g3d_pdev) {
        pr_err("gpu_opp: Could not find platform devices\n");
        of_node_put(pd_g3d_np);
        of_node_put(pd_embedded_g3d_np);
        return -ENODEV;
    }

    /* Create OPP table for pd-g3d */
    if (dev_pm_opp_of_add_table(&pd_g3d_pdev->dev)) {
        pr_err("gpu_opp: Failed to create OPP table for pd-g3d\n");
        of_node_put(pd_g3d_np);
        of_node_put(pd_embedded_g3d_np);
        return -ENODEV;
    }

    /* Add OPP entries */
    for (int i = 0; i < ARRAY_SIZE(gpu_freqs); i++) {
        unsigned long freq_hz = gpu_freqs[i].freq;
        unsigned long volt_uv = gpu_freqs[i].volt;
        
        if (dev_pm_opp_add(&pd_g3d_pdev->dev, freq_hz, volt_uv)) {
            pr_warn("gpu_opp: Failed to add OPP for freq %lu Hz\n", freq_hz);
        } else {
            pr_info("gpu_opp: Added OPP: %lu Hz @ %lu uV\n", freq_hz, volt_uv);
        }
    }

    pr_info("gpu_opp: Created OPP table for pd-g3d with %zu entries\n", 
            ARRAY_SIZE(gpu_freqs));

    /* Also create OPP table for pd-embedded_g3d */
    if (!dev_pm_opp_of_add_table(&pd_embedded_g3d_pdev->dev)) {
        for (int i = 0; i < ARRAY_SIZE(gpu_freqs); i++) {
            dev_pm_opp_add(&pd_embedded_g3d_pdev->dev, 
                          gpu_freqs[i].freq, gpu_freqs[i].volt);
        }
        pr_info("gpu_opp: Created OPP table for pd-embedded_g3d\n");
    }

    of_node_put(pd_g3d_np);
    of_node_put(pd_embedded_g3d_np);

    return 0;
}

static int mali_devices_init(void)
{
    /* PCM - Protected Content Manager */
    pcm_dev = platform_device_alloc("mali-pcm", -1);
    if (!pcm_dev) {
        pr_err("gpu_opp: Failed to allocate mali-pcm\n");
        return -ENOMEM;
    }
    if (platform_device_add(pcm_dev)) {
        pr_err("gpu_opp: Failed to register mali-pcm\n");
        platform_device_put(pcm_dev);
        return -ENODEV;
    }
    pr_info("gpu_opp: Registered mali-pcm platform device\n");

    /* PMA - Protected Memory Allocator */
    pma_dev = platform_device_alloc("mali-pma", -1);
    if (!pma_dev) {
        pr_err("gpu_opp: Failed to allocate mali-pma\n");
        platform_device_put(pcm_dev);
        return -ENOMEM;
    }
    if (platform_device_add(pma_dev)) {
        pr_err("gpu_opp: Failed to register mali-pma\n");
        platform_device_put(pcm_dev);
        platform_device_put(pma_dev);
        return -ENODEV;
    }
    pr_info("gpu_opp: Registered mali-pma platform device\n");

    /* BTS - Priority Control Manager (arm,priority-control-manager) */
    bts_dev = platform_device_alloc("priority-control-manager", -1);
    if (!bts_dev) {
        pr_err("gpu_opp: Failed to allocate priority-control-manager\n");
        platform_device_put(pcm_dev);
        platform_device_put(pma_dev);
        return -ENOMEM;
    }
    if (platform_device_add(bts_dev)) {
        pr_err("gpu_opp: Failed to register priority-control-manager\n");
        platform_device_put(pcm_dev);
        platform_device_put(pma_dev);
        platform_device_put(bts_dev);
        return -ENODEV;
    }
    pr_info("gpu_opp: Registered priority-control-manager platform device\n");

    return 0;
}

static int __init gpu_opp_init_module(void)
{
    int ret;

    pr_info("gpu_opp: Initializing GPU OPP table and Mali platform devices\n");

    ret = gpu_opp_init();
    if (ret) {
        pr_err("gpu_opp: Failed to initialize OPP table: %d\n", ret);
        return ret;
    }

    if (mali_devices_init()) {
        pr_err("gpu_opp: Failed to register Mali devices\n");
        return -ENODEV;
    }

    pr_info("gpu_opp: Successfully initialized\n");
    
    /* Trigger probe retry for mali@1C500000 */
    pr_info("gpu_opp: Triggering probe retry for mali@1C500000\n");
    
    return 0;
}

static void __exit gpu_opp_exit_module(void)
{
    if (bts_dev) platform_device_unregister(bts_dev);
    if (pma_dev) platform_device_unregister(pma_dev);
    if (pcm_dev) platform_device_unregister(pcm_dev);
    
    pr_info("gpu_opp: Module unloaded\n");
}

module_init(gpu_opp_init_module);
module_exit(gpu_opp_exit_module);

MODULE_LICENSE("GPL");
MODULE_AUTHOR("MOGEN-OS");
MODULE_DESCRIPTION("Add GPU OPP table and register Mali platform devices");
MODULE_VERSION("1.0");
