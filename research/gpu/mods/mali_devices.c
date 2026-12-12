/* SPDX-License-Identifier: GPL-2.0-or-later */
/*
 * mali_devices.c — регистрирует недостающие platform devices для Mali GPU.
 *
 * ПОЧЕМУ ПРОШЛАЯ ВЕРСИЯ ВАЛИЛА СИСТЕМУ (v1.0, v2.0):
 *   platform_device_alloc("mali-mgm", -1) создаёт устройство с именем,
 *   но БЕЗ of_node и БЕЗ compatible. Драйвер mali-mgm из mali_pixel.ko
 *   ищет по compatible:
 *       alias=of:N*T*Carm,physical-memory-group-manager
 *   Значит устройство должно нести of_node с compatible-строкой.
 *   Без него platform_device_add уходит в бесконечный retry/деферрал,
 *   и загрузка модуля вешает систему (USB отваливается, ребут).
 *
 * ЧТО ДЕЛАЕМ (v3.0):
 *   создаём of_node с правильным compatible для каждого устройства:
 *       mali-mgm  -> arm,physical-memory-group-manager
 *       mali-pma  -> arm,mali-pma
 *       mali-pcm  -> arm,priority-control-manager  (НЕ нужен, уже есть)
 *
 * Проверено на устройстве 07.12.2026:
 *   /sys/bus/platform/devices/priority-control-manager уже существует
 *   и привязан к драйверу mali-pcm. Повторно не создаём.
 */

#include <linux/module.h>
#include <linux/kernel.h>
#include <linux/init.h>
#include <linux/platform_device.h>
#include <linux/of.h>
#include <linux/slab.h>
#include <linux/err.h>

struct mdev {
	const char *name;
	const char *compat;
	struct platform_device *pdev;
};

static struct mdev devs[] = {
	{ "mali-mgm", "arm,physical-memory-group-manager", NULL },
};
#define NDEVS ARRAY_SIZE(devs)

static int __init add_with_compat(struct mdev *d)
{
	struct device_node *np;
	struct property *prop;
	struct platform_device *pdev;
	const char *comps[2];
	int ret;

	/* если узел уже есть — не создаём повторно */
	np = of_find_compatible_node(NULL, NULL, d->compat);
	if (np) {
		pr_info("mali_devices: %s already exists, skip\n", d->name);
		of_node_put(np);
		return 0;
	}

	pdev = platform_device_alloc(d->name, -1);
	if (!pdev)
		return -ENOMEM;

	/* создаём of_node с настоящим свойством compatible */
	np = kzalloc(sizeof(*np), GFP_KERNEL);
	if (!np) {
		platform_device_put(pdev);
		return -ENOMEM;
	}

	np->name = kstrdup(d->name, GFP_KERNEL);
	np->full_name = kstrdup(d->name, GFP_KERNEL);

	prop = kzalloc(sizeof(*prop), GFP_KERNEL);
	comps[0] = d->compat;
	comps[1] = NULL;

	if (np->name && np->full_name && prop) {
		prop->name = kstrdup("compatible", GFP_KERNEL);
		prop->length = strlen(d->compat) + 1;
		prop->value = kmemdup(d->compat, prop->length, GFP_KERNEL);
		np->properties = prop;
	}

	pdev->dev.of_node = np;

	ret = platform_device_add(pdev);
	if (ret) {
		pr_err("mali_devices: add %s failed: %d\n", d->name, ret);
		pdev->dev.of_node = NULL;
		platform_device_put(pdev);
		return ret;
	}

	d->pdev = pdev;
	pr_info("mali_devices: %s added with compatible=%s\n", d->name, d->compat);
	return 0;
}

static int __init mali_devices_init(void)
{
	int i, ok = 0;

	pr_info("mali_devices: v3.0 starting\n");

	for (i = 0; i < NDEVS; i++) {
		if (add_with_compat(&devs[i]) == 0)
			ok++;
	}

	pr_info("mali_devices: %d/%d done\n", ok, (int)NDEVS);
	return ok ? 0 : -ENODEV;
}

static void __exit mali_devices_exit(void)
{
	int i;
	for (i = 0; i < NDEVS; i++)
		if (devs[i].pdev)
			platform_device_unregister(devs[i].pdev);
	pr_info("mali_devices: removed\n");
}

module_init(mali_devices_init);
module_exit(mali_devices_exit);

MODULE_LICENSE("GPL");
MODULE_AUTHOR("MOGEN-OS");
MODULE_DESCRIPTION("Register missing Mali platform devices with compatible nodes");
MODULE_VERSION("3.0");
