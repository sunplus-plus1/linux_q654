// SPDX-License-Identifier: GPL-2.0+
/*
 * Sunplus SP7350 SoC DRM debugfs
 *
 * Author: hammer.hsieh<hammer.hsieh@sunplus.com>
 */

#include <linux/seq_file.h>
#include <linux/circ_buf.h>
#include <linux/ctype.h>
#include <linux/debugfs.h>

#include <drm/drm_file.h>
#include "sp7350_drm_drv.h"
#include "sp7350_drm_regs.h"

struct sp7350_debugfs_info_entry {
	struct list_head link;
	struct drm_info_list info;
};

/**
 * Called at drm_dev_register() time on each of the minors registered
 * by the DRM device, to attach the debugfs files.
 */
void
sp7350_debugfs_init(struct drm_minor *minor)
{
	struct sp7350_dev *sp_dev = to_sp7350_dev(minor->dev);
	struct sp7350_debugfs_info_entry *entry;

	debugfs_create_bool("debug_test", 0644,
			    minor->debugfs_root, &sp_dev->debug_test_enabled);

	list_for_each_entry(entry, &sp_dev->debugfs_list, link) {
		drm_debugfs_create_files(&entry->info, 1,
					 minor->debugfs_root, minor);
	}
}

static int sp7350_debugfs_regset32(struct seq_file *m, void *unused)
{
	struct drm_info_node *node = (struct drm_info_node *)m->private;
	struct debugfs_regset32 *regset = node->info_ent->data;
	struct drm_printer p = drm_seq_file_printer(m);

	drm_print_regset32(&p, regset);

	return 0;
}

/**
 * Registers a debugfs file with a callback function for a sp7350 component.
 *
 * This is like drm_debugfs_create_files(), but that can only be
 * called a given DRM minor, while the various SP7350 components want to
 * register their debugfs files during the component bind process.  We
 * track the request and delay it to be called on each minor during
 * sp7350_debugfs_init().
 */
void sp7350_debugfs_add_file(struct drm_device *dev,
			  const char *name,
			  int (*show)(struct seq_file*, void*),
			  void *data)
{
	struct sp7350_dev *sp_dev = to_sp7350_dev(dev);

	struct sp7350_debugfs_info_entry *entry =
		devm_kzalloc(dev->dev, sizeof(*entry), GFP_KERNEL);

	if (!entry)
		return;

	entry->info.name = name;
	entry->info.show = show;
	entry->info.data = data;

	list_add(&entry->link, &sp_dev->debugfs_list);
}

void sp7350_debugfs_add_regset32(struct drm_device *drm,
			      const char *name,
			      struct debugfs_regset32 *regset)
{
	sp7350_debugfs_add_file(drm, name, sp7350_debugfs_regset32, regset);
}

#if defined(CONFIG_DRM_SP7350_DISP_DEBUG)
/* Everything below is the debug/test interface ported from the legacy
 * display driver (drivers/media/platform/sunplus/display/sp7350/
 * sp7350_disp_debug.c). It is compiled only when the debug config is
 * enabled and is intentionally isolated from the DRM driver's normal
 * logic.
 */

#include <linux/delay.h>
#include <linux/kernel.h>
#include <linux/printk.h>
#include <linux/proc_fs.h>
#include <linux/seq_file.h>
#include <linux/slab.h>
#include <linux/uaccess.h>

#include "sp7350_drm_debugfs.h"

static char *spmon_skipspace(char *p)
{
	int i = 256;

	if (p == NULL)
		return NULL;
	while (i) {
		int c = p[0];

		i--;
		if (c == ' ' || c == '\t' || c == '\v')
			p++;
		else
			break;
	}
	return p;
}

static char *spmon_readint(char *p, int *x)
{
	int base = 10;
	int cnt, retval;

	if (x == NULL)
		return p;
	if (p == NULL)
		return NULL;

	p = spmon_skipspace(p);

	if (p[0] == '0' && p[1] == 'x') {
		base = 16;
		p += 2;
	}
	if (p[0] == '0' && p[1] == 'o') {
		base = 8;
		p += 2;
	}
	if (p[0] == '0' && p[1] == 'b') {
		base = 2;
		p += 2;
	}

	retval = 0;
	for (cnt = 0; ; cnt++) {
		int c = *p++;
		int val;

		if (c >= '0' && c <= '9')
			val = c - '0';
		else if (c >= 'a' && c <= 'z')
			val = c - 'a' + 10;
		else if (c >= 'A' && c <= 'Z')
			val = c - 'A' + 10;
		else
			break;
		if (val >= base)
			break;
		retval = retval * base + val;
	}
	if (cnt == 0)
		return p;
	*(unsigned int *)x = retval;
	return p;
}

/* ------------------------------------------------------------------------
 * Forward declarations for sub-command handlers.
 */
static void sunplus_debug_cmd_bist(char *tmpbuf);
static void sunplus_debug_cmd_layer(char *tmpbuf);
static void sunplus_debug_cmd_dump(char *tmpbuf);
static void sp7350_dmix_luma_adjust_selftest(void);
static void sp7350_dmix_chroma_adjust_selftest(void);
static void sp7350_tcon_rgb_adjust_selftest(u32 channel_sel);

/*
 * sunplus_debug_cmd - "/proc/disp_mon" top-level dispatcher.
 */
static void sunplus_debug_cmd(char *tmpbuf)
{
	tmpbuf = spmon_skipspace(tmpbuf);

	pr_info("run disp debug cmd\n");

	if (!strncasecmp(tmpbuf, "bist", 4)) {
		tmpbuf = spmon_skipspace(tmpbuf + 4);
		sunplus_debug_cmd_bist(tmpbuf);
	} else if (!strncasecmp(tmpbuf, "layer", 5)) {
		tmpbuf = spmon_skipspace(tmpbuf + 5);
		sunplus_debug_cmd_layer(tmpbuf);
	} else if (!strncasecmp(tmpbuf, "dump", 4)) {
		tmpbuf = spmon_skipspace(tmpbuf + 4);
		sunplus_debug_cmd_dump(tmpbuf);
	} else {
		pr_err("unknown command:%s\n", tmpbuf);
	}
	(void)tmpbuf;
}

/*
 * bist command tree.
 */
static void sunplus_debug_cmd_bist(char *tmpbuf)
{
	if (!strncasecmp(tmpbuf, "info", 4)) {
		pr_info("bist all info\n");
		sp7350_vpp_bist_info();
		sp7350_osd_bist_info();
		sp7350_dmix_bist_info();
		sp7350_tcon_bist_info();
	} else if (!strncasecmp(tmpbuf, "img", 3)) {
		tmpbuf = spmon_skipspace(tmpbuf + 3);
		pr_info("bist vpp0 img cmd\n");
		sp7350_vpp_layer_onoff(1);
		sp7350_dmix_layer_init(SP7350_DMIX_L6, SP7350_DMIX_OSD0_SEL,
				      SP7350_DMIX_TRANSPARENT);
		sp7350_dmix_layer_init(SP7350_DMIX_L5, SP7350_DMIX_OSD1_SEL,
				      SP7350_DMIX_TRANSPARENT);
		sp7350_dmix_layer_init(SP7350_DMIX_L4, SP7350_DMIX_OSD2_SEL,
				      SP7350_DMIX_TRANSPARENT);
		sp7350_dmix_layer_init(SP7350_DMIX_L3, SP7350_DMIX_OSD3_SEL,
				      SP7350_DMIX_TRANSPARENT);
		sp7350_dmix_layer_init(SP7350_DMIX_L1, SP7350_DMIX_VPP0_SEL,
				      SP7350_DMIX_BLENDING);
		if (!strncasecmp(tmpbuf, "off", 3)) {
			sp7350_vpp_bist_set(0, 0, 0);
		} else if (!strncasecmp(tmpbuf, "bar", 3)) {
			sp7350_vpp_bist_set(0, 1, 0);
		} else if (!strncasecmp(tmpbuf, "bor", 3)) {
			sp7350_vpp_bist_set(0, 1, 1);
		}
	} else if (!strncasecmp(tmpbuf, "vscl", 4)) {
		tmpbuf = spmon_skipspace(tmpbuf + 4);
		pr_info("bist vpp0 vscl cmd\n");
		sp7350_vpp_layer_onoff(1);
		sp7350_dmix_layer_init(SP7350_DMIX_L6, SP7350_DMIX_OSD0_SEL,
				      SP7350_DMIX_TRANSPARENT);
		sp7350_dmix_layer_init(SP7350_DMIX_L5, SP7350_DMIX_OSD1_SEL,
				      SP7350_DMIX_TRANSPARENT);
		sp7350_dmix_layer_init(SP7350_DMIX_L4, SP7350_DMIX_OSD2_SEL,
				      SP7350_DMIX_TRANSPARENT);
		sp7350_dmix_layer_init(SP7350_DMIX_L3, SP7350_DMIX_OSD3_SEL,
				      SP7350_DMIX_TRANSPARENT);
		sp7350_dmix_layer_init(SP7350_DMIX_L1, SP7350_DMIX_VPP0_SEL,
				      SP7350_DMIX_BLENDING);
		if (!strncasecmp(tmpbuf, "off", 3))
			sp7350_vpp_bist_set(1, 0, 0);
		else if (!strncasecmp(tmpbuf, "bar", 3))
			sp7350_vpp_bist_set(1, 1, 0);
		else if (!strncasecmp(tmpbuf, "bor", 3))
			sp7350_vpp_bist_set(1, 1, 1);
	} else if (!strncasecmp(tmpbuf, "osd0", 4)) {
		tmpbuf = spmon_skipspace(tmpbuf + 4);
		sp7350_osd_layer_onoff(SP7350_LAYER_OSD0, 1);
		sp7350_dmix_layer_init(SP7350_DMIX_L6, SP7350_DMIX_OSD0_SEL,
				      SP7350_DMIX_BLENDING);
		sp7350_dmix_layer_init(SP7350_DMIX_L5, SP7350_DMIX_OSD1_SEL,
				      SP7350_DMIX_TRANSPARENT);
		sp7350_dmix_layer_init(SP7350_DMIX_L4, SP7350_DMIX_OSD2_SEL,
				      SP7350_DMIX_TRANSPARENT);
		sp7350_dmix_layer_init(SP7350_DMIX_L3, SP7350_DMIX_OSD3_SEL,
				      SP7350_DMIX_TRANSPARENT);
		sp7350_dmix_layer_init(SP7350_DMIX_L1, SP7350_DMIX_VPP0_SEL,
				      SP7350_DMIX_TRANSPARENT);
		if (!strncasecmp(tmpbuf, "off", 3))
			sp7350_osd_bist_set(0, 0, 0);
		else if (!strncasecmp(tmpbuf, "bar", 3))
			sp7350_osd_bist_set(0, 1, 0);
		else if (!strncasecmp(tmpbuf, "bor", 3))
			sp7350_osd_bist_set(0, 1, 1);
	} else if (!strncasecmp(tmpbuf, "osd1", 4)) {
		tmpbuf = spmon_skipspace(tmpbuf + 4);
		sp7350_osd_layer_onoff(SP7350_LAYER_OSD1, 1);
		sp7350_dmix_layer_init(SP7350_DMIX_L6, SP7350_DMIX_OSD0_SEL,
				      SP7350_DMIX_TRANSPARENT);
		sp7350_dmix_layer_init(SP7350_DMIX_L5, SP7350_DMIX_OSD1_SEL,
				      SP7350_DMIX_BLENDING);
		sp7350_dmix_layer_init(SP7350_DMIX_L4, SP7350_DMIX_OSD2_SEL,
				      SP7350_DMIX_TRANSPARENT);
		sp7350_dmix_layer_init(SP7350_DMIX_L3, SP7350_DMIX_OSD3_SEL,
				      SP7350_DMIX_TRANSPARENT);
		sp7350_dmix_layer_init(SP7350_DMIX_L1, SP7350_DMIX_VPP0_SEL,
				      SP7350_DMIX_TRANSPARENT);
		if (!strncasecmp(tmpbuf, "off", 3))
			sp7350_osd_bist_set(1, 0, 0);
		else if (!strncasecmp(tmpbuf, "bar", 3))
			sp7350_osd_bist_set(1, 1, 0);
		else if (!strncasecmp(tmpbuf, "bor", 3))
			sp7350_osd_bist_set(1, 1, 1);
	} else if (!strncasecmp(tmpbuf, "osd2", 4)) {
		tmpbuf = spmon_skipspace(tmpbuf + 4);
		sp7350_osd_layer_onoff(SP7350_LAYER_OSD2, 1);
		sp7350_dmix_layer_init(SP7350_DMIX_L6, SP7350_DMIX_OSD0_SEL,
				      SP7350_DMIX_TRANSPARENT);
		sp7350_dmix_layer_init(SP7350_DMIX_L5, SP7350_DMIX_OSD1_SEL,
				      SP7350_DMIX_TRANSPARENT);
		sp7350_dmix_layer_init(SP7350_DMIX_L4, SP7350_DMIX_OSD2_SEL,
				      SP7350_DMIX_BLENDING);
		sp7350_dmix_layer_init(SP7350_DMIX_L3, SP7350_DMIX_OSD3_SEL,
				      SP7350_DMIX_TRANSPARENT);
		sp7350_dmix_layer_init(SP7350_DMIX_L1, SP7350_DMIX_VPP0_SEL,
				      SP7350_DMIX_TRANSPARENT);
		if (!strncasecmp(tmpbuf, "off", 3))
			sp7350_osd_bist_set(2, 0, 0);
		else if (!strncasecmp(tmpbuf, "bar", 3))
			sp7350_osd_bist_set(2, 1, 0);
		else if (!strncasecmp(tmpbuf, "bor", 3))
			sp7350_osd_bist_set(2, 1, 1);
	} else if (!strncasecmp(tmpbuf, "osd3", 4)) {
		tmpbuf = spmon_skipspace(tmpbuf + 4);
		sp7350_osd_layer_onoff(SP7350_LAYER_OSD3, 1);
		sp7350_dmix_layer_init(SP7350_DMIX_L6, SP7350_DMIX_OSD0_SEL,
				      SP7350_DMIX_TRANSPARENT);
		sp7350_dmix_layer_init(SP7350_DMIX_L5, SP7350_DMIX_OSD1_SEL,
				      SP7350_DMIX_TRANSPARENT);
		sp7350_dmix_layer_init(SP7350_DMIX_L4, SP7350_DMIX_OSD2_SEL,
				      SP7350_DMIX_TRANSPARENT);
		sp7350_dmix_layer_init(SP7350_DMIX_L3, SP7350_DMIX_OSD3_SEL,
				      SP7350_DMIX_BLENDING);
		sp7350_dmix_layer_init(SP7350_DMIX_L1, SP7350_DMIX_VPP0_SEL,
				      SP7350_DMIX_TRANSPARENT);
		if (!strncasecmp(tmpbuf, "off", 3))
			sp7350_osd_bist_set(3, 0, 0);
		else if (!strncasecmp(tmpbuf, "bar", 3))
			sp7350_osd_bist_set(3, 1, 0);
		else if (!strncasecmp(tmpbuf, "bor", 3))
			sp7350_osd_bist_set(3, 1, 1);
	} else if (!strncasecmp(tmpbuf, "dmix", 4)) {
		tmpbuf = spmon_skipspace(tmpbuf + 4);
		sp7350_dmix_layer_init(SP7350_DMIX_L6, SP7350_DMIX_OSD0_SEL,
				      SP7350_DMIX_TRANSPARENT);
		sp7350_dmix_layer_init(SP7350_DMIX_L5, SP7350_DMIX_OSD1_SEL,
				      SP7350_DMIX_TRANSPARENT);
		sp7350_dmix_layer_init(SP7350_DMIX_L4, SP7350_DMIX_OSD2_SEL,
				      SP7350_DMIX_TRANSPARENT);
		sp7350_dmix_layer_init(SP7350_DMIX_L3, SP7350_DMIX_OSD3_SEL,
				      SP7350_DMIX_TRANSPARENT);
		sp7350_dmix_layer_init(SP7350_DMIX_L1, SP7350_DMIX_VPP0_SEL,
				      SP7350_DMIX_TRANSPARENT);
		if (!strncasecmp(tmpbuf, "region", 6))
			sp7350_dmix_ptg_set(SP7350_DMIX_BIST_REGION, 0x29f06e);
		else if (!strncasecmp(tmpbuf, "snowhalf", 8))
			sp7350_dmix_ptg_set(SP7350_DMIX_BIST_SNOW_HALF, 0x29f06e);
		else if (!strncasecmp(tmpbuf, "snowmax", 7))
			sp7350_dmix_ptg_set(SP7350_DMIX_BIST_SNOW_MAX, 0x29f06e);
		else if (!strncasecmp(tmpbuf, "snow", 4)) {
			tmpbuf = spmon_skipspace(tmpbuf + 4);
			if (!strncasecmp(tmpbuf, "seed_test", 9)) {
				u32 seed1 = 0, seed2 = 0;
				u32 test_mode = 0;

				tmpbuf = spmon_skipspace(tmpbuf + 9);
				if (!strncasecmp(tmpbuf, "consistency", 11)) {
					test_mode = 0;
				} else if (!strncasecmp(tmpbuf, "verify", 6)) {
					test_mode = 1;
					tmpbuf = spmon_skipspace(tmpbuf + 6);
					tmpbuf = spmon_readint(tmpbuf, (int *)&seed1);
					tmpbuf = spmon_skipspace(tmpbuf);
					tmpbuf = spmon_readint(tmpbuf, (int *)&seed2);
				}
				sp7350_dmix_snow_seed_test(seed1, seed2, test_mode);
			} else {
				sp7350_dmix_ptg_set(SP7350_DMIX_BIST_SNOW, 0x29f06e);
			}
		}
		else if (!strncasecmp(tmpbuf, "barv", 4))
			sp7350_dmix_ptg_set(SP7350_DMIX_BIST_COLORBAR_ROT90,
					       0x29f06e);
		else if (!strncasecmp(tmpbuf, "bar", 3))
			sp7350_dmix_ptg_set(SP7350_DMIX_BIST_COLORBAR_ROT0,
					       0x29f06e);
		else if (!strncasecmp(tmpbuf, "bor0", 4))
			sp7350_dmix_ptg_set(SP7350_DMIX_BIST_BORDER_NONE,
					       0x29f06e);
		else if (!strncasecmp(tmpbuf, "bor1", 4))
			sp7350_dmix_ptg_set(SP7350_DMIX_BIST_BORDER_ONE,
					       0x29f06e);
		else if (!strncasecmp(tmpbuf, "bor", 3)) {
			tmpbuf = spmon_skipspace(tmpbuf + 3);
			if (!strncasecmp(tmpbuf, "black", 5))
				sp7350_dmix_ptg_set(SP7350_DMIX_BIST_BORDER,
						   0x108080);
			else if (!strncasecmp(tmpbuf, "red", 3))
				sp7350_dmix_ptg_set(SP7350_DMIX_BIST_BORDER,
						   0x4040f0);
			else if (!strncasecmp(tmpbuf, "green", 5))
				sp7350_dmix_ptg_set(SP7350_DMIX_BIST_BORDER,
						   0x101010);
			else
				sp7350_dmix_ptg_set(SP7350_DMIX_BIST_BORDER,
						   0x29f06e);
		} else if (!strncasecmp(tmpbuf, "adj", 3)) {
			tmpbuf = spmon_skipspace(tmpbuf + 3);
			if (!strncasecmp(tmpbuf, "on", 2)) {
				sp7350_dmix_color_adj_onoff(1);
			} else if (!strncasecmp(tmpbuf, "off", 3)) {
				sp7350_dmix_color_adj_onoff(0);
			} else if (!strncasecmp(tmpbuf, "luma", 4)) {
				sp7350_dmix_luma_adjust_selftest();
			} else if (!strncasecmp(tmpbuf, "chroma", 6)) {
				sp7350_dmix_chroma_adjust_selftest();
			} else {
				pr_info("bist dmix adj cmd undef\n");
			}
		}
	} else if (!strncasecmp(tmpbuf, "tgen", 4)) {
		tmpbuf = spmon_skipspace(tmpbuf + 4);
		if (!strncasecmp(tmpbuf, "dtgadj", 6)) {
			int input = -1, adj_value = -1;

			tmpbuf = spmon_skipspace(tmpbuf + 6);
			if (!strncasecmp(tmpbuf, "ptg", 3)) {
				input = SP7350_TGEN_DTG_ADJ_PTG;
				tmpbuf = spmon_skipspace(tmpbuf + 3);
			} else if (!strncasecmp(tmpbuf, "osd0", 4)) {
				input = SP7350_TGEN_DTG_ADJ_OSD0;
				tmpbuf = spmon_skipspace(tmpbuf + 4);
			} else if (!strncasecmp(tmpbuf, "osd1", 4)) {
				input = SP7350_TGEN_DTG_ADJ_OSD1;
				tmpbuf = spmon_skipspace(tmpbuf + 4);
			} else if (!strncasecmp(tmpbuf, "osd2", 4)) {
				input = SP7350_TGEN_DTG_ADJ_OSD2;
				tmpbuf = spmon_skipspace(tmpbuf + 4);
			} else if (!strncasecmp(tmpbuf, "osd3", 4)) {
				input = SP7350_TGEN_DTG_ADJ_OSD3;
				tmpbuf = spmon_skipspace(tmpbuf + 4);
			} else {
				pr_info("bist tgen dtgadj cmd undef\n");
				return;
			}
			tmpbuf = spmon_readint(tmpbuf, &adj_value);
			if (adj_value != -1)
				sp7350_tgen_input_adjust(input, adj_value);
			else
				for (adj_value = 0; adj_value <= 0x3f; adj_value++) {
					sp7350_tgen_input_adjust(input, adj_value);
					msleep(300);
				}
		}
	} else if (!strncasecmp(tmpbuf, "tcon", 4)) {
		tmpbuf = spmon_skipspace(tmpbuf + 4);
		if (!strncasecmp(tmpbuf, "off", 3)) {
			sp7350_tcon_bist_set(0, 0);
		} else if (!strncasecmp(tmpbuf, "gen", 3)) {
			tmpbuf = spmon_skipspace(tmpbuf + 4);
			if (!strncasecmp(tmpbuf, "on", 2))
				sp7350_tcon_gen_pix_set(1);
			else if (!strncasecmp(tmpbuf, "off", 3))
				sp7350_tcon_gen_pix_set(0);
		} else if (!strncasecmp(tmpbuf, "hor1", 4) ||
			   !strncasecmp(tmpbuf, "hor2", 4) ||
			   !strncasecmp(tmpbuf, "hor3", 4)) {
			int pat = tmpbuf[3] - '0';
			tmpbuf = spmon_skipspace(tmpbuf + 4);
			if (!strncasecmp(tmpbuf, "inter", 5))
				sp7350_tcon_bist_set(1, pat - 1);
			else if (!strncasecmp(tmpbuf, "exter", 5))
				sp7350_tcon_bist_set(2, pat - 1);
		} else if (!strncasecmp(tmpbuf, "ver1", 4) ||
			   !strncasecmp(tmpbuf, "ver2", 4) ||
			   !strncasecmp(tmpbuf, "ver3", 4)) {
			int pat = tmpbuf[3] - '0';
			tmpbuf = spmon_skipspace(tmpbuf + 4);
			if (!strncasecmp(tmpbuf, "inter", 5))
				sp7350_tcon_bist_set(1, 3 + pat - 1);
			else if (!strncasecmp(tmpbuf, "exter", 5))
				sp7350_tcon_bist_set(2, 3 + pat - 1);
		} else if (!strncasecmp(tmpbuf, "hv1", 3) ||
			   !strncasecmp(tmpbuf, "hv2", 3) ||
			   !strncasecmp(tmpbuf, "hv3", 3) ||
			   !strncasecmp(tmpbuf, "hv4", 3) ||
			   !strncasecmp(tmpbuf, "hv5", 3)) {
			int pat = tmpbuf[2] - '0';
			tmpbuf = spmon_skipspace(tmpbuf + 3);
			if (!strncasecmp(tmpbuf, "inter", 5))
				sp7350_tcon_bist_set(1, 6 + pat - 1);
			else if (!strncasecmp(tmpbuf, "exter", 5))
				sp7350_tcon_bist_set(2, 6 + pat - 1);
		} else if (!strncasecmp(tmpbuf, "gamma", 5)) {
			u16 *tmptablebuf = NULL;
			u16 *tmptable = NULL, *tmptable2 = NULL;
			int i, tablesize = 512;
			int channel_val = -1;
			int step = 4096 / tablesize;

			tmptablebuf = kmalloc(tablesize * sizeof(u16) * 2,
					      GFP_KERNEL);
			if (!tmptablebuf)
				return;
			tmptable = tmptablebuf;
			tmptable2 = tmptablebuf + tablesize;
			tmpbuf = spmon_skipspace(tmpbuf + 5);
			if (!strncasecmp(tmpbuf, "upd1", 4)) {
				for (i = 0; i < tablesize; i++)
					tmptable[i] = i * step;
				for (i = 0; i < 3; i++) {
					sp7350_tcon_gamma_table_set(i + 1,
								     tmptable,
								     tablesize);
					sp7350_tcon_gamma_table_get(i + 1,
								     tmptable2,
								     tablesize);
					if (memcmp(tmptable, tmptable2,
						   tablesize * sizeof(u16)))
						pr_info("Gamma table %s update fail.\n",
							i == 2 ? "B" :
							i ? "G" : "R");
					else
						pr_info("Gamma table %s update success.\n",
							i == 2 ? "B" :
							i ? "G" : "R");
				}
			} else if (!strncasecmp(tmpbuf, "upd2", 4)) {
				for (i = 0; i < tablesize; i++)
					tmptable[i] = 0xFFF - i * step;
				for (i = 0; i < 3; i++) {
					sp7350_tcon_gamma_table_set(i + 1,
								     tmptable,
								     tablesize);
					sp7350_tcon_gamma_table_get(i + 1,
								     tmptable2,
								     tablesize);
					if (memcmp(tmptable, tmptable2,
						   tablesize * sizeof(u16)))
						pr_info("Gamma table %s update fail.\n",
							i == 2 ? "B" :
							i ? "G" : "R");
					else
						pr_info("Gamma table %s update success.\n",
							i == 2 ? "B" :
							i ? "G" : "R");
				}
			} else if (!strncasecmp(tmpbuf, "wr", 2) ||
				   !strncasecmp(tmpbuf, "wg", 2) ||
				   !strncasecmp(tmpbuf, "wb", 2)) {
				u32 ch = (tmpbuf[1] == 'r' ? 1 :
					  tmpbuf[1] == 'g' ? 2 : 3);
				tmpbuf = spmon_skipspace(tmpbuf + 2);
				spmon_readint(tmpbuf, &channel_val);
				for (i = 0; i < tablesize; i++)
					tmptable[i] = channel_val >= 0 ?
						      channel_val :
						      (0xFFF - i * step);
				sp7350_tcon_gamma_table_set(ch, tmptable,
							     tablesize);
			} else if (!strncasecmp(tmpbuf, "rr", 2) ||
				   !strncasecmp(tmpbuf, "rg", 2) ||
				   !strncasecmp(tmpbuf, "rb", 2)) {
				u32 ch = (tmpbuf[1] == 'r' ? 1 :
					  tmpbuf[1] == 'g' ? 2 : 3);
				sp7350_tcon_gamma_table_get(ch, tmptable2,
							     tablesize);
				pr_info("Output gamma %c table:\n",
					ch == 1 ? 'R' : ch == 2 ? 'G' : 'B');
				print_hex_dump(KERN_INFO, " ",
					       DUMP_PREFIX_OFFSET, 16, 1,
					       tmptable2,
					       tablesize * sizeof(u16), true);
			} else if (!strncasecmp(tmpbuf, "rrgb", 4)) {
				for (i = 0; i < 3; i++) {
					sp7350_tcon_gamma_table_get(i + 1,
								     tmptable2,
								     tablesize);
					print_hex_dump(KERN_INFO, "",
						       DUMP_PREFIX_OFFSET,
						       16, 1, tmptable2,
						       tablesize * sizeof(u16),
						       true);
				}
			} else if (!strncasecmp(tmpbuf, "on", 2)) {
				sp7350_tcon_gamma_table_enable(1);
			} else if (!strncasecmp(tmpbuf, "off", 3)) {
				sp7350_tcon_gamma_table_enable(0);
			}
			kfree(tmptablebuf);
		} else if (!strncasecmp(tmpbuf, "rgb", 3)) {
			u32 channel_sel = 0;
			int subcmd = 0; /* 1=on, 2=selftest, 3=off */
			tmpbuf = spmon_skipspace(tmpbuf + 3);
			if (!strncasecmp(tmpbuf, "off", 3))
				subcmd = 3;
			else if (!strncasecmp(tmpbuf, "selftest", 8)) {
				subcmd = 2;
				tmpbuf = spmon_skipspace(tmpbuf + 8);
			} else if (!strncasecmp(tmpbuf, "on", 2)) {
				subcmd = 1;
				tmpbuf = spmon_skipspace(tmpbuf + 2);
			}
			if (subcmd == 3) {
				sp7350_tcon_rgb_adjust_enable(0);
			} else {
				if (strstr(tmpbuf, "R"))
					channel_sel |= SP7350_TCON_RGB_ADJ_CHANNEL_R_EN;
				if (strstr(tmpbuf, "G"))
					channel_sel |= SP7350_TCON_RGB_ADJ_CHANNEL_G_EN;
				if (strstr(tmpbuf, "B"))
					channel_sel |= SP7350_TCON_RGB_ADJ_CHANNEL_B_EN;
				if (!channel_sel)
					pr_info("Invalid channel_sel!!!\n");
				else if (subcmd == 2)
					sp7350_tcon_rgb_adjust_selftest(channel_sel);
				else
					sp7350_tcon_rgb_adjust_enable(channel_sel);
			}
		} else if (!strncasecmp(tmpbuf, "dither", 6)) {
			tmpbuf = spmon_skipspace(tmpbuf + 6);
			if (!strncasecmp(tmpbuf, "set6bit", 7)) {
				u32 mode = 0, vs = 0, hs = 0;
				tmpbuf = spmon_skipspace(tmpbuf + 7);
				mode = (!strncasecmp(tmpbuf, "0", 1)) ? 0 : 1;
				tmpbuf = spmon_skipspace(tmpbuf + 1);
				vs = (!strncasecmp(tmpbuf, "0", 1)) ? 0 : 1;
				tmpbuf = spmon_skipspace(tmpbuf + 1);
				hs = (!strncasecmp(tmpbuf, "0", 1)) ? 0 : 1;
				sp7350_tcon_enhanced_dither_6bit_set(mode, vs, hs);
			} else if (!strncasecmp(tmpbuf, "set8bit", 7)) {
				sp7350_tcon_enhanced_dither_8bit_set();
			} else if (!strncasecmp(tmpbuf, "set", 3)) {
				u32 rgbc_sel = 0, method = 0, temp_en = 0, dot_mode = 0;
				tmpbuf = spmon_skipspace(tmpbuf + 3);
				rgbc_sel = (!strncasecmp(tmpbuf, "0", 1)) ? 0 : 1;
				tmpbuf = spmon_skipspace(tmpbuf + 1);
				method = (!strncasecmp(tmpbuf, "0", 1)) ? 0 : 1;
				tmpbuf = spmon_skipspace(tmpbuf + 1);
				temp_en = (!strncasecmp(tmpbuf, "0", 1)) ? 0 : 1;
				tmpbuf = spmon_skipspace(tmpbuf + 1);
				if (!strncasecmp(tmpbuf, "0", 1))
					dot_mode = 0;
				else if (!strncasecmp(tmpbuf, "1", 1))
					dot_mode = 1;
				else if (!strncasecmp(tmpbuf, "2", 1))
					dot_mode = 2;
				else if (!strncasecmp(tmpbuf, "3", 1))
					dot_mode = 3;
				else
					return;
				sp7350_tcon_enhanced_dither_set(rgbc_sel, method,
							     temp_en, dot_mode);
			} else if (!strncasecmp(tmpbuf, "on", 2)) {
				sp7350_tcon_enhanced_dither_enable(1);
			} else if (!strncasecmp(tmpbuf, "off", 3)) {
				sp7350_tcon_enhanced_dither_enable(0);
			}
		} else if (!strncasecmp(tmpbuf, "bitswap", 7)) {
			u32 ch_mode = 0, bit_mode = 0;
			tmpbuf = spmon_skipspace(tmpbuf + 7);
			if (!strncasecmp(tmpbuf, "set", 3)) {
				tmpbuf = spmon_skipspace(tmpbuf + 3);
				if (!strncasecmp(tmpbuf, "RGB", 3))
					ch_mode = 0;
				else if (!strncasecmp(tmpbuf, "RBG", 3))
					ch_mode = 1;
				else if (!strncasecmp(tmpbuf, "GBR", 3))
					ch_mode = 2;
				else if (!strncasecmp(tmpbuf, "GRB", 3))
					ch_mode = 3;
				else if (!strncasecmp(tmpbuf, "BRG", 3))
					ch_mode = 4;
				else if (!strncasecmp(tmpbuf, "BGR", 3))
					ch_mode = 5;
				else
					return;
				tmpbuf = spmon_skipspace(tmpbuf + 3);
				if (!strncasecmp(tmpbuf, "MSB", 3))
					bit_mode = 0;
				else if (!strncasecmp(tmpbuf, "LSB", 3))
					bit_mode = 1;
				else
					return;
				sp7350_tcon_bitswap_set(bit_mode, ch_mode);
			} else if (!strncasecmp(tmpbuf, "on", 2)) {
				sp7350_tcon_bitswap_enable(1);
			} else if (!strncasecmp(tmpbuf, "off", 3)) {
				sp7350_tcon_bitswap_enable(0);
			}
		}
	}
}

/*
 * layer command tree.
 */
static void sunplus_debug_cmd_layer(char *tmpbuf)
{
	if (!strncasecmp(tmpbuf, "info", 4)) {
		sp7350_dmix_all_layer_info();
	} else if (!strncasecmp(tmpbuf, "vpp0", 4)) {
		tmpbuf = spmon_skipspace(tmpbuf + 4);
		if (!strncasecmp(tmpbuf, "blend", 5))
			sp7350_dmix_layer_init(SP7350_DMIX_L1, SP7350_DMIX_VPP0_SEL,
					      SP7350_DMIX_BLENDING);
		else if (!strncasecmp(tmpbuf, "trans", 5))
			sp7350_dmix_layer_init(SP7350_DMIX_L1, SP7350_DMIX_VPP0_SEL,
					      SP7350_DMIX_TRANSPARENT);
		else if (!strncasecmp(tmpbuf, "opaci", 5))
			sp7350_dmix_layer_init(SP7350_DMIX_L1, SP7350_DMIX_VPP0_SEL,
					      SP7350_DMIX_OPACITY);
	} else if (!strncasecmp(tmpbuf, "osd0", 4)) {
		tmpbuf = spmon_skipspace(tmpbuf + 4);
		if (!strncasecmp(tmpbuf, "blend", 5))
			sp7350_dmix_layer_init(SP7350_DMIX_L6, SP7350_DMIX_OSD0_SEL,
					      SP7350_DMIX_BLENDING);
		else if (!strncasecmp(tmpbuf, "trans", 5))
			sp7350_dmix_layer_init(SP7350_DMIX_L6, SP7350_DMIX_OSD0_SEL,
					      SP7350_DMIX_TRANSPARENT);
		else if (!strncasecmp(tmpbuf, "opaci", 5))
			sp7350_dmix_layer_init(SP7350_DMIX_L6, SP7350_DMIX_OSD0_SEL,
					      SP7350_DMIX_OPACITY);
	} else if (!strncasecmp(tmpbuf, "osd1", 4)) {
		tmpbuf = spmon_skipspace(tmpbuf + 4);
		if (!strncasecmp(tmpbuf, "blend", 5))
			sp7350_dmix_layer_init(SP7350_DMIX_L5, SP7350_DMIX_OSD1_SEL,
					      SP7350_DMIX_BLENDING);
		else if (!strncasecmp(tmpbuf, "trans", 5))
			sp7350_dmix_layer_init(SP7350_DMIX_L5, SP7350_DMIX_OSD1_SEL,
					      SP7350_DMIX_TRANSPARENT);
		else if (!strncasecmp(tmpbuf, "opaci", 5))
			sp7350_dmix_layer_init(SP7350_DMIX_L5, SP7350_DMIX_OSD1_SEL,
					      SP7350_DMIX_OPACITY);
	} else if (!strncasecmp(tmpbuf, "osd2", 4)) {
		tmpbuf = spmon_skipspace(tmpbuf + 4);
		if (!strncasecmp(tmpbuf, "blend", 5))
			sp7350_dmix_layer_init(SP7350_DMIX_L4, SP7350_DMIX_OSD2_SEL,
					      SP7350_DMIX_BLENDING);
		else if (!strncasecmp(tmpbuf, "trans", 5))
			sp7350_dmix_layer_init(SP7350_DMIX_L4, SP7350_DMIX_OSD2_SEL,
					      SP7350_DMIX_TRANSPARENT);
		else if (!strncasecmp(tmpbuf, "opaci", 5))
			sp7350_dmix_layer_init(SP7350_DMIX_L4, SP7350_DMIX_OSD2_SEL,
					      SP7350_DMIX_OPACITY);
	} else if (!strncasecmp(tmpbuf, "osd3", 4)) {
		tmpbuf = spmon_skipspace(tmpbuf + 4);
		if (!strncasecmp(tmpbuf, "blend", 5))
			sp7350_dmix_layer_init(SP7350_DMIX_L3, SP7350_DMIX_OSD3_SEL,
					      SP7350_DMIX_BLENDING);
		else if (!strncasecmp(tmpbuf, "trans", 5))
			sp7350_dmix_layer_init(SP7350_DMIX_L3, SP7350_DMIX_OSD3_SEL,
					      SP7350_DMIX_TRANSPARENT);
		else if (!strncasecmp(tmpbuf, "opaci", 5))
			sp7350_dmix_layer_init(SP7350_DMIX_L3, SP7350_DMIX_OSD3_SEL,
					      SP7350_DMIX_OPACITY);
	}
}

/*
 * dump command tree.
 */
static void sunplus_debug_cmd_dump(char *tmpbuf)
{
	if (!strncasecmp(tmpbuf, "vpp", 3)) {
		sp7350_vpp_decrypt_info();
	} else if (!strncasecmp(tmpbuf, "osdh", 4)) {
		sp7350_osd_header_show();
	} else if (!strncasecmp(tmpbuf, "osd", 3)) {
		sp7350_osd_decrypt_info();
	} else if (!strncasecmp(tmpbuf, "tgen", 4)) {
		sp7350_tgen_decrypt_info();
	} else if (!strncasecmp(tmpbuf, "dmix", 4)) {
		sp7350_dmix_decrypt_info();
	} else if (!strncasecmp(tmpbuf, "tcon", 4)) {
		sp7350_tcon_decrypt_info();
	} else if (!strncasecmp(tmpbuf, "mipitx", 6)) {
		sp7350_mipitx_decrypt_info();
		sp7350_mipitx_pllclk_dbg();
		sp7350_mipitx_txpll_dbg();
	} else if (!strncasecmp(tmpbuf, "all", 3)) {
		sp7350_vpp_decrypt_info();
		sp7350_osd_decrypt_info();
		sp7350_tgen_decrypt_info();
		sp7350_dmix_decrypt_info();
		sp7350_tcon_decrypt_info();
		sp7350_mipitx_decrypt_info();
		sp7350_mipitx_pllclk_dbg();
		sp7350_mipitx_txpll_dbg();
	} else if (!strncasecmp(tmpbuf, "reso", 4)) {
		sp7350_vpp_imgread_resolution_chk();
		sp7350_vpp_vscl_resolution_chk();
		sp7350_osd_resolution_chk();
		sp7350_tgen_resolution_chk();
		sp7350_tcon_resolution_chk();
		sp7350_mipitx_resolution_chk();
		sp7350_mipitx_pllclk_dbg();
		sp7350_mipitx_txpll_dbg();
	} else if (!strncasecmp(tmpbuf, "timing", 6)) {
		sp7350_tgen_timing_get();
		sp7350_tcon_timing_get();
		sp7350_mipitx_timing_get();
		sp7350_mipitx_pllclk_dbg();
		sp7350_mipitx_txpll_dbg();
	}
}

#define DEBUG_DMIX_ADJUST_LUMA_CP_EN  1

static void sp7350_dmix_luma_adjust_selftest(void)
{
	u8 tmpcptable[SP7350_TCON_RGB_ADJ_CP_SIZE];
	u8 tmpcpsrctable[SP7350_TCON_RGB_ADJ_CP_SIZE];
	u8 tmpcpsdttable[SP7350_TCON_RGB_ADJ_CP_SIZE];
	u16 tmpslopetable[SP7350_TCON_RGB_ADJ_SLOPE_SIZE];
	u16 tmpslopetable2[SP7350_TCON_RGB_ADJ_SLOPE_SIZE];
	int i, j;

	pr_info(" DMIX Luma Adjustment SELFTEST.\n");
	for (i = 0; i < 0xff; i += 3) {
#if DEBUG_DMIX_ADJUST_LUMA_CP_EN
		for (j = 0; j < SP7350_TCON_RGB_ADJ_CP_SIZE; j++)
			tmpcptable[j] = (i + j) % 0xff;
#endif
		for (j = 0; j < SP7350_TCON_RGB_ADJ_SLOPE_SIZE; j++)
			tmpslopetable[j] = (i * 8 + j) % 0x7ff;
#if DEBUG_DMIX_ADJUST_LUMA_CP_EN
		sp7350_dmix_color_adj_luma_cp_set(tmpcptable, tmpcptable,
						 SP7350_TCON_RGB_ADJ_CP_SIZE);
#else
		pr_info(" DMIX Luma Adjustment SELFTEST slope[%04x %04x %04x %04x].\n",
			tmpslopetable[0], tmpslopetable[1],
			tmpslopetable[2], tmpslopetable[3]);
#endif
		sp7350_dmix_color_adj_luma_slope_set(tmpslopetable,
						   SP7350_TCON_RGB_ADJ_SLOPE_SIZE);
		sp7350_dmix_color_adj_onoff(1);
		msleep(300);
#if DEBUG_DMIX_ADJUST_LUMA_CP_EN
		sp7350_dmix_color_adj_luma_cp_get(tmpcpsrctable, tmpcpsdttable,
						 SP7350_TCON_RGB_ADJ_CP_SIZE);
		if (memcmp(tmpcptable, tmpcpsrctable,
			   SP7350_TCON_RGB_ADJ_CP_SIZE)) {
			pr_info(" DMIX Luma Adjust cp source update fail.\n");
			break;
		}
		if (memcmp(tmpcptable, tmpcpsdttable,
			   SP7350_TCON_RGB_ADJ_CP_SIZE)) {
			pr_info(" DMIX Luma Adjust cp dest update fail.\n");
			break;
		}
#endif
		sp7350_dmix_color_adj_luma_slope_get(tmpslopetable2,
						   SP7350_TCON_RGB_ADJ_SLOPE_SIZE);
		if (memcmp(tmpslopetable, tmpslopetable2,
			   SP7350_TCON_RGB_ADJ_SLOPE_SIZE)) {
			pr_info(" DMIX Luma Adjust slope update fail.\n");
			break;
		}
	}
}

static void sp7350_dmix_chroma_adjust_selftest(void)
{
	int i, j;
	u16 satcos, satsin;
	u16 tmpsatcos, tmpsatsin;

	for (i = 0; i < 3; i++) {
		satcos = 0;
		satsin = 0;
		sp7350_dmix_color_adj_onoff(1);
		for (j = 0; j < 0x3ff; j += 8) {
			if (i == 0) {
				satcos = j;
				satsin = j;
			} else if (i == 1) {
				satcos = j;
			} else if (i == 2) {
				satsin = j;
			}
			sp7350_dmix_color_adj_crma_set(satcos, satcos);
			msleep(300);
			sp7350_dmix_color_adj_crma_get(&tmpsatcos, &tmpsatsin);
			if (satcos != tmpsatcos || satcos != tmpsatsin)
				break;
		}
		msleep(3000);
		sp7350_dmix_color_adj_onoff(0);
		msleep(3000);
	}
}

static void sp7350_tcon_rgb_adjust_selftest(u32 channel_sel)
{
	u8 tmpcptable[SP7350_TCON_RGB_ADJ_CP_SIZE];
	u8 tmpcpsrctable[SP7350_TCON_RGB_ADJ_CP_SIZE];
	u8 tmpcpsdttable[SP7350_TCON_RGB_ADJ_CP_SIZE];
	u16 tmpslopetable[SP7350_TCON_RGB_ADJ_SLOPE_SIZE];
	u16 tmpslopetable2[SP7350_TCON_RGB_ADJ_SLOPE_SIZE];
	int i, j;

	pr_info(" RGB Adjustment SELFTEST with %s%s%s Channel.\n",
		(channel_sel & SP7350_TCON_RGB_ADJ_CHANNEL_R_EN) ? "R" : "",
		(channel_sel & SP7350_TCON_RGB_ADJ_CHANNEL_G_EN) ? "G" : "",
		(channel_sel & SP7350_TCON_RGB_ADJ_CHANNEL_B_EN) ? "B" : "");

	for (i = 0; i < 0xff; i += 3) {
		for (j = 0; j < SP7350_TCON_RGB_ADJ_CP_SIZE; j++)
			tmpcptable[j] = (i + j) % 0xff;
		for (j = 0; j < SP7350_TCON_RGB_ADJ_SLOPE_SIZE; j++)
			tmpslopetable[j] = (i * 8 + j) % 0x7ff;
		sp7350_tcon_rgb_adjust_cp_set(SP7350_TCON_RGB_ADJ_CHANNEL_R_EN,
					     tmpcptable, tmpcptable,
					     SP7350_TCON_RGB_ADJ_CP_SIZE);
		sp7350_tcon_rgb_adjust_cp_set(SP7350_TCON_RGB_ADJ_CHANNEL_G_EN,
					     tmpcptable, tmpcptable,
					     SP7350_TCON_RGB_ADJ_CP_SIZE);
		sp7350_tcon_rgb_adjust_cp_set(SP7350_TCON_RGB_ADJ_CHANNEL_B_EN,
					     tmpcptable, tmpcptable,
					     SP7350_TCON_RGB_ADJ_CP_SIZE);
		sp7350_tcon_rgb_adjust_slope_set(SP7350_TCON_RGB_ADJ_CHANNEL_R_EN,
					       tmpslopetable,
					       SP7350_TCON_RGB_ADJ_SLOPE_SIZE);
		sp7350_tcon_rgb_adjust_slope_set(SP7350_TCON_RGB_ADJ_CHANNEL_G_EN,
					       tmpslopetable,
					       SP7350_TCON_RGB_ADJ_SLOPE_SIZE);
		sp7350_tcon_rgb_adjust_slope_set(SP7350_TCON_RGB_ADJ_CHANNEL_B_EN,
					       tmpslopetable,
					       SP7350_TCON_RGB_ADJ_SLOPE_SIZE);
		sp7350_tcon_rgb_adjust_enable(channel_sel);
		msleep(300);
		sp7350_tcon_rgb_adjust_cp_get(SP7350_TCON_RGB_ADJ_CHANNEL_R_EN,
					     tmpcpsrctable, tmpcpsdttable,
					     SP7350_TCON_RGB_ADJ_CP_SIZE);
		if (memcmp(tmpcptable, tmpcpsrctable,
			   SP7350_TCON_RGB_ADJ_CP_SIZE)) {
			pr_info(" RGB Adjust cp source R update fail.\n");
			break;
		}
		if (memcmp(tmpcptable, tmpcpsdttable,
			   SP7350_TCON_RGB_ADJ_CP_SIZE)) {
			pr_info(" RGB Adjust cp dest R update fail.\n");
			break;
		}
		sp7350_tcon_rgb_adjust_cp_get(SP7350_TCON_RGB_ADJ_CHANNEL_G_EN,
					     tmpcpsrctable, tmpcpsdttable,
					     SP7350_TCON_RGB_ADJ_CP_SIZE);
		if (memcmp(tmpcptable, tmpcpsrctable,
			   SP7350_TCON_RGB_ADJ_CP_SIZE)) {
			pr_info(" RGB Adjust cp source G update fail.\n");
			break;
		}
		if (memcmp(tmpcptable, tmpcpsdttable,
			   SP7350_TCON_RGB_ADJ_CP_SIZE)) {
			pr_info(" RGB Adjust cp dest G update fail.\n");
			break;
		}
		sp7350_tcon_rgb_adjust_cp_get(SP7350_TCON_RGB_ADJ_CHANNEL_B_EN,
					     tmpcpsrctable, tmpcpsdttable,
					     SP7350_TCON_RGB_ADJ_CP_SIZE);
		if (memcmp(tmpcptable, tmpcpsrctable,
			   SP7350_TCON_RGB_ADJ_CP_SIZE)) {
			pr_info(" RGB Adjust cp source B update fail.\n");
			break;
		}
		if (memcmp(tmpcptable, tmpcpsdttable,
			   SP7350_TCON_RGB_ADJ_CP_SIZE)) {
			pr_info(" RGB Adjust cp dest B update fail.\n");
			break;
		}
		sp7350_tcon_rgb_adjust_slope_get(SP7350_TCON_RGB_ADJ_CHANNEL_R_EN,
					       tmpslopetable2,
					       SP7350_TCON_RGB_ADJ_SLOPE_SIZE);
		if (memcmp(tmpslopetable, tmpslopetable2,
			   SP7350_TCON_RGB_ADJ_SLOPE_SIZE)) {
			pr_info(" RGB Adjust slope R update fail.\n");
			break;
		}
		sp7350_tcon_rgb_adjust_slope_get(SP7350_TCON_RGB_ADJ_CHANNEL_G_EN,
					       tmpslopetable2,
					       SP7350_TCON_RGB_ADJ_SLOPE_SIZE);
		if (memcmp(tmpslopetable, tmpslopetable2,
			   SP7350_TCON_RGB_ADJ_SLOPE_SIZE)) {
			pr_info(" RGB Adjust slope G update fail.\n");
			break;
		}
		sp7350_tcon_rgb_adjust_slope_get(SP7350_TCON_RGB_ADJ_CHANNEL_B_EN,
					       tmpslopetable2,
					       SP7350_TCON_RGB_ADJ_SLOPE_SIZE);
		if (memcmp(tmpslopetable, tmpslopetable2,
			   SP7350_TCON_RGB_ADJ_SLOPE_SIZE)) {
			pr_info(" RGB Adjust slope B update fail.\n");
			break;
		}
	}
	sp7350_tcon_rgb_adjust_enable(0);
}

int sunplus_disp_mon_open_show(struct seq_file *m, void *v)
{
	return 0;
}

int sunplus_disp_mon_open(struct inode *inode, struct file *file)
{
	return single_open(file, sunplus_disp_mon_open_show, NULL);
}

static ssize_t sunplus_disp_mon_write(struct file *filp, const char __user *buffer,
				     size_t len, loff_t *f_pos)
{
	char pbuf[256];
	char *tmpbuf = pbuf;

	if (!capable(CAP_SYS_ADMIN))
		return -EPERM;

	if (len > sizeof(pbuf)) {
		pr_err("intput error len:%d!\n", (int)len);
		return -ENOSPC;
	}
	if (copy_from_user(tmpbuf, buffer, len))
		return -EFAULT;
	if (len == 0)
		tmpbuf[len] = '\0';
	else
		tmpbuf[len - 1] = '\0';
	if (!strncasecmp(tmpbuf, "dispmon", 7))
		sunplus_debug_cmd(tmpbuf + 7);
	return len;
}

const struct proc_ops sp_disp_mon_proc_ops = {
	.proc_open = sunplus_disp_mon_open,
	.proc_write = sunplus_disp_mon_write,
	.proc_read = seq_read,
	.proc_lseek = seq_lseek,
	.proc_release = single_release,
};

static int set_debug_cmd(const char *val, const struct kernel_param *kp)
{
	if (!capable(CAP_SYS_ADMIN))
		return -EPERM;
	sunplus_debug_cmd((char *)val);
	return 0;
}

static const struct kernel_param_ops debug_param_ops = {
	.set = set_debug_cmd,
};
module_param_cb(debug, &debug_param_ops, NULL, 0644);
MODULE_PARM_DESC(debug, "SP7350 display debug test");
#endif /* CONFIG_DRM_SP7350_DISP_DEBUG */