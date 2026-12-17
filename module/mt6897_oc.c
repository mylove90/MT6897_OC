// SPDX-License-Identifier: GPL-2.0
/*
 * mt6897_oc: GPU/CPU DVFS inspection + experimental GPU undervolt helper
 * for the Infinix X6873 (MT6897, kernel 6.1.157).
 *
 * v0.1 is read-only by default:
 *   /proc/mt6897_oc/gpu_status   current GPU OPP / freq / volt
 *   /proc/mt6897_oc/gpu_table    working OPP table as seen in GPUEB shared memory
 *   /proc/mt6897_oc/cpu_lut      decoded CPU frequency LUT (3 performance domains)
 *   /proc/mt6897_oc/csram        raw hex dump of CSRAM (phys 0x11bc00, 0x1400 bytes)
 *   /proc/mt6897_oc/usram        raw hex dump of USRAM (only with usram=1)
 *   /proc/mt6897_oc/gpu_volt     write "<idx> <volt>" or "reset"  (only with allow_write=1)
 *
 * GPU voltage unit is mV x 100 (81875 = 0.81875 V), PMIC step is 625.
 * Writes can only LOWER a voltage, by at most max_drop below the stock value.
 */
#include <linux/module.h>
#include <linux/io.h>
#include <linux/proc_fs.h>
#include <linux/seq_file.h>
#include <linux/uaccess.h>
#include <linux/mutex.h>
#include <linux/string.h>
#include <linux/kernel.h>
#include <linux/stddef.h>

/* Layout guard, see hello_dvfs.c. */
_Static_assert(offsetof(struct module, target_list) == 0x3c8,
	       "struct module layout differs from the running kernel");
_Static_assert(offsetof(struct module, exit) == 0x3d8,
	       "struct module layout differs from the running kernel");

/* ---- from gpufreq_v2.h (exported by mtk_gpufreq_wrapper) ---- */
#define TARGET_GPU 1

struct gpufreq_opp_info {
	unsigned int freq;	/* kHz */
	unsigned int volt;	/* mV x 100 */
	unsigned int vsram;	/* mV x 100 */
	unsigned int posdiv;	/* enum gpufreq_posdiv */
	unsigned int margin;	/* mV x 100 */
	unsigned int power;	/* mW */
};

extern const struct gpufreq_opp_info *gpufreq_get_working_table(int target);
extern int gpufreq_get_opp_num(int target);
extern unsigned int gpufreq_get_cur_freq(int target);
extern unsigned int gpufreq_get_cur_volt(int target);
extern int gpufreq_get_cur_oppidx(int target);

#define PMIC_STEP	625
#define MAX_OPP		128

/* ---- CPU side: CSRAM layout from mt6897.dts / mediatek-cpufreq-hw_main.c ---- */
#define CSRAM_PHYS	0x0011bc00UL
#define CSRAM_SIZE	0x1400UL
#define USRAM_PHYS	0x00114400UL
#define USRAM_SIZE	0x0c00UL
#define LUT_ROWS	32
#define LUT_FREQ_MASK	0xfffU
#define OFF_ENABLE	0x84
#define OFF_PERF_STATE	0x88
#define OFF_HW_STATE	0x8c
#define OFF_EM_POWER	0x90

static const struct {
	const char *name;
	unsigned int base;	/* offset from CSRAM base */
} domains[] = {
	{ "policy0 cpu0-3", 0x010 },
	{ "policy4 cpu4-6", 0x130 },
	{ "policy7 cpu7",   0x250 },
};

static bool allow_write;
module_param(allow_write, bool, 0444);
MODULE_PARM_DESC(allow_write, "enable /proc/mt6897_oc/gpu_volt writes (default off)");

static unsigned int max_drop = 3125;
module_param(max_drop, uint, 0444);
MODULE_PARM_DESC(max_drop, "max undervolt below stock, mV x 100 (default 3125 = 31.25 mV)");

static bool usram;
module_param(usram, bool, 0444);
MODULE_PARM_DESC(usram, "also expose a read-only USRAM dump");

static DEFINE_MUTEX(oc_lock);
static unsigned int orig_volt[MAX_OPP];
static int nr_opp;
static void __iomem *csram_base;
static void __iomem *usram_base;
static struct proc_dir_entry *oc_dir;

static void hexdump(struct seq_file *m, void __iomem *base, unsigned long size)
{
	unsigned long off;

	for (off = 0; off < size; off += 16)
		seq_printf(m, "%04lx: %08x %08x %08x %08x\n", off,
			   readl_relaxed(base + off), readl_relaxed(base + off + 4),
			   readl_relaxed(base + off + 8), readl_relaxed(base + off + 12));
}

static int csram_show(struct seq_file *m, void *v)
{
	hexdump(m, csram_base, CSRAM_SIZE);
	return 0;
}

static int usram_show(struct seq_file *m, void *v)
{
	hexdump(m, usram_base, USRAM_SIZE);
	return 0;
}

static int cpu_lut_show(struct seq_file *m, void *v)
{
	unsigned int d, i;

	for (d = 0; d < ARRAY_SIZE(domains); d++) {
		void __iomem *b = csram_base + domains[d].base;

		seq_printf(m, "[%s] csram+0x%x enable=%u perf_state=%u hw_state=0x%x\n",
			   domains[d].name, domains[d].base,
			   readl_relaxed(b + OFF_ENABLE), readl_relaxed(b + OFF_PERF_STATE),
			   readl_relaxed(b + OFF_HW_STATE));
		for (i = 0; i < LUT_ROWS; i++) {
			unsigned int raw = readl_relaxed(b + i * 4);

			seq_printf(m, "  [%02u] raw=0x%08x freq=%u MHz em_power=%u\n", i, raw,
				   raw & LUT_FREQ_MASK,
				   readl_relaxed(b + OFF_EM_POWER + i * 4));
		}
	}
	return 0;
}

static int gpu_status_show(struct seq_file *m, void *v)
{
	seq_printf(m, "opp_num=%d cur_oppidx=%d cur_freq=%u kHz cur_volt=%u (mV x 100)\n",
		   gpufreq_get_opp_num(TARGET_GPU), gpufreq_get_cur_oppidx(TARGET_GPU),
		   gpufreq_get_cur_freq(TARGET_GPU), gpufreq_get_cur_volt(TARGET_GPU));
	seq_printf(m, "allow_write=%d max_drop=%u pmic_step=%d\n", allow_write, max_drop, PMIC_STEP);
	return 0;
}

static int gpu_table_show(struct seq_file *m, void *v)
{
	const struct gpufreq_opp_info *t = gpufreq_get_working_table(TARGET_GPU);
	int i;

	if (!t)
		return -ENODEV;
	for (i = 0; i < nr_opp; i++)
		seq_printf(m, "[%02d] freq=%u volt=%u vsram=%u posdiv=%u margin=%u power=%u stock_volt=%u\n",
			   i, t[i].freq, t[i].volt, t[i].vsram, t[i].posdiv,
			   t[i].margin, t[i].power, orig_volt[i]);
	return 0;
}

static int gpu_volt_show(struct seq_file *m, void *v)
{
	seq_puts(m, "write \"<idx> <volt>\" to lower one OPP's voltage, or \"reset\"\n");
	seq_printf(m, "volt is mV x 100, multiple of %d, between stock-%u and stock\n",
		   PMIC_STEP, max_drop);
	seq_printf(m, "writes are %s (load with allow_write=1 to enable)\n",
		   allow_write ? "ENABLED" : "disabled");
	return 0;
}

static ssize_t gpu_volt_write(struct file *file, const char __user *ubuf,
			      size_t len, loff_t *pos)
{
	struct gpufreq_opp_info *t;
	char buf[48];
	char *p, *a, *b;
	unsigned int idx, volt;
	int ret = 0, i;

	if (!allow_write)
		return -EPERM;
	if (len == 0 || len >= sizeof(buf))
		return -EINVAL;
	if (copy_from_user(buf, ubuf, len))
		return -EFAULT;
	buf[len] = '\0';
	p = strim(buf);

	mutex_lock(&oc_lock);
	t = (struct gpufreq_opp_info *)gpufreq_get_working_table(TARGET_GPU);
	if (!t) {
		ret = -ENODEV;
	} else if (!strcmp(p, "reset")) {
		for (i = 0; i < nr_opp; i++)
			t[i].volt = orig_volt[i];
		pr_info("mt6897_oc: GPU table voltages reset to stock\n");
	} else {
		b = p;
		a = strsep(&b, " \t");
		while (b && (*b == ' ' || *b == '\t'))
			b++;
		if (!a || !b || !*b || kstrtouint(a, 0, &idx) || kstrtouint(b, 0, &volt))
			ret = -EINVAL;
		else if (idx >= (unsigned int)nr_opp || volt % PMIC_STEP)
			ret = -EINVAL;
		else if (volt > orig_volt[idx] || volt + max_drop < orig_volt[idx])
			ret = -ERANGE;
		else {
			t[idx].volt = volt;
			pr_info("mt6897_oc: GPU OPP %u (%u kHz) volt %u -> %u\n",
				idx, t[idx].freq, orig_volt[idx], volt);
		}
	}
	mutex_unlock(&oc_lock);

	return ret ? ret : (ssize_t)len;
}

#define RO_PROC(name)							\
static int name##_open(struct inode *inode, struct file *file)		\
{									\
	return single_open(file, name##_show, NULL);			\
}									\
static const struct proc_ops name##_ops = {				\
	.proc_open	= name##_open,					\
	.proc_read	= seq_read,					\
	.proc_lseek	= seq_lseek,					\
	.proc_release	= single_release,				\
}

RO_PROC(csram);
RO_PROC(usram);
RO_PROC(cpu_lut);
RO_PROC(gpu_status);
RO_PROC(gpu_table);

static int gpu_volt_open(struct inode *inode, struct file *file)
{
	return single_open(file, gpu_volt_show, NULL);
}

static const struct proc_ops gpu_volt_ops = {
	.proc_open	= gpu_volt_open,
	.proc_read	= seq_read,
	.proc_lseek	= seq_lseek,
	.proc_release	= single_release,
	.proc_write	= gpu_volt_write,
};

static int __init oc_init(void)
{
	const struct gpufreq_opp_info *t;
	int i;

	nr_opp = gpufreq_get_opp_num(TARGET_GPU);
	t = gpufreq_get_working_table(TARGET_GPU);
	if (!t || nr_opp < 1 || nr_opp > MAX_OPP || t[0].freq < 100000 || t[0].freq > 3000000) {
		pr_err("mt6897_oc: GPU table not usable (opp_num=%d t=%p)\n", nr_opp, t);
		return -ENODEV;
	}
	for (i = 0; i < nr_opp; i++)
		orig_volt[i] = t[i].volt;

	csram_base = ioremap(CSRAM_PHYS, CSRAM_SIZE);
	if (!csram_base)
		return -ENOMEM;
	if (usram) {
		usram_base = ioremap(USRAM_PHYS, USRAM_SIZE);
		if (!usram_base) {
			iounmap(csram_base);
			return -ENOMEM;
		}
	}

	oc_dir = proc_mkdir("mt6897_oc", NULL);
	if (!oc_dir)
		goto fail;
	proc_create_data("gpu_status", 0444, oc_dir, &gpu_status_ops, NULL);
	proc_create_data("gpu_table", 0444, oc_dir, &gpu_table_ops, NULL);
	proc_create_data("cpu_lut", 0444, oc_dir, &cpu_lut_ops, NULL);
	proc_create_data("csram", 0444, oc_dir, &csram_ops, NULL);
	proc_create_data("gpu_volt", 0600, oc_dir, &gpu_volt_ops, NULL);
	if (usram)
		proc_create_data("usram", 0400, oc_dir, &usram_ops, NULL);

	pr_info("mt6897_oc: loaded, %d GPU OPPs, top %u kHz @ %u, allow_write=%d\n",
		nr_opp, t[0].freq, t[0].volt, allow_write);
	return 0;
fail:
	if (usram_base)
		iounmap(usram_base);
	iounmap(csram_base);
	return -ENOMEM;
}

static void __exit oc_exit(void)
{
	remove_proc_subtree("mt6897_oc", NULL);
	if (usram_base)
		iounmap(usram_base);
	iounmap(csram_base);
	pr_info("mt6897_oc: unloaded (GPU table edits stay until reboot; write \"reset\" first)\n");
}

module_init(oc_init);
module_exit(oc_exit);
MODULE_LICENSE("GPL");
MODULE_DESCRIPTION("MT6897 DVFS inspection and experimental GPU undervolt helper");
