/* SPDX-License-Identifier: GPL-2.0-or-later */
/*
 * gpu_opp.c — создаёт OPP-таблицу для GPU Mali-G78 на Pixel 6 Pro (GS101).
 *
 * ПРИЧИНА ОШИБКИ «OPP table not found (-19)»:
 *   mali_kbase при probe вызывает dev_pm_opp_of_add_table(&pdev->dev) —
 *   это парсер DT, он ищет свойство operating-points-v2 у устройства mali.
 *   В DT GS101 этого свойства НЕТ. Есть только вендорская таблица
 *   gpu_dvfs_table_v2, которую ядро не понимает как OPP.
 *   Поэтому таблица не создаётся, mali_kbase получает -ENODEV и уходит
 *   в deferred probe.
 *
 * ЧТО ДЕЛАЕМ:
 *   создаём OPP-таблицу вручную для устройства 1c500000.mali через
 *   dev_pm_opp_add(dev, freq, uV) — эта функция экспортирована ядром.
 *   Частоты берём из DT-свойства gpu_dvfs_table_v2 того же узла, чтобы
 *   не выдумывать значения.
 *
 * ФОРМАТ gpu_dvfs_table_v2 (из /proc/device-tree/mali@1C500000/):
 *   gpu_dvfs_table_size_v2: 0000000c 0000000a   -> 12 строк x 10 слов
 *   каждая строка (u32): freq_hz, volt_uV, ...   (первые два поля)
 *
 * Версия 4.0
 */

#include <linux/module.h>
#include <linux/kernel.h>
#include <linux/init.h>
#include <linux/platform_device.h>
#include <linux/of.h>
#include <linux/of_platform.h>
#include <linux/pm_opp.h>
#include <linux/slab.h>

#define MALI_PDEV_NAME "1c500000.mali"
#define DT_PROP        "gpu_dvfs_table_v2"
#define ROW_WORDS      10

static struct platform_device *mali_pdev;
static bool opp_added;

static int __init gpu_opp_init(void)
{
	struct device_node *np;
	struct device *dev;
	const __be32 *tab;
	int len, rows, i, added = 0;
	u32 words_per_row = ROW_WORDS;

	pr_info("gpu_opp: v4.0 start\n");

	np = of_find_node_by_path("/mali@1C500000");
	if (!np) {
		pr_err("gpu_opp: DT node not found\n");
		return -ENODEV;
	}

	mali_pdev = of_find_device_by_node(np);
	if (!mali_pdev) {
		pr_err("gpu_opp: platform device not found\n");
		of_node_put(np);
		return -ENODEV;
	}
	dev = &mali_pdev->dev;
	if (!np) {
		pr_err("gpu_opp: no of_node\n");
		return -ENODEV;
	}

	tab = of_get_property(np, DT_PROP, &len);
	if (!tab) {
		pr_err("gpu_opp: DT property %s not found\n", DT_PROP);
		return -ENODEV;
	}

	rows = len / (4 * words_per_row);
	pr_info("gpu_opp: %s = %d bytes, %d rows x %u words\n",
		DT_PROP, len, rows, words_per_row);

	if (rows <= 0) {
		pr_err("gpu_opp: bad table size\n");
		return -EINVAL;
	}

	/* строки идут с шагом words_per_row: freq, volt, ... */
	for (i = 0; i < rows; i++) {
		u32 freq = be32_to_cpu(tab[i * words_per_row + 0]);
		u32 volt = be32_to_cpu(tab[i * words_per_row + 1]);

		if (!freq || !volt) {
			pr_warn("gpu_opp: row %d empty (freq=%u volt=%u), stop\n", i, freq, volt);
			break;
		}

		if (dev_pm_opp_add(dev, freq, volt)) {
			pr_warn("gpu_opp: add %u Hz @ %u uV failed\n", freq, volt);
		} else {
			pr_info("gpu_opp: + %u Hz @ %u uV\n", freq, volt);
			added++;
		}
	}

	if (!added) {
		pr_err("gpu_opp: no OPP entries added\n");
		return -ENODEV;
	}

	opp_added = true;
	pr_info("gpu_opp: OPP table created, %d entries\n", added);
	return 0;
}

static void __exit gpu_opp_exit(void)
{
	/* dev_pm_opp_remove_all_dynamic не экспортирован в этом ядре —
	 * при выгрузке модуля OPP-записи остаются, это безопасно:
	 * они привязаны к устройству mali и умрут с ним при перезагрузке.
	 */
	pr_info("gpu_opp: exit (OPP entries left on device)\n");
}

module_init(gpu_opp_init);
module_exit(gpu_opp_exit);

MODULE_LICENSE("GPL");
MODULE_AUTHOR("MOGEN-OS");
MODULE_DESCRIPTION("Create OPP table for Mali-G78 from vendor DT table");
MODULE_VERSION("4.0");
