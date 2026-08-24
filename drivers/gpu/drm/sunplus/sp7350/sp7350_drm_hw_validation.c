// SPDX-License-Identifier: GPL-2.0+
//
// Sunplus SP7350 SoC DRM display hardware validation helpers.
//
// These register-level test hooks are driven by the "/proc/disp_mon" debug
// command (see sunplus_debug_cmd() in sp7350_drm_debugfs.c) and are meant to
// exercise display IP features which are hard to reach through the normal
// DRM atomic/commit path. They mirror the legacy display driver functions in
// drivers/media/platform/sunplus/display/sp7350/sp7350_disp_debug.c and the
// per-block legacy files, but are reimplemented against the DRM register
// base (sp_dev->crtc_regs) and the DSI/MIPITX register base obtained from
// the DSI component.
//
// The whole file is compiled only when CONFIG_DRM_SP7350_DISP_DEBUG is set
// and must not be part of a normal (non-debug) build.

#include <linux/bitfield.h>
#include <linux/compiler.h>
#include <linux/delay.h>
#include <linux/io.h>
#include <linux/math.h>
#include <linux/string.h>

#include <drm/drm_crtc.h>
#include <drm/drm_vblank.h>

#include "sp7350_drm_drv.h"
#include "sp7350_drm_regs.h"
#include "sp7350_drm_debugfs.h"

#define C3V_DISP_TCON_GAMMA_WORKAROUND_EN  1

/* ------------------------------------------------------------------------
 * Register base accessors.
 */
static struct sp7350_dev *hw_validation_dev;

void sp7350_hw_validation_register(struct drm_device *drm)
{
	hw_validation_dev = to_sp7350_dev(drm);
}

void sp7350_hw_validation_unregister(struct drm_device *drm)
{
	hw_validation_dev = NULL;
}

static inline void __iomem *hwv_base(void)
{
	return hw_validation_dev ? hw_validation_dev->crtc_regs : NULL;
}

/* Forward declaration for cross-subsystem calls (dmix_layer_init calls tgen_input_adjust). */
void sp7350_tgen_input_adjust(int tgen_input_adj, u32 adj_value);

static inline void __iomem *hwv_mipitx_base(void)
{
	return hw_validation_dev ?
		sp7350_mipitx_debug_regs_get(&hw_validation_dev->base) :
		NULL;
}

static inline void __iomem *hwv_ao_moon3_base(void)
{
	return hw_validation_dev ?
		sp7350_mipitx_debug_ao_moon3_get(&hw_validation_dev->base) :
		NULL;
}

/* ------------------------------------------------------------------------
 * VPP / IMGREAD / VSCL / VPOST
 */
static const char * const imgread_fmt_sel[] = {
	"RGB888(X)", "RGB565(X)", "YUY2", "NV16",
	"Y-only(X)", "4 bytes(X)", "NV24", "NV12"
};

void sp7350_vpp_bist_info(void)
{
	void __iomem *base = hwv_base();
	u32 value, vpp_layer_en;
	u32 img_bist_en, img_bist_mode;
	u32 vscl_bist_en, vscl_bist_mode;

	if (!base)
		return;

	value = readl(base + IMGREAD_GLOBAL_CONTROL);
	vpp_layer_en = FIELD_GET(GENMASK(31, 31), value);
	value = readl(base + IMGREAD_CONFIG);
	img_bist_en = FIELD_GET(GENMASK(5, 5), value);
	img_bist_mode = FIELD_GET(GENMASK(4, 4), value);
	value = readl(base + VSCL_CONFIG2);
	vscl_bist_en = FIELD_GET(GENMASK(7, 7), value);
	vscl_bist_mode = FIELD_GET(GENMASK(8, 8), value);

	pr_info("VPP G185 G186 BIST info\n");
	pr_info("  IMGREAD[layer%s][bist%s]: %s\n",
		vpp_layer_en ? "EN " : "DIS",
		vpp_layer_en ? (img_bist_en ? "ON " : "OFF") : "OFF",
		img_bist_mode ? "Border" : "COLORBAR");
	pr_info("     VSCL[layer%s][bist%s]: %s\n",
		vpp_layer_en ? "EN " : "DIS",
		vpp_layer_en ? (vscl_bist_en ? "ON " : "OFF") : "OFF",
		vscl_bist_mode ? "Border" : "COLORBAR");
}

void sp7350_vpp_decrypt_info(void)
{
	pr_info("VPP G185-G188 reg decryption\n");
	sp7350_vpp_imgread_resolution_chk();
	sp7350_vpp_vscl_resolution_chk();
}

void sp7350_vpp_imgread_resolution_chk(void)
{
	void __iomem *base = hwv_base();
	u32 vpp_layer_en, img_bist_en, img_bist_mode;
	u32 img_yc_swap, img_uv_swap, img_fmt_sel;
	u32 value1, value2;

	if (!base)
		return;

	value1 = readl(base + IMGREAD_GLOBAL_CONTROL);
	vpp_layer_en = FIELD_GET(GENMASK(31, 31), value1);
	value1 = readl(base + IMGREAD_CONFIG);
	img_fmt_sel = FIELD_GET(GENMASK(18, 16), value1);
	img_yc_swap = FIELD_GET(GENMASK(12, 12), value1);
	img_uv_swap = FIELD_GET(GENMASK(11, 11), value1);
	img_bist_en = FIELD_GET(GENMASK(5, 5), value1);
	img_bist_mode = FIELD_GET(GENMASK(4, 4), value1);

	pr_info("VPP G185 Resolution chk\n");
	pr_info("  IMGREAD[layer%s][bist%s]: %s\n",
		vpp_layer_en ? "EN " : "DIS",
		vpp_layer_en ? (img_bist_en ? "ON " : "OFF") : "OFF",
		img_bist_mode ? "Border" : "COLORBAR");
	pr_info("    YC_SWAP[%s]UV_SWAP[%s] UPDN_FLIP[%s]\n",
		FIELD_GET(GENMASK(12, 12), value1) ? "En " : "Dis",
		FIELD_GET(GENMASK(11, 11), value1) ? "En " : "Dis",
		FIELD_GET(GENMASK(7, 7), value1) ? "En " : "Dis");
	if ((img_yc_swap == 1) && (img_uv_swap == 0) && (img_fmt_sel == 2))
		pr_info("    IMGREAD_FMT_SEL: %s (UYVY)\n",
			imgread_fmt_sel[FIELD_GET(GENMASK(18, 16), value1)]);
	else
		pr_info("    IMGREAD_FMT_SEL: %s\n",
			imgread_fmt_sel[FIELD_GET(GENMASK(18, 16), value1)]);

	value1 = readl(base + IMGREAD_CROP_START);
	value2 = readl(base + IMGREAD_FRAME_SIZE);
	pr_info("    W_OFS %04ld(0x%04lx) W %04ld(0x%04lx)\n",
		FIELD_GET(GENMASK(12, 0), value1),
		FIELD_GET(GENMASK(12, 0), value1),
		FIELD_GET(GENMASK(12, 0), value2),
		FIELD_GET(GENMASK(12, 0), value2));
	pr_info("    H_OFS %04ld(0x%04lx) H %04ld(0x%04lx)\n",
		FIELD_GET(GENMASK(27, 16), value1),
		FIELD_GET(GENMASK(27, 16), value1),
		FIELD_GET(GENMASK(27, 16), value2),
		FIELD_GET(GENMASK(27, 16), value2));
	value1 = readl(base + IMGREAD_LINE_STRIDE_SIZE);
	pr_info("    LINE_STRIDE SIZE1 %04ld(0x%04lx)\n",
		FIELD_GET(GENMASK(13, 0), value1),
		FIELD_GET(GENMASK(13, 0), value1));
	pr_info("    LINE_STRIDE SIZE2 %04ld(0x%04lx)\n",
		FIELD_GET(GENMASK(29, 16), value1),
		FIELD_GET(GENMASK(29, 16), value1));
	value1 = readl(base + IMGREAD_DATA_ADDRESS_1);
	value2 = readl(base + IMGREAD_DATA_ADDRESS_2);
	pr_info("    ADDR1(0x%08lx) ADDR2(0x%04lx)\n",
		FIELD_GET(GENMASK(31, 0), value1),
		FIELD_GET(GENMASK(31, 0), value2));
}

void sp7350_vpp_vscl_resolution_chk(void)
{
	void __iomem *base = hwv_base();
	u32 value1, value2;
	u32 vpp_layer_en, vscl_bist_en, vscl_bist_mode;
	u32 vscl_xlen, vscl_ylen, vscl_output_w, vscl_output_h;

	if (!base)
		return;

	pr_info("VPP G186 G187 Resolution chk\n");
	value1 = readl(base + IMGREAD_GLOBAL_CONTROL);
	vpp_layer_en = FIELD_GET(GENMASK(31, 31), value1);
	value2 = readl(base + VSCL_CONFIG2);
	vscl_bist_en = FIELD_GET(GENMASK(7, 7), value2);
	vscl_bist_mode = FIELD_GET(GENMASK(8, 8), value2);

	pr_info("    VSCL[layer%s][bist%s]: %s\n",
		vpp_layer_en ? "EN " : "DIS",
		vpp_layer_en ? (vscl_bist_en ? "ON " : "OFF") : "OFF",
		vscl_bist_mode ? "Border" : "COLORBAR");

	value1 = readl(base + VSCL_ACTRL_I_XLEN);
	value2 = readl(base + VSCL_ACTRL_I_YLEN);
	pr_info("    ACTRL XLEN %04ld(0x%04lx) YLEN %04ld(0x%04lx)\n",
		FIELD_GET(GENMASK(12, 0), value1),
		FIELD_GET(GENMASK(12, 0), value1),
		FIELD_GET(GENMASK(11, 0), value2),
		FIELD_GET(GENMASK(11, 0), value2));
	value1 = readl(base + VSCL_ACTRL_S_XSTART);
	value2 = readl(base + VSCL_ACTRL_S_YSTART);
	pr_info("    ACTRL ST_X %04ld(0x%04lx) ST_Y %04ld(0x%04lx)\n",
		FIELD_GET(GENMASK(12, 0), value1),
		FIELD_GET(GENMASK(12, 0), value1),
		FIELD_GET(GENMASK(11, 0), value2),
		FIELD_GET(GENMASK(11, 0), value2));
	vscl_xlen = readl(base + VSCL_ACTRL_S_XLEN);
	vscl_ylen = readl(base + VSCL_ACTRL_S_YLEN);
	pr_info("    ACTRL OT_X %04ld(0x%04lx) OT_Y %04ld(0x%04lx)\n",
		FIELD_GET(GENMASK(12, 0), vscl_xlen),
		FIELD_GET(GENMASK(12, 0), vscl_xlen),
		FIELD_GET(GENMASK(11, 0), vscl_ylen),
		FIELD_GET(GENMASK(11, 0), vscl_ylen));

	value1 = readl(base + VSCL_DCTRL_O_XLEN);
	value2 = readl(base + VSCL_DCTRL_O_YLEN);
	pr_info("    DCTRL XLEN %04ld(0x%04lx) YLEN %04ld(0x%04lx)\n",
		FIELD_GET(GENMASK(12, 0), value1),
		FIELD_GET(GENMASK(12, 0), value1),
		FIELD_GET(GENMASK(11, 0), value2),
		FIELD_GET(GENMASK(11, 0), value2));
	value1 = readl(base + VSCL_DCTRL_D_XSTART);
	value2 = readl(base + VSCL_DCTRL_D_YSTART);
	pr_info("    DCTRL ST_X %04ld(0x%04lx) ST_Y %04ld(0x%04lx)\n",
		FIELD_GET(GENMASK(12, 0), value1),
		FIELD_GET(GENMASK(12, 0), value1),
		FIELD_GET(GENMASK(11, 0), value2),
		FIELD_GET(GENMASK(11, 0), value2));
	vscl_output_w = readl(base + VSCL_DCTRL_D_XLEN);
	vscl_output_h = readl(base + VSCL_DCTRL_D_YLEN);
	pr_info("    DCTRL OT_X %04ld(0x%04lx) OT_Y %04ld(0x%04lx)\n",
		FIELD_GET(GENMASK(12, 0), vscl_output_w),
		FIELD_GET(GENMASK(12, 0), vscl_output_w),
		FIELD_GET(GENMASK(11, 0), vscl_output_h),
		FIELD_GET(GENMASK(11, 0), vscl_output_h));

	pr_info("    (x-axis, y-axis) = (%02d.%03d x,%02d.%03d x) \n",
		vscl_output_w / vscl_xlen,
		(vscl_output_w * 1000 / vscl_xlen) -
			(vscl_output_w / vscl_xlen) * 1000,
		vscl_output_h / vscl_ylen,
		(vscl_output_h * 1000 / vscl_ylen) -
			(vscl_output_h / vscl_ylen) * 1000);

	value1 = readl(base + VSCL_HINT_CTRL);
	value2 = readl(base + VSCL_VINT_CTRL);
	pr_info("  HINT_CTRL / VINT_CTRL : 0x%04x 0x%04x\n", value1, value2);
	value1 = readl(base + VSCL_HINT_HFACTOR_HIGH);
	value2 = readl(base + VSCL_HINT_HFACTOR_LOW);
	pr_info("    HFACTOR_(HIGH/LOW): (0x%04x 0x%04x)\n", value1, value2);
	pr_info("    hfactor: %08ld (0x%04lx)\n",
		((FIELD_GET(GENMASK(8, 0), value1) << 16) +
		 FIELD_GET(GENMASK(15, 0), value2)),
		((FIELD_GET(GENMASK(8, 0), value1) << 16) +
		 FIELD_GET(GENMASK(15, 0), value2)));
	value1 = readl(base + VSCL_HINT_INITF_HIGH);
	value2 = readl(base + VSCL_HINT_INITF_LOW);
	pr_info("    HINITF_(HIGH/LOW) : (0x%04x 0x%04x)\n", value1, value2);
	pr_info("    hinitf: %s %08ld (0x%04lx)\n",
		(FIELD_GET(GENMASK(6, 6), value1) ? "[plus ]" : "[minux]"),
		((FIELD_GET(GENMASK(5, 0), value1) << 16) +
		 FIELD_GET(GENMASK(15, 0), value2)),
		((FIELD_GET(GENMASK(5, 0), value1) << 16) +
		 FIELD_GET(GENMASK(15, 0), value2)));
	value1 = readl(base + VSCL_VINT_VFACTOR_HIGH);
	value2 = readl(base + VSCL_VINT_VFACTOR_LOW);
	pr_info("    VFACTOR_(HIGH/LOW): (0x%04x 0x%04x)\n", value1, value2);
	pr_info("    vfactor: %08ld (0x%04lx)\n",
		((FIELD_GET(GENMASK(8, 0), value1) << 16) +
		 FIELD_GET(GENMASK(15, 0), value2)),
		((FIELD_GET(GENMASK(8, 0), value1) << 16) +
		 FIELD_GET(GENMASK(15, 0), value2)));
	value1 = readl(base + VSCL_VINT_INITF_HIGH);
	value2 = readl(base + VSCL_VINT_INITF_LOW);
	pr_info("    VINITF_(HIGH/LOW) : (0x%04x 0x%04x)\n", value1, value2);
	pr_info("    vinitf: %s %08ld (0x%04lx)\n",
		(FIELD_GET(GENMASK(6, 6), value1) ? "[plus ]" : "[minux]"),
		((FIELD_GET(GENMASK(5, 0), value1) << 16) +
		 FIELD_GET(GENMASK(15, 0), value2)),
		((FIELD_GET(GENMASK(5, 0), value1) << 16) +
		 FIELD_GET(GENMASK(15, 0), value2)));
}

void sp7350_vpp_layer_onoff(int onoff)
{
	void __iomem *base = hwv_base();
	u32 value;

	if (!base)
		return;

	value = readl(base + IMGREAD_GLOBAL_CONTROL);
	if (onoff)
		value |= SP7350_VPP_IMGREAD_FETCH_EN;
	else
		value &= ~SP7350_VPP_IMGREAD_FETCH_EN;
	writel(value, base + IMGREAD_GLOBAL_CONTROL);
}

void sp7350_vpp_bist_set(int img_vscl_sel, int bist_en, int vpp_bist_type)
{
	void __iomem *base = hwv_base();
	u32 value;

	if (!base)
		return;

	if (img_vscl_sel == 0) {
		pr_info("sp7350_vpp_bist_set: VPP0 for imgread\n");
		value = readl(base + IMGREAD_CONFIG);
		value &= ~SP7350_VPP_IMGREAD_BIST_MASK;
		value |= SP7350_VPP_IMGREAD_DATA_FMT_SEL(SP7350_VPP_IMGREAD_DATA_FMT_YUY2);
		writel((value | (bist_en << 5) | (vpp_bist_type << 4)),
		       base + IMGREAD_CONFIG);
	} else if (img_vscl_sel == 1) {
		pr_info("sp7350_vpp_bist_set: VPP0 for vscl\n");
		value = readl(base + VSCL_CONFIG2);
		value &= ~SP7350_VPP_VSCL_BIST_MASK;
		writel((value | (bist_en << 7) | (vpp_bist_type << 8)),
		       base + VSCL_CONFIG2);
	} else {
		pr_info("sp7350_vpp_bist_set: undef\n");
	}
}

/* ------------------------------------------------------------------------
 * OSD
 */
static const char * const osd_layer_name[] = { "OSD0", "OSD1", "OSD2", "OSD3" };

void sp7350_osd_decrypt_info(void)
{
	void __iomem *base = hwv_base();
	u32 value1, value2, value3, value4;
	u32 value5, value6, value7, value8;
	u32 osd0_value, osd1_value, osd2_value, osd3_value;

	if (!base)
		return;

	pr_info("OSD Layer info\n");
	pr_info("       OSD0       OSD1       OSD2       OSD3\n");
	value1 = readl(base + (0 << 7) + OSD_EN);
	value2 = readl(base + (1 << 7) + OSD_EN);
	value3 = readl(base + (2 << 7) + OSD_EN);
	value4 = readl(base + (3 << 7) + OSD_EN);
	pr_info("OSD_EN[%s] [%s] [%s] [%s]\n",
		FIELD_GET(GENMASK(0, 0), value1) ? "---En --" : "---Dis--",
		FIELD_GET(GENMASK(0, 0), value2) ? "---En --" : "---Dis--",
		FIELD_GET(GENMASK(0, 0), value3) ? "---En --" : "---Dis--",
		FIELD_GET(GENMASK(0, 0), value4) ? "---En --" : "---Dis--");

	value1 = readl(base + (0 << 7) + OSD_BIST_CTRL);
	value2 = readl(base + (1 << 7) + OSD_BIST_CTRL);
	value3 = readl(base + (2 << 7) + OSD_BIST_CTRL);
	value4 = readl(base + (3 << 7) + OSD_BIST_CTRL);
	pr_info("BIST  0x%08x 0x%08x 0x%08x 0x%08x\n",
		value1, value2, value3, value4);

	osd0_value = readl(base + (0 << 7) + OSD_CTRL);
	osd1_value = readl(base + (1 << 7) + OSD_CTRL);
	osd2_value = readl(base + (2 << 7) + OSD_CTRL);
	osd3_value = readl(base + (3 << 7) + OSD_CTRL);
	pr_info("CTRL  0x%08x 0x%08x 0x%08x 0x%08x\n",
		osd0_value, osd1_value, osd2_value, osd3_value);

	value1 = readl(base + (0 << 7) + OSD_BASE_ADDR);
	value2 = readl(base + (1 << 7) + OSD_BASE_ADDR);
	value3 = readl(base + (2 << 7) + OSD_BASE_ADDR);
	value4 = readl(base + (3 << 7) + OSD_BASE_ADDR);
	pr_info("ADDR  0x%08x 0x%08x 0x%08x 0x%08x\n",
		value1, value2, value3, value4);

	pr_info("HEADER list\n");
	value1 = readl(base + (0 << 7) + OSD_BUS_MONITOR_H);
	value2 = readl(base + (0 << 7) + OSD_BUS_MONITOR_L);
	value3 = readl(base + (1 << 7) + OSD_BUS_MONITOR_H);
	value4 = readl(base + (1 << 7) + OSD_BUS_MONITOR_L);
	value5 = readl(base + (2 << 7) + OSD_BUS_MONITOR_H);
	value6 = readl(base + (2 << 7) + OSD_BUS_MONITOR_L);
	value7 = readl(base + (3 << 7) + OSD_BUS_MONITOR_H);
	value8 = readl(base + (3 << 7) + OSD_BUS_MONITOR_L);
	pr_info("HDR[0]0x%08x 0x%08x 0x%08x 0x%08x\n",
		value1, value3, value5, value7);
	pr_info("HDR[1]0x%08x 0x%08x 0x%08x 0x%08x\n",
		value2, value4, value6, value8);

	pr_info("     Offset(W/H) (Width  /  Height)\n");
	value1 = readl(base + (0 << 7) + OSD_HVLD_OFFSET);
	value2 = readl(base + (0 << 7) + OSD_HVLD_WIDTH);
	value3 = readl(base + (0 << 7) + OSD_VVLD_OFFSET);
	value4 = readl(base + (0 << 7) + OSD_VVLD_HEIGHT);
	pr_info("OSD0 %04d %04d, %04d(0x%04x) %04d(0x%04x)\n",
		value1, value3, value2, value2, value4, value4);

	value1 = readl(base + (1 << 7) + OSD_HVLD_OFFSET);
	value2 = readl(base + (1 << 7) + OSD_HVLD_WIDTH);
	value3 = readl(base + (1 << 7) + OSD_VVLD_OFFSET);
	value4 = readl(base + (1 << 7) + OSD_VVLD_HEIGHT);
	pr_info("OSD1 %04d %04d, %04d(0x%04x) %04d(0x%04x)\n",
		value1, value3, value2, value2, value4, value4);

	value1 = readl(base + (2 << 7) + OSD_HVLD_OFFSET);
	value2 = readl(base + (2 << 7) + OSD_HVLD_WIDTH);
	value3 = readl(base + (2 << 7) + OSD_VVLD_OFFSET);
	value4 = readl(base + (2 << 7) + OSD_VVLD_HEIGHT);
	pr_info("OSD2 %04d %04d, %04d(0x%04x) %04d(0x%04x)\n",
		value1, value3, value2, value2, value4, value4);

	value1 = readl(base + (3 << 7) + OSD_HVLD_OFFSET);
	value2 = readl(base + (3 << 7) + OSD_HVLD_WIDTH);
	value3 = readl(base + (3 << 7) + OSD_VVLD_OFFSET);
	value4 = readl(base + (3 << 7) + OSD_VVLD_HEIGHT);
	pr_info("OSD3 %04d %04d, %04d(0x%04x) %04d(0x%04x)\n",
		value1, value3, value2, value2, value4, value4);
}

void sp7350_osd_resolution_chk(void)
{
	void __iomem *base = hwv_base();
	u32 value1, value2, value3, value4;
	u32 value5, value6, value7, value8;
	u32 osd0_value, osd1_value, osd2_value, osd3_value;

	if (!base)
		return;

	pr_info("OSD Layer resolution chk\n");
	pr_info("       OSD0       OSD1       OSD2       OSD3\n");
	value1 = readl(base + (0 << 7) + OSD_EN);
	value2 = readl(base + (1 << 7) + OSD_EN);
	value3 = readl(base + (2 << 7) + OSD_EN);
	value4 = readl(base + (3 << 7) + OSD_EN);
	pr_info("OSD_EN[%s] [%s] [%s] [%s]\n",
		FIELD_GET(GENMASK(0, 0), value1) ? "---En --" : "---Dis--",
		FIELD_GET(GENMASK(0, 0), value2) ? "---En --" : "---Dis--",
		FIELD_GET(GENMASK(0, 0), value3) ? "---En --" : "---Dis--",
		FIELD_GET(GENMASK(0, 0), value4) ? "---En --" : "---Dis--");

	value1 = readl(base + (0 << 7) + OSD_BIST_CTRL);
	value2 = readl(base + (1 << 7) + OSD_BIST_CTRL);
	value3 = readl(base + (2 << 7) + OSD_BIST_CTRL);
	value4 = readl(base + (3 << 7) + OSD_BIST_CTRL);
	pr_info("BIST  0x%08x 0x%08x 0x%08x 0x%08x\n",
		value1, value2, value3, value4);

	osd0_value = readl(base + (0 << 7) + OSD_CTRL);
	osd1_value = readl(base + (1 << 7) + OSD_CTRL);
	osd2_value = readl(base + (2 << 7) + OSD_CTRL);
	osd3_value = readl(base + (3 << 7) + OSD_CTRL);
	pr_info("CTRL  0x%08x 0x%08x 0x%08x 0x%08x\n",
		osd0_value, osd1_value, osd2_value, osd3_value);

	value1 = readl(base + (0 << 7) + OSD_BASE_ADDR);
	value2 = readl(base + (1 << 7) + OSD_BASE_ADDR);
	value3 = readl(base + (2 << 7) + OSD_BASE_ADDR);
	value4 = readl(base + (3 << 7) + OSD_BASE_ADDR);
	pr_info("ADDR  0x%08x 0x%08x 0x%08x 0x%08x\n",
		value1, value2, value3, value4);

	pr_info("HEADER list\n");
	value1 = readl(base + (0 << 7) + OSD_BUS_MONITOR_H);
	value2 = readl(base + (0 << 7) + OSD_BUS_MONITOR_L);
	value3 = readl(base + (1 << 7) + OSD_BUS_MONITOR_H);
	value4 = readl(base + (1 << 7) + OSD_BUS_MONITOR_L);
	value5 = readl(base + (2 << 7) + OSD_BUS_MONITOR_H);
	value6 = readl(base + (2 << 7) + OSD_BUS_MONITOR_L);
	value7 = readl(base + (3 << 7) + OSD_BUS_MONITOR_H);
	value8 = readl(base + (3 << 7) + OSD_BUS_MONITOR_L);
	pr_info("HDR[0]0x%08x 0x%08x 0x%08x 0x%08x\n",
		value1, value3, value5, value7);
	pr_info("HDR[1]0x%08x 0x%08x 0x%08x 0x%08x\n",
		value2, value4, value6, value8);

	pr_info("     Offset(W/H) (Width   /   Height)\n");
	value1 = readl(base + (0 << 7) + OSD_HVLD_OFFSET);
	value2 = readl(base + (0 << 7) + OSD_HVLD_WIDTH);
	value3 = readl(base + (0 << 7) + OSD_VVLD_OFFSET);
	value4 = readl(base + (0 << 7) + OSD_VVLD_HEIGHT);
	pr_info("  OSD0 %04d %04d, %04d(0x%04x) %04d(0x%04x)\n",
		value1, value3, value2, value2, value4, value4);

	value1 = readl(base + (1 << 7) + OSD_HVLD_OFFSET);
	value2 = readl(base + (1 << 7) + OSD_HVLD_WIDTH);
	value3 = readl(base + (1 << 7) + OSD_VVLD_OFFSET);
	value4 = readl(base + (1 << 7) + OSD_VVLD_HEIGHT);
	pr_info("  OSD1 %04d %04d, %04d(0x%04x) %04d(0x%04x)\n",
		value1, value3, value2, value2, value4, value4);

	value1 = readl(base + (2 << 7) + OSD_HVLD_OFFSET);
	value2 = readl(base + (2 << 7) + OSD_HVLD_WIDTH);
	value3 = readl(base + (2 << 7) + OSD_VVLD_OFFSET);
	value4 = readl(base + (2 << 7) + OSD_VVLD_HEIGHT);
	pr_info("  OSD2 %04d %04d, %04d(0x%04x) %04d(0x%04x)\n",
		value1, value3, value2, value2, value4, value4);

	value1 = readl(base + (3 << 7) + OSD_HVLD_OFFSET);
	value2 = readl(base + (3 << 7) + OSD_HVLD_WIDTH);
	value3 = readl(base + (3 << 7) + OSD_VVLD_OFFSET);
	value4 = readl(base + (3 << 7) + OSD_VVLD_HEIGHT);
	pr_info("  OSD3 %04d %04d, %04d(0x%04x) %04d(0x%04x)\n",
		value1, value3, value2, value2, value4, value4);
}

void sp7350_osd_bist_info(void)
{
	void __iomem *base = hwv_base();
	u32 value, value1, value2, value3, value4;
	u32 osd0_layer_en, osd1_layer_en, osd2_layer_en, osd3_layer_en;
	u32 osd0_bist_en, osd1_bist_en, osd2_bist_en, osd3_bist_en;
	u32 osd0_bist_mode, osd1_bist_mode, osd2_bist_mode, osd3_bist_mode;

	if (!base)
		return;

	value = readl(base + (0 << 7) + OSD_EN);
	osd0_layer_en = FIELD_GET(GENMASK(0, 0), value);
	value = readl(base + (1 << 7) + OSD_EN);
	osd1_layer_en = FIELD_GET(GENMASK(0, 0), value);
	value = readl(base + (2 << 7) + OSD_EN);
	osd2_layer_en = FIELD_GET(GENMASK(0, 0), value);
	value = readl(base + (3 << 7) + OSD_EN);
	osd3_layer_en = FIELD_GET(GENMASK(0, 0), value);

	value1 = readl(base + (0 << 7) + OSD_BIST_CTRL);
	osd0_bist_en = FIELD_GET(GENMASK(7, 7), value1);
	osd0_bist_mode = FIELD_GET(GENMASK(6, 6), value1);
	value2 = readl(base + (1 << 7) + OSD_BIST_CTRL);
	osd1_bist_en = FIELD_GET(GENMASK(7, 7), value2);
	osd1_bist_mode = FIELD_GET(GENMASK(6, 6), value2);
	value3 = readl(base + (2 << 7) + OSD_BIST_CTRL);
	osd2_bist_en = FIELD_GET(GENMASK(7, 7), value3);
	osd2_bist_mode = FIELD_GET(GENMASK(6, 6), value3);
	value4 = readl(base + (3 << 7) + OSD_BIST_CTRL);
	osd3_bist_en = FIELD_GET(GENMASK(7, 7), value4);
	osd3_bist_mode = FIELD_GET(GENMASK(6, 6), value4);

	pr_info("OSD G189-G192 BIST info\n");
	pr_info("     OSD0[layer%s][bist%s]: %s\n",
		osd0_layer_en ? "EN " : "DIS",
		osd0_bist_en ? "ON " : "OFF",
		osd0_bist_mode ? "Border" : "COLORBAR");
	pr_info("     OSD1[layer%s][bist%s]: %s\n",
		osd1_layer_en ? "EN " : "DIS",
		osd1_bist_en ? "ON " : "OFF",
		osd1_bist_mode ? "Border" : "COLORBAR");
	pr_info("     OSD2[layer%s][bist%s]: %s\n",
		osd2_layer_en ? "EN " : "DIS",
		osd2_bist_en ? "ON " : "OFF",
		osd2_bist_mode ? "Border" : "COLORBAR");
	pr_info("     OSD3[layer%s][bist%s]: %s\n",
		osd3_layer_en ? "EN " : "DIS",
		osd3_bist_en ? "ON " : "OFF",
		osd3_bist_mode ? "Border" : "COLORBAR");
}

void sp7350_osd_bist_set(int osd_layer_sel, int bist_en, int osd_bist_type)
{
	void __iomem *base = hwv_base();
	u32 value;

	if (!base || osd_layer_sel < 0 || osd_layer_sel > 3)
		return;

	pr_info("sp7350_osd_bist_set: %s\n", osd_layer_name[osd_layer_sel]);
	value = readl(base + (osd_layer_sel << 7) + OSD_BIST_CTRL);
	value &= ~SP7350_OSD_BIST_MASK;
	value |= SP7350_OSD_BIST_EN(bist_en) | SP7350_OSD_BIST_TYPE(osd_bist_type);
	writel(value, base + (osd_layer_sel << 7) + OSD_BIST_CTRL);
}

void sp7350_osd_layer_onoff(int osd_layer_sel, int onoff)
{
	void __iomem *base = hwv_base();
	u32 value;

	if (!base || osd_layer_sel < 0 || osd_layer_sel > 3)
		return;

	pr_info("sp7350_osd_layer: %s %s\n",
		osd_layer_name[osd_layer_sel], onoff ? "ON" : "OFF");
	value = readl(base + (osd_layer_sel << 7) + OSD_EN);
	value &= ~SP7350_OSD_EN_MASK;
	value |= SP7350_OSD_EN(onoff);
	writel(value, base + (osd_layer_sel << 7) + OSD_EN);
}

void sp7350_osd_header_show(void)
{
	void __iomem *base = hwv_base();
	u32 *osd0_header, *osd1_header, *osd2_header, *osd3_header;
	int i;

	if (!base || !hw_validation_dev)
		return;

	pr_info("  --- osd base addr ---\n");
	pr_info("  0x%08x 0x%08x 0x%08x 0x%08x\n",
		readl(base + (0 << 7) + OSD_BASE_ADDR),
		readl(base + (1 << 7) + OSD_BASE_ADDR),
		readl(base + (2 << 7) + OSD_BASE_ADDR),
		readl(base + (3 << 7) + OSD_BASE_ADDR));

	osd0_header = (u32 *)hw_validation_dev->osd_hdr[0];
	osd1_header = (u32 *)hw_validation_dev->osd_hdr[1];
	osd2_header = (u32 *)hw_validation_dev->osd_hdr[2];
	osd3_header = (u32 *)hw_validation_dev->osd_hdr[3];
	pr_info("  --- osd header ---\n");
	for (i = 0; i < 8; i++)
		pr_info("  0x%08x 0x%08x 0x%08x 0x%08x\n",
			osd0_header[i], osd1_header[i],
			osd2_header[i], osd3_header[i]);

	pr_info("  --- osd width ofs ---\n");
	pr_info("  0x%08x 0x%08x 0x%08x 0x%08x\n",
		readl(base + (0 << 7) + OSD_HVLD_OFFSET),
		readl(base + (1 << 7) + OSD_HVLD_OFFSET),
		readl(base + (2 << 7) + OSD_HVLD_OFFSET),
		readl(base + (3 << 7) + OSD_HVLD_OFFSET));
	pr_info("  --- osd width ---\n");
	pr_info("  0x%08x 0x%08x 0x%08x 0x%08x\n",
		readl(base + (0 << 7) + OSD_HVLD_WIDTH),
		readl(base + (1 << 7) + OSD_HVLD_WIDTH),
		readl(base + (2 << 7) + OSD_HVLD_WIDTH),
		readl(base + (3 << 7) + OSD_HVLD_WIDTH));
	pr_info("  --- osd height ofs ---\n");
	pr_info("  0x%08x 0x%08x 0x%08x 0x%08x\n",
		readl(base + (0 << 7) + OSD_VVLD_OFFSET),
		readl(base + (1 << 7) + OSD_VVLD_OFFSET),
		readl(base + (2 << 7) + OSD_VVLD_OFFSET),
		readl(base + (3 << 7) + OSD_VVLD_OFFSET));
	pr_info("  --- osd height ---\n");
	pr_info("  0x%08x 0x%08x 0x%08x 0x%08x\n",
		readl(base + (0 << 7) + OSD_VVLD_HEIGHT),
		readl(base + (1 << 7) + OSD_VVLD_HEIGHT),
		readl(base + (2 << 7) + OSD_VVLD_HEIGHT),
		readl(base + (3 << 7) + OSD_VVLD_HEIGHT));
}

/* ------------------------------------------------------------------------
 * DMIX
 */
static const char * const dmix_layer_sel[] = {
	"VPP0", "VPP1", "VPP2", "OSD0", "OSD1", "OSD2", "OSD3", "PTG ", "none",
};
static const char * const dmix_layer_mode2[] = {
	"[+]blending", "[-]transparent", "[O]opacity", "[x]unknown",
};
static const char * const ptg_border_pattern[] = {
	"colorbar", "colorbar", "border", "region"
};
static const char * const ptg_pattern_type[] = {
	"COLORBAR", "BORDER", "SNOW", "REGION"
};
static const char * const dmix_layer_mode1[] = { "+", "-", "O", "x" };

void sp7350_dmix_decrypt_info(void)
{
	void __iomem *base = hwv_base();
	u32 value1, value2, value3;
	u32 ptg_rotate, ptg_source_sel, ptg_border_on, ptg_border_pix;
	u32 layer6_mode, layer5_mode, layer4_mode, layer3_mode, layer2_mode, layer1_mode;
	u32 layer6_sel, layer5_sel, layer4_sel, layer3_sel, layer2_sel, layer1_sel, bg_sel;

	if (!base)
		return;

	pr_info("DMIX G198 reg decryption\n");
	value1 = readl(base + DMIX_LAYER_CONFIG_0);
	layer6_sel = FIELD_GET(GENMASK(31, 28), value1);
	layer5_sel = FIELD_GET(GENMASK(27, 24), value1);
	layer4_sel = FIELD_GET(GENMASK(23, 20), value1);
	layer3_sel = FIELD_GET(GENMASK(19, 16), value1);
	layer2_sel = FIELD_GET(GENMASK(15, 12), value1);
	layer1_sel = FIELD_GET(GENMASK(11, 8), value1);
	bg_sel = FIELD_GET(GENMASK(7, 4), value1);
	pr_info("  G198.00 LayerSel 0x%08x\n", value1);
	value2 = readl(base + DMIX_LAYER_CONFIG_1);
	layer6_mode = FIELD_GET(GENMASK(11, 10), value2);
	layer5_mode = FIELD_GET(GENMASK(9, 8), value2);
	layer4_mode = FIELD_GET(GENMASK(7, 6), value2);
	layer3_mode = FIELD_GET(GENMASK(5, 4), value2);
	layer2_mode = FIELD_GET(GENMASK(3, 2), value2);
	layer1_mode = FIELD_GET(GENMASK(1, 0), value2);
	pr_info("  G198.01 LayerMode 0x%08x\n", value2);

	pr_info("    L6[%s]%s\n", dmix_layer_sel[layer6_sel], dmix_layer_mode2[layer6_mode]);
	pr_info("    L5[%s]%s\n", dmix_layer_sel[layer5_sel], dmix_layer_mode2[layer5_mode]);
	pr_info("    L4[%s]%s\n", dmix_layer_sel[layer4_sel], dmix_layer_mode2[layer4_mode]);
	pr_info("    L3[%s]%s\n", dmix_layer_sel[layer3_sel], dmix_layer_mode2[layer3_mode]);
	pr_info("    L2[%s]%s\n", dmix_layer_sel[layer2_sel], dmix_layer_mode2[layer2_mode]);
	pr_info("    L1[%s]%s\n", dmix_layer_sel[layer1_sel], dmix_layer_mode2[layer1_mode]);
	pr_info("    BG[%s][O]\n", dmix_layer_sel[bg_sel]);

	value1 = readl(base + DMIX_PTG_CONFIG_0);
	pr_info("  G198.09 PTG_CFG_0 0x%08x\n", value1);
	ptg_rotate = FIELD_GET(GENMASK(15, 15), value1);
	ptg_source_sel = FIELD_GET(GENMASK(14, 14), value1);
	ptg_border_on = FIELD_GET(GENMASK(13, 12), value1);
	ptg_border_pix = FIELD_GET(GENMASK(2, 0), value1);
	pr_info("    SRC_SEL[%s]\n", ptg_source_sel ? "snow" : "bar/bor");
	pr_info("    ROT[%s] PAT[%s] BOR_PIX:%d\n",
		ptg_rotate ? "90" : "0",
		ptg_border_pattern[ptg_border_on],
		ptg_border_pix);

	value2 = readl(base + DMIX_PTG_CONFIG_1);
	pr_info("  G198.10 PTG_CFG_1 0x%08x\n", value2);
	pr_info("    SEED2[%02ld] SEED1[%02ld] V_DOT[%02ld] H_DOT[%02ld]\n",
		FIELD_GET(GENMASK(25, 24), value2),
		FIELD_GET(GENMASK(23, 16), value2),
		FIELD_GET(GENMASK(7, 4), value2),
		FIELD_GET(GENMASK(3, 0), value2));
	value3 = readl(base + DMIX_PTG_CONFIG_2);
	pr_info("  G198.11 PTG_CFG_2 0x%08x\n", value3);
	pr_info("    Y/CB/CR (%03ld/%03ld/%03ld)(0x%02lx/0x%02lx/0x%02lx)\n",
		FIELD_GET(GENMASK(23, 16), value3),
		FIELD_GET(GENMASK(15, 8), value3),
		FIELD_GET(GENMASK(7, 0), value3),
		FIELD_GET(GENMASK(23, 16), value3),
		FIELD_GET(GENMASK(15, 8), value3),
		FIELD_GET(GENMASK(7, 0), value3));

	value1 = readl(base + DMIX_SOURCE_SEL);
	pr_info("  G198.20 DMIX_SOURCE_SEL 0x%08x\n", value1);
}

void sp7350_dmix_all_layer_info(void)
{
	void __iomem *base = hwv_base();
	u32 value1, value2;
	u32 layer6_mode, layer5_mode, layer4_mode, layer3_mode, layer2_mode, layer1_mode;
	u32 layer6_sel, layer5_sel, layer4_sel, layer3_sel, layer2_sel, layer1_sel, bg_sel;

	if (!base)
		return;

	pr_info("dmix all layer info\n");
	value1 = readl(base + DMIX_LAYER_CONFIG_0);
	layer6_sel = FIELD_GET(GENMASK(31, 28), value1);
	layer5_sel = FIELD_GET(GENMASK(27, 24), value1);
	layer4_sel = FIELD_GET(GENMASK(23, 20), value1);
	layer3_sel = FIELD_GET(GENMASK(19, 16), value1);
	layer2_sel = FIELD_GET(GENMASK(15, 12), value1);
	layer1_sel = FIELD_GET(GENMASK(11, 8), value1);
	bg_sel = FIELD_GET(GENMASK(7, 4), value1);
	value2 = readl(base + DMIX_LAYER_CONFIG_1);
	layer6_mode = FIELD_GET(GENMASK(11, 10), value2);
	layer5_mode = FIELD_GET(GENMASK(9, 8), value2);
	layer4_mode = FIELD_GET(GENMASK(7, 6), value2);
	layer3_mode = FIELD_GET(GENMASK(5, 4), value2);
	layer2_mode = FIELD_GET(GENMASK(3, 2), value2);
	layer1_mode = FIELD_GET(GENMASK(1, 0), value2);

	pr_info("    L6[%s]%s\n", dmix_layer_sel[layer6_sel], dmix_layer_mode2[layer6_mode]);
	pr_info("    L5[%s]%s\n", dmix_layer_sel[layer5_sel], dmix_layer_mode2[layer5_mode]);
	pr_info("    L4[%s]%s\n", dmix_layer_sel[layer4_sel], dmix_layer_mode2[layer4_mode]);
	pr_info("    L3[%s]%s\n", dmix_layer_sel[layer3_sel], dmix_layer_mode2[layer3_mode]);
	pr_info("    L2[%s]%s\n", dmix_layer_sel[layer2_sel], dmix_layer_mode2[layer2_mode]);
	pr_info("    L1[%s]%s\n", dmix_layer_sel[layer1_sel], dmix_layer_mode2[layer1_mode]);
	pr_info("    BG[%s][O]\n", dmix_layer_sel[bg_sel]);
}

void sp7350_dmix_bist_info(void)
{
	void __iomem *base = hwv_base();
	u32 value1, value2, value3;
	u32 ptg_rotate, ptg_source_sel, ptg_border_on, ptg_border_pix, ptg_pat_type;
	u32 layer6_mode, layer5_mode, layer4_mode, layer3_mode, layer2_mode, layer1_mode;
	u32 layer6_sel, layer5_sel, layer4_sel, layer3_sel, layer2_sel, layer1_sel, bg_sel;

	if (!base)
		return;

	pr_info("DMIX G198 BIST info\n");
	value1 = readl(base + DMIX_PTG_CONFIG_0);
	value2 = readl(base + DMIX_PTG_CONFIG_1);
	value3 = readl(base + DMIX_PTG_CONFIG_2);
	ptg_rotate = FIELD_GET(GENMASK(15, 15), value1);
	ptg_source_sel = FIELD_GET(GENMASK(14, 14), value1);
	ptg_border_on = FIELD_GET(GENMASK(13, 12), value1);
	ptg_border_pix = FIELD_GET(GENMASK(2, 0), value1);

	pr_info("  BIST CFG 0x%08x 0x%08x 0x%08x\n", value1, value2, value3);

	if (ptg_source_sel == 1)
		ptg_pat_type = 2; /* snow */
	else {
		if ((ptg_border_on == 0) || (ptg_border_on == 1))
			ptg_pat_type = 0; /* colorbar */
		else if (ptg_border_on == 2)
			ptg_pat_type = 1; /* border */
		else if (ptg_border_on == 3)
			ptg_pat_type = 3; /* region */
		else
			ptg_pat_type = 0;
	}

	pr_info("     PTG [LayerEN ][bistON ]: %s\n", ptg_pattern_type[ptg_pat_type]);
	if (ptg_pat_type == 0)
		pr_info("       BAR  [<--][ROT %s] \n", ptg_rotate ? "90" : "0");
	else if (ptg_pat_type == 1)
		pr_info("       BOR  [<--][PIX %d] \n", ptg_border_pix);
	else if (ptg_pat_type == 2)
		pr_info("       SNOW [<--][H %02ld][V %02ld] \n",
			FIELD_GET(GENMASK(3, 0), value2),
			FIELD_GET(GENMASK(7, 4), value2));
	else if (ptg_pat_type == 3)
		pr_info("       REGION [<--] \n");
	pr_info("       Y/CB/CR (0x%02lx/0x%02lx/0x%02lx)\n",
		FIELD_GET(GENMASK(23, 16), value3),
		FIELD_GET(GENMASK(15, 8), value3),
		FIELD_GET(GENMASK(7, 0), value3));

	value1 = readl(base + DMIX_LAYER_CONFIG_0);
	layer6_sel = FIELD_GET(GENMASK(31, 28), value1);
	layer5_sel = FIELD_GET(GENMASK(27, 24), value1);
	layer4_sel = FIELD_GET(GENMASK(23, 20), value1);
	layer3_sel = FIELD_GET(GENMASK(19, 16), value1);
	layer2_sel = FIELD_GET(GENMASK(15, 12), value1);
	layer1_sel = FIELD_GET(GENMASK(11, 8), value1);
	bg_sel = FIELD_GET(GENMASK(7, 4), value1);
	value2 = readl(base + DMIX_LAYER_CONFIG_1);
	layer6_mode = FIELD_GET(GENMASK(11, 10), value2);
	layer5_mode = FIELD_GET(GENMASK(9, 8), value2);
	layer4_mode = FIELD_GET(GENMASK(7, 6), value2);
	layer3_mode = FIELD_GET(GENMASK(5, 4), value2);
	layer2_mode = FIELD_GET(GENMASK(3, 2), value2);
	layer1_mode = FIELD_GET(GENMASK(1, 0), value2);
	pr_info("  Layer_(Sel/Mode) 0x%08x 0x%08x\n", value1, value2);

	pr_info("    %s %s %s %s %s %s %s\n",
		dmix_layer_sel[layer6_sel], dmix_layer_sel[layer5_sel],
		dmix_layer_sel[layer4_sel], dmix_layer_sel[layer3_sel],
		dmix_layer_sel[layer2_sel], dmix_layer_sel[layer1_sel],
		dmix_layer_sel[bg_sel]);
	pr_info("    L6[%s]L5[%s]L4[%s]L3[%s]L2[%s]L1[%s]BG[O]\n",
		dmix_layer_mode1[layer6_mode],
		dmix_layer_mode1[layer5_mode],
		dmix_layer_mode1[layer4_mode],
		dmix_layer_mode1[layer3_mode],
		dmix_layer_mode1[layer2_mode],
		dmix_layer_mode1[layer1_mode]);
}

void sp7350_dmix_ptg_set(int pattern_sel, int bg_color_yuv)
{
	void __iomem *base = hwv_base();
	u32 value, value1, value2;

	if (!base)
		return;

	value = readl(base + DMIX_PTG_CONFIG_0);
	value &= ~(GENMASK(15, 12) | GENMASK(2, 0));
	value1 = readl(base + DMIX_PTG_CONFIG_1);
	value1 &= ~(GENMASK(7, 4) | GENMASK(3, 0));
	value2 = readl(base + DMIX_PTG_CONFIG_2);
	value2 &= ~GENMASK(23, 0);

	switch (pattern_sel) {
	case SP7350_DMIX_BIST_BGC:
	case SP7350_DMIX_BIST_BORDER:
		value |= SP7350_DMIX_PTG_BORDER_PATTERN(SP7350_DMIX_PTG_BORDER) |
			SP7350_DMIX_PTG_BORDER_PIX(SP7350_DMIX_PTG_BORDER_PIX_07);
		value2 |= bg_color_yuv;
		break;
	case SP7350_DMIX_BIST_BORDER_NONE:
		value |= SP7350_DMIX_PTG_BORDER_PATTERN(SP7350_DMIX_PTG_BORDER) |
			SP7350_DMIX_PTG_BORDER_PIX(SP7350_DMIX_PTG_BORDER_PIX_00);
		value2 |= bg_color_yuv;
		break;
	case SP7350_DMIX_BIST_BORDER_ONE:
		value |= SP7350_DMIX_PTG_BORDER_PATTERN(SP7350_DMIX_PTG_BORDER) |
			SP7350_DMIX_PTG_BORDER_PIX(SP7350_DMIX_PTG_BORDER_PIX_01);
		value2 |= bg_color_yuv;
		break;
	case SP7350_DMIX_BIST_COLORBAR_ROT0:
		value |= SP7350_DMIX_PTG_BORDER_PIX(SP7350_DMIX_PTG_BORDER_PIX_07);
		value2 |= SP7350_DMIX_PTG_BLACK;
		break;
	case SP7350_DMIX_BIST_COLORBAR_ROT90:
		value |= SP7350_DMIX_PTG_COLOR_BAR_ROTATE |
			SP7350_DMIX_PTG_BORDER_PIX(SP7350_DMIX_PTG_BORDER_PIX_07);
		value2 |= SP7350_DMIX_PTG_BLACK;
		break;
	case SP7350_DMIX_BIST_SNOW:
		value |= SP7350_DMIX_PTG_COLOR_BAR_SNOW |
			SP7350_DMIX_PTG_BORDER_PIX(SP7350_DMIX_PTG_BORDER_PIX_07);
		value1 |= SP7350_DMIX_PTG_V_DOT_SET(SP7350_DMIX_PTG_DOT_00) |
			  SP7350_DMIX_PTG_H_DOT_SET(SP7350_DMIX_PTG_DOT_00);
		value2 |= SP7350_DMIX_PTG_BLACK;
		break;
	case SP7350_DMIX_BIST_SNOW_HALF:
		value |= SP7350_DMIX_PTG_COLOR_BAR_SNOW |
			SP7350_DMIX_PTG_BORDER_PIX(SP7350_DMIX_PTG_BORDER_PIX_07);
		value1 |= SP7350_DMIX_PTG_V_DOT_SET(SP7350_DMIX_PTG_DOT_07) |
			  SP7350_DMIX_PTG_H_DOT_SET(SP7350_DMIX_PTG_DOT_07);
		value2 |= SP7350_DMIX_PTG_BLACK;
		break;
	case SP7350_DMIX_BIST_SNOW_MAX:
		value |= SP7350_DMIX_PTG_COLOR_BAR_SNOW |
			SP7350_DMIX_PTG_BORDER_PIX(SP7350_DMIX_PTG_BORDER_PIX_07);
		value1 |= SP7350_DMIX_PTG_V_DOT_SET(SP7350_DMIX_PTG_DOT_15) |
			  SP7350_DMIX_PTG_H_DOT_SET(SP7350_DMIX_PTG_DOT_15);
		value2 |= SP7350_DMIX_PTG_BLACK;
		break;
	case SP7350_DMIX_BIST_REGION:
		value |= SP7350_DMIX_PTG_BORDER_PATTERN(SP7350_DMIX_PTG_REGION) |
			SP7350_DMIX_PTG_BORDER_PIX(SP7350_DMIX_PTG_BORDER_PIX_07);
		value2 |= bg_color_yuv;
		break;
	default:
		value |= SP7350_DMIX_PTG_BORDER_PATTERN(SP7350_DMIX_PTG_BORDER) |
			SP7350_DMIX_PTG_BORDER_PIX(SP7350_DMIX_PTG_BORDER_PIX_07);
		value2 |= bg_color_yuv;
		break;
	}
	writel(value, base + DMIX_PTG_CONFIG_0);
	writel(value1, base + DMIX_PTG_CONFIG_1);
	writel(value2, base + DMIX_PTG_CONFIG_2);
}

void sp7350_dmix_layer_init(int layer, int fg_sel, int layer_mode)
{
	void __iomem *base = hwv_base();
	u32 value, value1;
	int input;

	if (!base)
		return;

	value = readl(base + DMIX_LAYER_CONFIG_0);
	value1 = readl(base + DMIX_LAYER_CONFIG_1);

	if (layer != SP7350_DMIX_BG) {
		value1 &= ~(GENMASK(1, 0) << ((layer - 1) << 1));
		value1 |= (layer_mode << ((layer - 1) << 1));
	}
	value &= ~(GENMASK(3, 0) << ((layer * 4) + 4));
	value |= (fg_sel << ((layer * 4) + 4));

	writel(value, base + DMIX_LAYER_CONFIG_0);
	writel(value1, base + DMIX_LAYER_CONFIG_1);

	switch (fg_sel) {
	case SP7350_DMIX_VPP0_SEL:
		input = SP7350_TGEN_DTG_ADJ_VPP0;
		break;
	case SP7350_DMIX_OSD0_SEL:
		input = SP7350_TGEN_DTG_ADJ_OSD0;
		break;
	case SP7350_DMIX_OSD1_SEL:
		input = SP7350_TGEN_DTG_ADJ_OSD1;
		break;
	case SP7350_DMIX_OSD2_SEL:
		input = SP7350_TGEN_DTG_ADJ_OSD2;
		break;
	case SP7350_DMIX_OSD3_SEL:
		input = SP7350_TGEN_DTG_ADJ_OSD3;
		break;
	case SP7350_DMIX_PTG_SEL:
		input = SP7350_TGEN_DTG_ADJ_PTG;
		break;
	default:
		input = SP7350_TGEN_DTG_ADJ_ALL;
		break;
	}
	if (input != SP7350_TGEN_DTG_ADJ_ALL) {
		if (input == SP7350_TGEN_DTG_ADJ_PTG)
			sp7350_tgen_input_adjust(input, 0x10);
		else
			sp7350_tgen_input_adjust(input,
						 0x10 - ((layer - SP7350_DMIX_L1) << 1));
	}
}

void sp7350_dmix_color_adj_onoff(int enable)
{
	void __iomem *base = hwv_base();
	u32 value;

	if (!base)
		return;

	value = readl(base + DMIX_ADJUST_CONFIG_0);
	if (enable)
		value |= SP7350_DMIX_LUMA_ADJ_EN | SP7350_DMIX_CRMA_ADJ_EN;
	else
		value &= ~(SP7350_DMIX_LUMA_ADJ_EN | SP7350_DMIX_CRMA_ADJ_EN);
	writel(value, base + DMIX_ADJUST_CONFIG_0);
}

int sp7350_dmix_color_adj_luma_cp_set(const u8 *cp_src, const u8 *cp_sdt, u32 cp_size)
{
	void __iomem *base = hwv_base();
	u32 value;

	if (!base)
		return -ENODEV;
	if (cp_size != 3)
		return -EINVAL;

	value = readl(base + DMIX_ADJUST_CONFIG_0);
	value &= ~0xFFFF;
	value |= cp_src[0] + (cp_sdt[0] << 8);
	writel(value, base + DMIX_ADJUST_CONFIG_0);

	value = 0;
	value |= cp_src[2] + (cp_sdt[2] << 8);
	value |= (cp_sdt[1] << 16) + (cp_sdt[1] << 24);
	writel(value, base + DMIX_ADJUST_CONFIG_1);
	return 0;
}

int sp7350_dmix_color_adj_luma_slope_set(const u16 *slope, u32 slope_size)
{
	void __iomem *base = hwv_base();
	u32 value;

	if (!base)
		return -ENODEV;
	if (slope_size != 4)
		return -EINVAL;

	value = (slope[0] << 16) + slope[1];
	writel(value, base + DMIX_ADJUST_CONFIG_2);

	value = (slope[2] << 16) + slope[3];
	writel(value, base + DMIX_ADJUST_CONFIG_3);
	return 0;
}

int sp7350_dmix_color_adj_luma_cp_get(u8 *cp_src, u8 *cp_sdt, u32 cp_size)
{
	void __iomem *base = hwv_base();
	u32 value = 0;

	if (!base)
		return -ENODEV;
	if (cp_size != 3)
		return -EINVAL;

	value = readl(base + DMIX_ADJUST_CONFIG_0);
	cp_src[0] = value & GENMASK(7, 0);
	cp_sdt[0] = (value >> 8) & GENMASK(7, 0);

	value = readl(base + DMIX_ADJUST_CONFIG_1);
	cp_src[2] = value & GENMASK(7, 0);
	cp_sdt[2] = (value >> 8) & GENMASK(7, 0);
	cp_src[1] = (value >> 16) & GENMASK(7, 0);
	cp_sdt[1] = (value >> 24) & GENMASK(7, 0);
	return 0;
}

int sp7350_dmix_color_adj_luma_slope_get(u16 *slope, u32 slope_size)
{
	void __iomem *base = hwv_base();
	u32 value = 0;

	if (!base)
		return -ENODEV;
	if (slope_size != 4)
		return -EINVAL;

	value = readl(base + DMIX_ADJUST_CONFIG_2);
	slope[1] = value & GENMASK(10, 0);
	slope[0] = (value >> 16) & GENMASK(10, 0);

	value = readl(base + DMIX_ADJUST_CONFIG_3);
	slope[3] = value & GENMASK(10, 0);
	slope[2] = (value >> 16) & GENMASK(10, 0);
	return 0;
}

void sp7350_dmix_color_adj_crma_set(u16 satcos, u16 satsin)
{
	void __iomem *base = hwv_base();
	u32 value = 0;

	if (!base)
		return;

	value = (satcos << 16) + satsin;
	writel(value, base + DMIX_ADJUST_CONFIG_4);
}

void sp7350_dmix_color_adj_crma_get(u16 *satcos, u16 *satsin)
{
	void __iomem *base = hwv_base();
	u32 value = 0;

	if (!base || !satcos || !satsin)
		return;

	value = readl(base + DMIX_ADJUST_CONFIG_4);
	*satsin = value & GENMASK(9, 0);
	*satcos = (value >> 16) & GENMASK(9, 0);
}

/* ------------------------------------------------------------------------
 * TGEN
 */
static const char * const sp7350_tgen_usr[] = { "Internal", "User Mode" };
static const char * const sp7350_tgen_fmt[] = {
	"480P", "576P", "720P", "1080P", "rsv", "rsv",
	"64x64(360x100)", "64x64(144x100)"
};
static const char * const sp7350_tgen_fps[] = { "60Hz", "50Hz", "24Hz", "rsv" };
static const u32 sp7350_pllh_pstdiv_int[] = {
	25, 30, 35, 40, 50, 55, 60, 70, 75, 80, 90, 100, 105, 110, 120, 125
};
static const u32 sp7350_pllh_mipitx_sel_int[] = {
	1, 2, 0, 4, 0, 0, 0, 8, 0, 0, 0, 0, 0, 0, 0, 16,
	0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0
};

void sp7350_tgen_decrypt_info(void)
{
	void __iomem *base = hwv_base();
	void __iomem *ao_moon3;
	u32 tmp_value1, tmp_value2, tmp_value3;
	u32 value, value1, value2, value3;
	u32 user_mode;

	if (!base)
		return;
	ao_moon3 = hwv_ao_moon3_base();

	pr_info("TGEN G197 reg decryption\n");
	value = readl(base + TGEN_CONFIG);
	pr_info("G197.00 TGEN_CONFIG 0x%08x\n", value);
	value1 = readl(base + TGEN_USER_INT1_CONFIG);
	value2 = readl(base + TGEN_USER_INT2_CONFIG);
	pr_info("USER_(INT1/INT2)_LCNT (0x%04x 0x%04x)\n", value1, value2);

	value = readl(base + TGEN_DTG_CONFIG);
	pr_info("G197.04 TGEN_DTG_CONFIG 0x%08x\n", value);
	user_mode = FIELD_GET(GENMASK(0, 0), value);
	pr_info("  USER_MODE[%s] %s %s\n",
		user_mode ? "ON " : "OFF",
		user_mode ? "---" : sp7350_tgen_fmt[FIELD_GET(GENMASK(10, 8), value)],
		user_mode ? "---" : sp7350_tgen_fps[FIELD_GET(GENMASK(5, 4), value)]);

	value = readl(base + TGEN_DTG_TOTAL_PIXEL);
	pr_info("  [%s]  TOTAL_PIXEL %04d(0x%04x)\n",
		user_mode ? "USER" : "X", value, value);
	value1 = readl(base + TGEN_DTG_DS_LINE_START_CD_POINT);
	pr_info("  [%s] ACTIVE_PIXEL %04d(0x%04x)\n",
		user_mode ? "USER" : "X", value1, value1);
	value2 = readl(base + TGEN_DTG_TOTAL_LINE);
	pr_info("  [%s]  TOTAL_LINE  %04d(0x%04x)\n",
		user_mode ? "USER" : "X", value2, value2);
	value3 = readl(base + TGEN_DTG_FIELD_END_LINE);
	pr_info("  [%s] ACTIVE_LINE  %04d(0x%04x)\n",
		user_mode ? "USER" : "X", value3, value3);
	{
		u32 v = readl(base + TGEN_DTG_START_LINE);
		pr_info("  [%s]  START_LINE  %04d(0x%04x)\n",
			user_mode ? "USER" : "X", v, v);
	}
	pr_info("     target  pixel_clk  %d(Hz)\n",
		readl(base + TGEN_DTG_TOTAL_PIXEL) *
		readl(base + TGEN_DTG_TOTAL_LINE) * 60);

	if (ao_moon3) {
		value1 = readl(ao_moon3 + MIPITX_AO_MOON3_14);
		value2 = readl(ao_moon3 + MIPITX_AO_MOON3_25);
		tmp_value1 = 25 * ((FIELD_GET(GENMASK(15, 15), value1) ? 2 : 1) *
				 (FIELD_GET(GENMASK(14, 7), value1) + 64)) /
				 (FIELD_GET(GENMASK(2, 1), value1) ? 2 : 1);
		tmp_value2 = (tmp_value1 * 10) /
				 ((sp7350_pllh_pstdiv_int[FIELD_GET(GENMASK(6, 3), value1)]) *
				  (sp7350_pllh_mipitx_sel_int[FIELD_GET(GENMASK(11, 7), value2)]));
		tmp_value3 = (tmp_value1 * 1000) /
				 ((sp7350_pllh_pstdiv_int[FIELD_GET(GENMASK(6, 3), value1)]) *
				  (sp7350_pllh_mipitx_sel_int[FIELD_GET(GENMASK(11, 7), value2)]));
		pr_info("     current pixel_clk  %d.%d(MHz)\n",
			tmp_value2, (tmp_value3 - tmp_value2 * 100));
	}

	value = readl(base + TGEN_DTG_ADJUST1);
	pr_info("G197.23 TGEN_DTG_ADJUST1 0x%08x\n", value);
	value = readl(base + TGEN_SOURCE_SEL);
	pr_info("G197.29 TGEN_SOURCE_SEL 0x%08x\n", value);
}

void sp7350_tgen_resolution_chk(void)
{
	void __iomem *base = hwv_base();
	void __iomem *ao_moon3;
	u32 value, value1, value2;
	u32 tmp_value1, tmp_value2, tmp_value3;
	u32 user_mode, dtg_fps;
	u32 freq_val = 60;

	if (!base)
		return;
	ao_moon3 = hwv_ao_moon3_base();

	pr_info("TGEN resolution chk\n");
	value1 = readl(base + TGEN_USER_INT1_CONFIG);
	value2 = readl(base + TGEN_USER_INT2_CONFIG);
	pr_info("  USER_(INT1/INT2)_LCNT (0x%04x 0x%04x)\n", value1, value2);

	value = readl(base + TGEN_DTG_CONFIG);
	user_mode = FIELD_GET(GENMASK(0, 0), value);
	dtg_fps = FIELD_GET(GENMASK(5, 4), value);
	pr_info("  USER_MODE[%s] %s %s\n",
		user_mode ? "ON " : "OFF",
		user_mode ? "---" : sp7350_tgen_fmt[FIELD_GET(GENMASK(10, 8), value)],
		user_mode ? "---" : sp7350_tgen_fps[FIELD_GET(GENMASK(5, 4), value)]);

	value = readl(base + TGEN_DTG_TOTAL_PIXEL);
	pr_info("  [%s]  TOTAL_PIXEL %04d(0x%04x)\n",
		user_mode ? "USER" : "X", value, value);
	value1 = readl(base + TGEN_DTG_DS_LINE_START_CD_POINT);
	pr_info("  [%s] ACTIVE_PIXEL %04d(0x%04x)\n",
		user_mode ? "USER" : "X", value1, value1);
	value2 = readl(base + TGEN_DTG_TOTAL_LINE);
	pr_info("  [%s]  TOTAL_LINE  %04d(0x%04x)\n",
		user_mode ? "USER" : "X", value2, value2);
	{
		u32 v3 = readl(base + TGEN_DTG_FIELD_END_LINE);
		pr_info("  [%s] ACTIVE_LINE  %04d(0x%04x)\n",
			user_mode ? "USER" : "X", v3, v3);
	}
	{
		u32 v4 = readl(base + TGEN_DTG_START_LINE);
		pr_info("  [%s]  START_LINE  %04d(0x%04x)\n",
			user_mode ? "USER" : "X", v4, v4);
	}

	if (dtg_fps == 0)
		freq_val = 60;
	else if (dtg_fps == 1)
		freq_val = 50;
	else if (dtg_fps == 2)
		freq_val = 24;
	pr_info("     target  pixel_clk %d(Hz)\n",
		readl(base + TGEN_DTG_TOTAL_PIXEL) *
		readl(base + TGEN_DTG_TOTAL_LINE) * freq_val);

	if (ao_moon3) {
		value1 = readl(ao_moon3 + MIPITX_AO_MOON3_14);
		value2 = readl(ao_moon3 + MIPITX_AO_MOON3_25);
		tmp_value1 = 25 * ((FIELD_GET(GENMASK(15, 15), value1) ? 2 : 1) *
				 (FIELD_GET(GENMASK(14, 7), value1) + 64)) /
				 (FIELD_GET(GENMASK(2, 1), value1) ? 2 : 1);
		tmp_value2 = (tmp_value1 * 10) /
				 ((sp7350_pllh_pstdiv_int[FIELD_GET(GENMASK(6, 3), value1)]) *
				  (sp7350_pllh_mipitx_sel_int[FIELD_GET(GENMASK(11, 7), value2)]));
		tmp_value3 = (tmp_value1 * 1000) /
				 ((sp7350_pllh_pstdiv_int[FIELD_GET(GENMASK(6, 3), value1)]) *
				  (sp7350_pllh_mipitx_sel_int[FIELD_GET(GENMASK(11, 7), value2)]));
		pr_info("     current pixel_clk  %d.%d(MHz)\n",
			tmp_value2, (tmp_value3 - tmp_value2 * 100));
	}
}

void sp7350_tgen_timing_get(void)
{
	void __iomem *base = hwv_base();
	void __iomem *ao_moon3;
	u32 value, user_mode, dtg_fps, freq = 60;
	u32 tmp_value1, tmp_value2, tmp_value3;
	u32 value1, value2;

	if (!base)
		return;
	ao_moon3 = hwv_ao_moon3_base();

	pr_info("TGEN Timing Get\n");
	value = readl(base + TGEN_DTG_CONFIG);
	user_mode = FIELD_GET(GENMASK(0, 0), value);
	dtg_fps = FIELD_GET(GENMASK(5, 4), value);
	pr_info("  tgen cur tim %s (%s %s)\n",
		sp7350_tgen_usr[user_mode],
		user_mode ? "USER_DEF" : sp7350_tgen_fmt[FIELD_GET(GENMASK(10, 8), value)],
		sp7350_tgen_fps[dtg_fps]);

	value1 = readl(base + TGEN_DTG_TOTAL_PIXEL);
	value2 = readl(base + TGEN_DTG_DS_LINE_START_CD_POINT);
	{
		u32 v3 = readl(base + TGEN_DTG_TOTAL_LINE);
		u32 v4 = readl(base + TGEN_DTG_FIELD_END_LINE);
		u32 v5 = readl(base + TGEN_DTG_START_LINE);
		pr_info("  cur timing(%d %d %d %d %d)\n",
			value1, value2, v3, v4, v5);
	}

	if (dtg_fps == 0)
		freq = 60;
	else if (dtg_fps == 1)
		freq = 50;
	else if (dtg_fps == 2)
		freq = 24;
	if (user_mode)
		pr_info("  target  pixel_clk %d(Hz)\n",
			value1 * readl(base + TGEN_DTG_TOTAL_LINE) * freq);

	if (ao_moon3) {
		value1 = readl(ao_moon3 + MIPITX_AO_MOON3_14);
		value2 = readl(ao_moon3 + MIPITX_AO_MOON3_25);
		tmp_value1 = 25 * ((FIELD_GET(GENMASK(15, 15), value1) ? 2 : 1) *
				 (FIELD_GET(GENMASK(14, 7), value1) + 64)) /
				 (FIELD_GET(GENMASK(2, 1), value1) ? 2 : 1);
		tmp_value2 = (tmp_value1 * 10) /
				 ((sp7350_pllh_pstdiv_int[FIELD_GET(GENMASK(6, 3), value1)]) *
				  (sp7350_pllh_mipitx_sel_int[FIELD_GET(GENMASK(11, 7), value2)]));
		tmp_value3 = (tmp_value1 * 1000) /
				 ((sp7350_pllh_pstdiv_int[FIELD_GET(GENMASK(6, 3), value1)]) *
				  (sp7350_pllh_mipitx_sel_int[FIELD_GET(GENMASK(11, 7), value2)]));
		pr_info("  current pixel_clk  %d.%d(MHz)\n",
			tmp_value2, (tmp_value3 - tmp_value2 * 100));
	}
}

void sp7350_tgen_input_adjust(int tgen_input_adj, u32 adj_value)
{
	void __iomem *base = hwv_base();
	u32 value1, value2, value3, value4;

	if (!base)
		return;

	value1 = readl(base + TGEN_DTG_ADJUST1);
	value2 = readl(base + TGEN_DTG_ADJUST2);
	value3 = readl(base + TGEN_DTG_ADJUST3);
	value4 = readl(base + TGEN_DTG_ADJUST4);
	switch (tgen_input_adj) {
	case SP7350_TGEN_DTG_ADJ_VPP0:
		value1 &= ~SP7350_TGEN_DTG_ADJ_MASKA;
		value1 |= SP7350_TGEN_DTG_ADJ1_VPP0(adj_value);
		writel(value1, base + TGEN_DTG_ADJUST1);
		break;
	case SP7350_TGEN_DTG_ADJ_OSD3:
		value2 &= ~SP7350_TGEN_DTG_ADJ_MASKA;
		value2 |= SP7350_TGEN_DTG_ADJ2_OSD3(adj_value);
		writel(value2, base + TGEN_DTG_ADJUST2);
		break;
	case SP7350_TGEN_DTG_ADJ_OSD2:
		value2 &= ~SP7350_TGEN_DTG_ADJ_MASKB;
		value2 |= SP7350_TGEN_DTG_ADJ2_OSD2(adj_value);
		writel(value2, base + TGEN_DTG_ADJUST2);
		break;
	case SP7350_TGEN_DTG_ADJ_OSD1:
		value3 &= ~SP7350_TGEN_DTG_ADJ_MASKA;
		value3 |= SP7350_TGEN_DTG_ADJ3_OSD1(adj_value);
		writel(value3, base + TGEN_DTG_ADJUST3);
		break;
	case SP7350_TGEN_DTG_ADJ_OSD0:
		value3 &= ~SP7350_TGEN_DTG_ADJ_MASKB;
		value3 |= SP7350_TGEN_DTG_ADJ3_OSD0(adj_value);
		writel(value3, base + TGEN_DTG_ADJUST3);
		break;
	case SP7350_TGEN_DTG_ADJ_PTG:
		value4 &= ~SP7350_TGEN_DTG_ADJ_MASKA;
		value4 |= SP7350_TGEN_DTG_ADJ4_PTG(adj_value);
		writel(value4, base + TGEN_DTG_ADJUST4);
		break;
	case SP7350_TGEN_DTG_ADJ_ALL:
	case SP7350_TGEN_DTG_ADJ_VPP1:
	case SP7350_TGEN_DTG_ADJ_VPP2:
	default:
		break;
	}
}

/* ------------------------------------------------------------------------
 * TCON
 */
static const char * const tpg_mode[] = {
	"TPG off", "TPG internal", "TPG external", "TPG external"
};
static const char * const tpg_pattern[] = {
	"H_1_COLORBAR", "H_2_RAMP", "H_3_ODDEVEN",
	"V_1_COLORBAR", "V_2_RAMP", "V_3_ODDEVEN",
	"HV_1_CHECK", "HV_2_FRAME", "HV_3_MOIRE_A", "HV_4_MOIRE_B",
	"HV_5_CONTRAST",
	"H_1_COLORBAR", "H_1_COLORBAR", "H_1_COLORBAR",
	"H_1_COLORBAR", "H_1_COLORBAR"
};
static const char * const tcon_pix_en_sel[] = {
	"1_TCON_CLK", "1/2_TCON_CLK", "1/3_TCON_CLK", "1/4_TCON_CLK",
	"1/6_TCON_CLK", "1/8_TCON_CLK", "1/12_TCON_CLK", "1/16_TCON_CLK",
	"1/24_TCON_CLK", "1/32_TCON_CLK", "1_TCON_CLK", "1_TCON_CLK",
	"1_TCON_CLK", "1_TCON_CLK", "1_TCON_CLK", "1_TCON_CLK"
};
static const char * const tcon_out_package[] = {
	"DSI-RGB565", "CSI-RGB565", "CSI-YUY2/-10", "DSI-RGB666-18b",
	"DSI-RGB888", "DSI-RGB666-24b", "CSI-RGB888", "unknown"
};

void sp7350_tcon_decrypt_info(void)
{
	void __iomem *base = hwv_base();
	u32 value, tcon0_value, tcon1_value, tcon3_value, tcon5_value;
	u32 value1, value2, value3, value4;

	if (!base)
		return;

	pr_info("[TCON Control Setting]\n");
	tcon0_value = readl(base + TCON_TCON0);
	pr_info("G199.00 TC_TCON0 0x%08x\n", tcon0_value);
	pr_info("  HVIF_EN[%s]\n", FIELD_GET(GENMASK(1, 1), tcon0_value) ? "HV_SYNC" : "Pulse");
	pr_info("  DITHER_YUV_EN[%s]\n", FIELD_GET(GENMASK(6, 6), tcon0_value) ? "O" : "X");
	pr_info("  RGB OUT[%s]\n", FIELD_GET(GENMASK(15, 15), tcon0_value) ? "RGB888" : "RGB666");
	pr_info("  OUT_PACKAGE[%s]\n",
		tcon_out_package[FIELD_GET(GENMASK(5, 3), tcon0_value)]);

	tcon1_value = readl(base + TCON_TCON1);
	pr_info("G199.01 TC_TCON1 0x%08x\n", tcon1_value);
	pr_info("  [%s] TCON Module\n", FIELD_GET(GENMASK(15, 15), tcon1_value) ? "ON" : "OFF");
	pr_info("  YU_SWAP[%s] UV_SWAP[%s]\n",
		FIELD_GET(GENMASK(0, 0), tcon0_value) ? "O" : "X",
		FIELD_GET(GENMASK(4, 4), tcon1_value) ? "O" : "X");

	tcon3_value = readl(base + TCON_TCON3);
	pr_info("G199.03 TC_TCON3 0x%08x\n", tcon3_value);
	pr_info("  Digital RGB OUT[%s]\n",
		FIELD_GET(GENMASK(11, 11), tcon3_value) ? "X" : "O");
	pr_info("  POL HSync[%s]VSync[%s]DE[%s]\n",
		FIELD_GET(GENMASK(5, 5), tcon3_value) ? "P" : "N",
		FIELD_GET(GENMASK(4, 4), tcon3_value) ? "P" : "N",
		FIELD_GET(GENMASK(1, 1), tcon3_value) ? "P" : "N");

	value = readl(base + TCON_TCON4);
	pr_info("G200.15 TC_TCON4 0x%08x\n", value);
	pr_info("  PIX_EN_SEL :%s\n",
		tcon_pix_en_sel[FIELD_GET(GENMASK(3, 0), value)]);

	tcon5_value = readl(base + TCON_TCON5);
	pr_info("G200.26 TC_TCON5 0x%08x\n", tcon5_value);
	pr_info("  COLOR_SPACE[%s][%s]\n",
		FIELD_GET(GENMASK(1, 1), tcon5_value) ? "O" : "X",
		FIELD_GET(GENMASK(0, 0), tcon5_value) ? "BT.709" : "BT.601");
	pr_info("  TCON_AFIFO_DIS[%s]\n",
		FIELD_GET(GENMASK(3, 3), tcon5_value) ? "O" : "X");

	value = readl(base + TCON_DITHER_TVOUT);
	pr_info("G200.22 TCON_DITHER_TVOUT 0x%08x\n", value);
	pr_info("  DITHER Set[565 %s][%s][%s][%s][%s]\n",
		FIELD_GET(GENMASK(7, 7), value) ? "en" : "dis",
		FIELD_GET(GENMASK(6, 6), value) ? "robust" : "matched",
		FIELD_GET(GENMASK(3, 3), value) ? "new" : "-",
		FIELD_GET(GENMASK(1, 1), value) ? "method1" : "method2",
		FIELD_GET(GENMASK(0, 0), value) ? "RGB" : "R only");

	pr_info("[TCON Timing list]\n");
	value1 = readl(base + TCON_OEV_START);
	value2 = readl(base + TCON_OEV_END);
	pr_info("  [O] VSYNC_START/END %04d(0x%04x) %04d(0x%04x)\n",
		value1, value1, value2, value2);

	value1 = readl(base + TCON_HSYNC_START);
	value2 = readl(base + TCON_HSYNC_END);
	pr_info("  [O] HSYNC_START/END %04d(0x%04x) %04d(0x%04x)\n",
		value1, value1, value2, value2);

	value1 = readl(base + TCON_STVU_START);
	value2 = readl(base + TCON_STVU_END);
	pr_info("  [O] VTOP_START/END  %04d(0x%04x) %04d(0x%04x)\n",
		value1, value1, value2, value2);

	value1 = readl(base + TCON_DE_HSTART);
	value2 = readl(base + TCON_DE_HEND);
	pr_info("  [O] DE_HSTART/END   %04d(0x%04x) %04d(0x%04x)\n",
		value1, value1, value2, value2);

	value1 = readl(base + TCON_DE_VSTART);
	value2 = readl(base + TCON_DE_VEND);
	pr_info("  [O] DE_VSTART/END   %04d(0x%04x) %04d(0x%04x)\n",
		value1, value1, value2, value2);

	pr_info("[TCON TPG Test Pattern Gen]\n");
	value1 = readl(base + TCON_TPG_CTRL);
	pr_info("G200.06 TPG_CTRL 0x%08x\n", value1);
	pr_info("  [%s] :%s\n",
		tpg_mode[FIELD_GET(GENMASK(1, 0), value1)],
		tpg_pattern[FIELD_GET(GENMASK(5, 2), value1)]);

	value1 = readl(base + TCON_TPG_ALINE_START);
	pr_info("G200.21 TCON_TPG_ALINE_START 0x%08x\n", value1);
	pr_info("  [TPG] ALINE_START %04ld(0x%04lx)\n",
		FIELD_GET(GENMASK(11, 0), value1),
		FIELD_GET(GENMASK(11, 0), value1));
	value1 = readl(base + TCON_TPG_HCOUNT);
	value2 = readl(base + TCON_TPG_VCOUNT);
	value3 = readl(base + TCON_TPG_HACT_COUNT);
	value4 = readl(base + TCON_TPG_VACT_COUNT);
	pr_info("G200.07 TCON_TPG_HCOUNT 0x%08x\n", value1);
	pr_info("G200.08 TCON_TPG_VCOUNT 0x%08x\n", value2);
	pr_info("G200.09 TCON_TPG_HACT_COUNT 0x%08x\n", value3);
	pr_info("G200.10 TCON_TPG_VACT_COUNT 0x%08x\n", value4);
	pr_info("  [TPG] H/VSTEP %04ld %04ld\n",
		FIELD_GET(GENMASK(14, 12), value2),
		FIELD_GET(GENMASK(14, 12), value4));
	pr_info("  [TPG] H/VCOUNT %04d(0x%04x) %04ld(0x%04lx)\n",
		value1, value1,
		FIELD_GET(GENMASK(11, 0), value2),
		FIELD_GET(GENMASK(11, 0), value2));
	pr_info("  [TPG] H/V_ACT_COUNT %04d(0x%04x) %04ld(0x%04lx)\n",
		value3, value3,
		FIELD_GET(GENMASK(11, 0), value4),
		FIELD_GET(GENMASK(11, 0), value4));

	value1 = readl(base + TCON_TPG_RGB_DATA);
	value2 = readl(base + TCON_TPG_RGB_DATA_2);
	pr_info("G200.19 TCON_TPG_RGB_DATA 0x%08x\n", value1);
	pr_info("G200.20 TCON_TPG_RGB_DATA_2 0x%08x\n", value2);
	pr_info("  [TPG] WHITE_BG : %s\n",
		FIELD_GET(GENMASK(15, 15), value1) ? "En set white BG" : "Dis BG depends");
	pr_info("  [TPG] R/G/B (0x%02lx)(0x%02lx)(0x%02lx)\n",
		FIELD_GET(GENMASK(7, 0), value1),
		FIELD_GET(GENMASK(15, 8), value2),
		FIELD_GET(GENMASK(7, 0), value2));

	pr_info("[TCON Debug info]\n");
	value1 = readl(base + TCON_DET_BP_LCNT);
	value2 = readl(base + TCON_DET_FP_LCNT);
	value3 = readl(base + TCON_DET_HCOUNT);
	pr_info("  [RU] VBP VFP HCOUNT (%04ld)(%04ld)(%04ld)\n",
		FIELD_GET(GENMASK(7, 0), value1),
		FIELD_GET(GENMASK(11, 0), value2),
		FIELD_GET(GENMASK(12, 0), value3));
	value1 = readl(base + TCON_HACT_LATCH);
	value2 = readl(base + TCON_VTOTAL);
	pr_info("  [RU] HACT VTOTAL (%04ld)(%04ld)\n",
		FIELD_GET(GENMASK(12, 0), value1),
		FIELD_GET(GENMASK(11, 0), value2));
	value1 = readl(base + TCON_CHECKSUM);
	pr_info("  [RU] TCON_CHECK_SUM [%s] (0x%04lx)\n",
		FIELD_GET(GENMASK(2, 2), tcon5_value) ? "O" : "X",
		FIELD_GET(GENMASK(11, 0), value1));

	pr_info("[TCON Bit Swap Setting]\n");
	value1 = readl(base + TCON_BIT_SWAP_CFG);
	pr_info("G201.13 TCON_BIT_SWAP_CFG 0x%08x\n", value1);
	pr_info("  BIT_SWAP_EN[%s]\n",
		FIELD_GET(GENMASK(0, 0), value1) ? "O" : "X");
	value2 = readl(base + TCON_BIT_SWAP_G7);
	pr_info("  B23/B22/B21 DIN[%02ld] DIN[%02ld] DIN[%02ld]\n",
		FIELD_GET(GENMASK(14, 10), value2),
		FIELD_GET(GENMASK(9, 5), value2),
		FIELD_GET(GENMASK(4, 0), value2));
	value2 = readl(base + TCON_BIT_SWAP_G6);
	pr_info("  B20/B19/B18 DIN[%02ld] DIN[%02ld] DIN[%02ld]\n",
		FIELD_GET(GENMASK(14, 10), value2),
		FIELD_GET(GENMASK(9, 5), value2),
		FIELD_GET(GENMASK(4, 0), value2));
	value2 = readl(base + TCON_BIT_SWAP_G5);
	pr_info("  B17/B16/B15 DIN[%02ld] DIN[%02ld] DIN[%02ld]\n",
		FIELD_GET(GENMASK(14, 10), value2),
		FIELD_GET(GENMASK(9, 5), value2),
		FIELD_GET(GENMASK(4, 0), value2));
	value2 = readl(base + TCON_BIT_SWAP_G4);
	pr_info("  B14/B13/B12 DIN[%02ld] DIN[%02ld] DIN[%02ld]\n",
		FIELD_GET(GENMASK(14, 10), value2),
		FIELD_GET(GENMASK(9, 5), value2),
		FIELD_GET(GENMASK(4, 0), value2));
	value2 = readl(base + TCON_BIT_SWAP_G3);
	pr_info("  B11/B10/B09 DIN[%02ld] DIN[%02ld] DIN[%02ld]\n",
		FIELD_GET(GENMASK(14, 10), value2),
		FIELD_GET(GENMASK(9, 5), value2),
		FIELD_GET(GENMASK(4, 0), value2));
	value2 = readl(base + TCON_BIT_SWAP_G2);
	pr_info("  B08/B07/B06 DIN[%02ld] DIN[%02ld] DIN[%02ld]\n",
		FIELD_GET(GENMASK(14, 10), value2),
		FIELD_GET(GENMASK(9, 5), value2),
		FIELD_GET(GENMASK(4, 0), value2));
	value2 = readl(base + TCON_BIT_SWAP_G1);
	pr_info("  B05/B04/B03 DIN[%02ld] DIN[%02ld] DIN[%02ld]\n",
		FIELD_GET(GENMASK(14, 10), value2),
		FIELD_GET(GENMASK(9, 5), value2),
		FIELD_GET(GENMASK(4, 0), value2));
	value2 = readl(base + TCON_BIT_SWAP_G0);
	pr_info("  B02/B01/B00 DIN[%02ld] DIN[%02ld] DIN[%02ld]\n",
		FIELD_GET(GENMASK(14, 10), value2),
		FIELD_GET(GENMASK(9, 5), value2),
		FIELD_GET(GENMASK(4, 0), value2));
}

void sp7350_tcon_resolution_chk(void)
{
	void __iomem *base = hwv_base();
	u32 tcon1_value, value1, value2;

	if (!base)
		return;

	tcon1_value = readl(base + TCON_TCON1);
	pr_info("TCON resolution chk\n");
	value1 = readl(base + TCON_OEV_START);
	value2 = readl(base + TCON_OEV_END);
	pr_info("  [O] VSYNC_START/END %04d(0x%04x) %04d(0x%04x)\n",
		value1, value1, value2, value2);

	value1 = readl(base + TCON_HSYNC_START);
	value2 = readl(base + TCON_HSYNC_END);
	pr_info("  [O] HSYNC_START/END %04d(0x%04x) %04d(0x%04x)\n",
		value1, value1, value2, value2);

	value1 = readl(base + TCON_STVU_START);
	value2 = readl(base + TCON_STVU_END);
	pr_info("  [O] VTOP_START/END  %04d(0x%04x) %04d(0x%04x)\n",
		value1, value1, value2, value2);

	value1 = readl(base + TCON_DE_HSTART);
	value2 = readl(base + TCON_DE_HEND);
	pr_info("  [O] DE_HSTART/END   %04d(0x%04x) %04d(0x%04x)\n",
		value1, value1, value2, value2);

	value1 = readl(base + TCON_DE_VSTART);
	value2 = readl(base + TCON_DE_VEND);
	pr_info("  [O] DE_VSTART/END   %04d(0x%04x) %04d(0x%04x)\n",
		value1, value1, value2, value2);
}

void sp7350_tcon_bist_info(void)
{
	void __iomem *base = hwv_base();
	u32 value1, value2, value3, value4;

	if (!base)
		return;

	pr_info("TCON TPG Test Pattern Gen\n");
	value1 = readl(base + TCON_TPG_CTRL);
	pr_info("  [%s] :%s\n",
		tpg_mode[FIELD_GET(GENMASK(1, 0), value1)],
		tpg_pattern[FIELD_GET(GENMASK(5, 2), value1)]);

	value1 = readl(base + TCON_TPG_HCOUNT);
	value2 = readl(base + TCON_TPG_VCOUNT);
	value3 = readl(base + TCON_TPG_HACT_COUNT);
	value4 = readl(base + TCON_TPG_VACT_COUNT);
	pr_info("  [TPG] H/VSTEP %ld %ld\n",
		FIELD_GET(GENMASK(14, 12), value2),
		FIELD_GET(GENMASK(14, 12), value4));
	pr_info("  [TPG] H/V_CNT     %d(0x%04x) %ld(0x%04lx)\n",
		value1, value1,
		FIELD_GET(GENMASK(11, 0), value2),
		FIELD_GET(GENMASK(11, 0), value2));
	pr_info("  [TPG] H/V_ACT_CNT %d(0x%04x) %ld(0x%04lx)\n",
		value3, value3,
		FIELD_GET(GENMASK(11, 0), value4),
		FIELD_GET(GENMASK(11, 0), value4));
	value1 = readl(base + TCON_TPG_ALINE_START);
	pr_info("  [TPG] ALINE_START %ld(0x%04lx)\n",
		FIELD_GET(GENMASK(11, 0), value1),
		FIELD_GET(GENMASK(11, 0), value1));

	value1 = readl(base + TCON_TPG_RGB_DATA);
	value2 = readl(base + TCON_TPG_RGB_DATA_2);
	pr_info("  [TPG] WHITE_BG : %s\n",
		FIELD_GET(GENMASK(15, 15), value1) ? "En set white BG" : "Dis BG depends");
	pr_info("  [TPG] R/G/B (0x%02lx)(0x%02lx)(0x%02lx)\n",
		FIELD_GET(GENMASK(7, 0), value1),
		FIELD_GET(GENMASK(15, 8), value2),
		FIELD_GET(GENMASK(7, 0), value2));
}

void sp7350_tcon_bist_set(int bist_mode, int tcon_bist_pat)
{
	void __iomem *base = hwv_base();
	u32 value;

	if (!base)
		return;

	pr_info("%s\n", __func__);
	value = readl(base + TCON_TPG_CTRL);
	value &= ~(SP7350_TCON_TPG_PATTERN | SP7350_TCON_TPG_MODE);
	value |= SP7350_TCON_TPG_PATTERN_SET(tcon_bist_pat) |
		SP7350_TCON_TPG_MODE_SET(bist_mode);
	writel(value, base + TCON_TPG_CTRL);
}

void sp7350_tcon_gen_pix_set(int enable)
{
	void __iomem *base = hwv_base();
	u32 value;

	if (!base)
		return;

	pr_info("%s\n", __func__);
	value = readl(base + TCON_TCON5);
	if (enable)
		value |= SP7350_TCON_AFIFO_DIS;
	else
		value &= ~SP7350_TCON_AFIFO_DIS;
	writel(value, base + TCON_TCON5);
}

void sp7350_tcon_timing_get(void)
{
	void __iomem *base = hwv_base();
	u32 value1, value2, value3, value4;

	if (!base)
		return;

	pr_info("TCON Timing Get\n");
	value1 = readl(base + TCON_OEV_START);
	value2 = readl(base + TCON_OEV_END);
	pr_info("  [h&v] VSYNC_H %04d(0x%04x) %04d(0x%04x)\n",
		value1, value1, value2, value2);

	value1 = readl(base + TCON_HSYNC_START);
	value2 = readl(base + TCON_HSYNC_END);
	pr_info("  [h&v] HSYNC   %04d(0x%04x) %04d(0x%04x)\n",
		value1, value1, value2, value2);

	value1 = readl(base + TCON_DE_HSTART);
	value2 = readl(base + TCON_DE_HEND);
	pr_info("  [h&v] DE_H    %04d(0x%04x) %04d(0x%04x)\n",
		value1, value1, value2, value2);

	value1 = readl(base + TCON_STVU_START);
	value2 = readl(base + TCON_STVU_END);
	pr_info("  [h&v] VTOP_V  %04d(0x%04x) %04d(0x%04x)\n",
		value1, value1, value2, value2);

	value1 = readl(base + TCON_TPG_HCOUNT);
	value2 = readl(base + TCON_TPG_VCOUNT);
	value3 = readl(base + TCON_TPG_HACT_COUNT);
	value4 = readl(base + TCON_TPG_VACT_COUNT);
	pr_info("  [TPG] H/VSTEP     %ld %ld\n",
		FIELD_GET(GENMASK(14, 12), value2),
		FIELD_GET(GENMASK(14, 12), value4));
	pr_info("  [TPG] H/V_CNT     %d(0x%04x) %ld(0x%04lx)\n",
		value1, value1,
		FIELD_GET(GENMASK(11, 0), value2),
		FIELD_GET(GENMASK(11, 0), value2));
	pr_info("  [TPG] H/V_ACT_CNT %d(0x%04x) %ld(0x%04lx)\n",
		value3, value3,
		FIELD_GET(GENMASK(11, 0), value4),
		FIELD_GET(GENMASK(11, 0), value4));
	value1 = readl(base + TCON_TPG_ALINE_START);
	pr_info("  [TPG] ALINE_START %d(0x%04x)\n", value1, value1);

	value1 = readl(base + TCON_DET_HCOUNT);
	value2 = readl(base + TCON_VTOTAL);
	pr_info("\n  [TPG_DET] HCOUNT VTOTAL %d(0x%04x) %d(0x%04x)\n",
		value1, value1, value2, value2);
	value1 = readl(base + TCON_DET_BP_LCNT);
	value2 = readl(base + TCON_DET_FP_LCNT);
	pr_info("  [TPG_DET] BP/FP_LCNT  %d(0x%04x) %d(0x%04x)\n",
		value1, value1, value2, value2);
	value1 = readl(base + TCON_HACT_LATCH);
	pr_info("  [TPG_DET] HACT %d(0x%04x)\n", value1, value1);
}

#define TCON_GAMMA_POLL_TIMEOUT_US   100000  /* 100ms */

static u32 sp7350_tcon_gamma_poll(void __iomem *base)
{
	u32 value;
	unsigned int timeout = TCON_GAMMA_POLL_TIMEOUT_US / 50;

	do {
		value = readl(base + TCON_GAMMA0);
		if (!(value & SP7350_TCON_GM_UPDEN))
			return value;
		udelay(50);
	} while (timeout--);

	pr_err("tcon gamma UPDEN poll timeout\n");
	return value;
}

void sp7350_tcon_gamma_table_set(u32 updsel_rgb, const u16 *table, u32 tablesize)
{
	void __iomem *base = hwv_base();
	int i;
	u32 value = 0;

	if (!base || !table)
		return;

	value = sp7350_tcon_gamma_poll(base);

	value &= ~SP7350_TCON_GM_UPDDEL_RGB_MASK;
	value |= SP7350_TCON_GM_EN | SP7350_TCON_GM_UPD_SCHEME |
		SP7350_TCON_GM_BYPASS | SP7350_TCON_GM_UPDWE |
		SP7350_TCON_GM_UPDDEL_RGB_SET(updsel_rgb);
	writel(value, base + TCON_GAMMA0);

	for (i = 0; i < tablesize; i++) {
		writel(i, base + TCON_GAMMA1);
		writel(table[i], base + TCON_GAMMA2);
		value |= SP7350_TCON_GM_UPDEN;
		writel(value, base + TCON_GAMMA0);
		value = sp7350_tcon_gamma_poll(base);
	}

#if C3V_DISP_TCON_GAMMA_WORKAROUND_EN
	value = 0x00000021;
	writel(value, base + TCON_GAMMA0);
#endif
}

void sp7350_tcon_gamma_table_get(u32 updsel_rgb, u16 *table, u32 tablesize)
{
	void __iomem *base = hwv_base();
	int i;
	u32 value = 0;

	if (!base || !table)
		return;

	value = sp7350_tcon_gamma_poll(base);

	value &= ~SP7350_TCON_GM_UPDDEL_RGB_MASK;
#if C3V_DISP_TCON_GAMMA_WORKAROUND_EN
	value |= SP7350_TCON_GM_EN | SP7350_TCON_GM_BYPASS |
		SP7350_TCON_GM_UPDDEL_RGB_SET(updsel_rgb);
#else
	value |= SP7350_TCON_GM_EN | SP7350_TCON_GM_UPD_SCHEME |
		SP7350_TCON_GM_BYPASS |
		SP7350_TCON_GM_UPDDEL_RGB_SET(updsel_rgb);
#endif
	value &= ~SP7350_TCON_GM_UPDWE;
	writel(value, base + TCON_GAMMA0);

	for (i = 0; i < tablesize; i++) {
		writel(i, base + TCON_GAMMA1);
		value |= SP7350_TCON_GM_UPDEN;
		writel(value, base + TCON_GAMMA0);
		value = sp7350_tcon_gamma_poll(base);
		if (!(value & SP7350_TCON_GM_UPDEN))
			table[i] = readl(base + TCON_GAMMA2);
	}
}

void sp7350_tcon_gamma_table_enable(int enable)
{
	void __iomem *base = hwv_base();
	u32 value = 0;

	if (!base)
		return;

	value = readl(base + TCON_GAMMA0);
	if (enable) {
		value |= SP7350_TCON_GM_EN;
		value &= ~(SP7350_TCON_GM_BYPASS | SP7350_TCON_GM_UPDWE);
	} else {
		value &= ~SP7350_TCON_GM_EN;
		value |= SP7350_TCON_GM_BYPASS;
	}
	writel(value, base + TCON_GAMMA0);
}

int sp7350_tcon_rgb_adjust_cp_set(u32 channel_sel, const u8 *cp_src,
				 const u8 *cp_sdt, u32 cp_size)
{
	void __iomem *base = hwv_base();
	u32 cp_base;
	u32 value;
	int i;

	if (!base || !cp_src || !cp_sdt)
		return -ENODEV;
	if (cp_size != 3)
		return -EINVAL;

	if (channel_sel & SP7350_TCON_RGB_ADJ_CHANNEL_R_EN)
		cp_base = TCON_R_ADJ_CP1;
	else if (channel_sel & SP7350_TCON_RGB_ADJ_CHANNEL_G_EN)
		cp_base = TCON_G_ADJ_CP1;
	else if (channel_sel & SP7350_TCON_RGB_ADJ_CHANNEL_B_EN)
		cp_base = TCON_B_ADJ_CP1;
	else
		return -EINVAL;

	for (i = 0; i < cp_size; i++) {
		value = cp_src[i] + (cp_sdt[i] << 8);
		writel(value, base + cp_base + (i << 2));
	}
	return 0;
}

int sp7350_tcon_rgb_adjust_slope_set(u32 channel_sel, const u16 *slope,
				     u32 slope_size)
{
	void __iomem *base = hwv_base();
	u32 slope_base;
	int i;

	if (!base || !slope)
		return -ENODEV;
	if (slope_size != SP7350_TCON_RGB_ADJ_SLOPE_SIZE)
		return -EINVAL;

	if (channel_sel & SP7350_TCON_RGB_ADJ_CHANNEL_R_EN)
		slope_base = TCON_R_ADJ_SLOPE0;
	else if (channel_sel & SP7350_TCON_RGB_ADJ_CHANNEL_G_EN)
		slope_base = TCON_G_ADJ_SLOPE0;
	else if (channel_sel & SP7350_TCON_RGB_ADJ_CHANNEL_B_EN)
		slope_base = TCON_B_ADJ_SLOPE0;
	else
		return -EINVAL;

	for (i = 0; i < slope_size; i++)
		writel(slope[i], base + slope_base + (i << 2));
	return 0;
}

int sp7350_tcon_rgb_adjust_cp_get(u32 channel_sel, u8 *cp_src, u8 *cp_sdt,
				 u32 cp_size)
{
	void __iomem *base = hwv_base();
	u32 cp_base;
	u32 value;
	int i;

	if (!base || !cp_src || !cp_sdt)
		return -ENODEV;
	if (cp_size != 3)
		return -EINVAL;

	if (channel_sel & SP7350_TCON_RGB_ADJ_CHANNEL_R_EN)
		cp_base = TCON_R_ADJ_CP1;
	else if (channel_sel & SP7350_TCON_RGB_ADJ_CHANNEL_G_EN)
		cp_base = TCON_G_ADJ_CP1;
	else if (channel_sel & SP7350_TCON_RGB_ADJ_CHANNEL_B_EN)
		cp_base = TCON_B_ADJ_CP1;
	else
		return -EINVAL;

	for (i = 0; i < cp_size; i++) {
		value = readl(base + cp_base + (i << 2));
		cp_src[i] = value & SP7350_TCON_RGB_ADJ_CP_SRC_MASK;
		cp_sdt[i] = (value & SP7350_TCON_RGB_ADJ_CP_SDT_MASK) >> 8;
	}
	return 0;
}

int sp7350_tcon_rgb_adjust_slope_get(u32 channel_sel, u16 *slope,
				     u32 slope_size)
{
	void __iomem *base = hwv_base();
	u32 slope_base;
	int i;

	if (!base || !slope)
		return -ENODEV;
	if (slope_size != SP7350_TCON_RGB_ADJ_SLOPE_SIZE)
		return -EINVAL;

	if (channel_sel & SP7350_TCON_RGB_ADJ_CHANNEL_R_EN)
		slope_base = TCON_R_ADJ_SLOPE0;
	else if (channel_sel & SP7350_TCON_RGB_ADJ_CHANNEL_G_EN)
		slope_base = TCON_G_ADJ_SLOPE0;
	else if (channel_sel & SP7350_TCON_RGB_ADJ_CHANNEL_B_EN)
		slope_base = TCON_B_ADJ_SLOPE0;
	else
		return -EINVAL;

	for (i = 0; i < slope_size; i++)
		slope[i] = readl(base + slope_base + (i << 2));
	return 0;
}

void sp7350_tcon_rgb_adjust_enable(u32 channel_sel)
{
	void __iomem *base = hwv_base();
	u32 value;

	if (!base)
		return;

	value = readl(base + TCON_RGB_ADJ_CTRL);
	value &= ~(SP7350_TCON_RGB_ADJ_R_EN | SP7350_TCON_RGB_ADJ_G_EN |
		   SP7350_TCON_RGB_ADJ_B_EN);
	if (channel_sel & SP7350_TCON_RGB_ADJ_CHANNEL_R_EN)
		value |= SP7350_TCON_RGB_ADJ_R_EN;
	if (channel_sel & SP7350_TCON_RGB_ADJ_CHANNEL_G_EN)
		value |= SP7350_TCON_RGB_ADJ_G_EN;
	if (channel_sel & SP7350_TCON_RGB_ADJ_CHANNEL_B_EN)
		value |= SP7350_TCON_RGB_ADJ_B_EN;
	writel(value, base + TCON_RGB_ADJ_CTRL);
}

void sp7350_tcon_enhanced_dither_6bit_set(u32 mode, u32 table_v_shift_en,
					 u32 table_h_shift_en)
{
	void __iomem *base = hwv_base();
	u32 value;

	if (!base)
		return;

	value = readl(base + TCON_DITHER_TVOUT);
	if (mode == SP7350_TCON_DITHER_6BIT_MODE_ROBUST)
		value |= SP7350_TCON_DITHER_6BIT_MODE;
	else
		value &= ~SP7350_TCON_DITHER_6BIT_MODE;

	if (table_v_shift_en)
		value |= SP7350_TCON_DITHER_6BIT_TABLE_V_SHIFT_EN;
	else
		value &= ~SP7350_TCON_DITHER_6BIT_TABLE_V_SHIFT_EN;

	if (table_h_shift_en)
		value |= SP7350_TCON_DITHER_6BIT_TABLE_H_SHIFT_EN;
	else
		value &= ~SP7350_TCON_DITHER_6BIT_TABLE_H_SHIFT_EN;

	writel(value, base + TCON_DITHER_TVOUT);

	value = readl(base + TCON_TCON0);
	value &= ~(SP7350_TCON_DOT_RGB888_MASK | SP7350_TCON_OUT_PACKAGE_MASK);
	value |= SP7350_TCON_OUT_PACKAGE_SET(SP7350_TCON_OUT_PACKAGE_DSI_RGB666_24);
	writel(value, base + TCON_TCON0);
}

void sp7350_tcon_enhanced_dither_8bit_set(void)
{
	void __iomem *base = hwv_base();
	u32 value;

	if (!base)
		return;

	value = readl(base + TCON_TCON0);
	value &= ~SP7350_TCON_OUT_PACKAGE_MASK;
	value |= SP7350_TCON_DOT_RGB888_MASK |
		SP7350_TCON_OUT_PACKAGE_SET(SP7350_TCON_OUT_PACKAGE_DSI_RGB888);
	writel(value, base + TCON_TCON0);
}

void sp7350_tcon_enhanced_dither_set(u32 rgbc_sel, u32 method,
				     u32 temporal_mode_en, u32 dot_mode)
{
	void __iomem *base = hwv_base();
	u32 value;

	if (!base)
		return;

	value = readl(base + TCON_DITHER_TVOUT);

	if (rgbc_sel == SP7350_TCON_DITHER_RGBC_SEL_RGB)
		value |= SP7350_TCON_DITHER_RGBC_SEL;
	else
		value &= ~SP7350_TCON_DITHER_RGBC_SEL;

	if (method == SP7350_TCON_DITHER_INIT_MODE_METHOD1)
		value |= SP7350_TCON_DITHER_INIT_MODE;
	else
		value &= ~SP7350_TCON_DITHER_INIT_MODE;

	if (temporal_mode_en)
		value |= SP7350_TCON_DITHER_TEMP_EN;
	else
		value &= ~SP7350_TCON_DITHER_TEMP_EN;

	value &= ~SP7350_TCON_DITHER_PANEL_DOT_MODE_MASK;
	value |= SP7350_TCON_DITHER_PANEL_DOT_MODE_SET(dot_mode);

	writel(value, base + TCON_DITHER_TVOUT);
}

void sp7350_tcon_enhanced_dither_enable(u32 enable)
{
	void __iomem *base = hwv_base();
	u32 value;

	if (!base)
		return;

	value = readl(base + TCON_DITHER_TVOUT);
	if (enable)
		value |= SP7350_TCON_DITHER_NEW_EN;
	else
		value &= ~SP7350_TCON_DITHER_NEW_EN;
	writel(value, base + TCON_DITHER_TVOUT);
}

#define BIT_SWAP_IN_EN   1  /* DI[23:0] = {B G R} */
int sp7350_tcon_bitswap_set(int bit_mode, int channel_mode)
{
	void __iomem *base = hwv_base();
	u32 value;
	u32 dotmap[24], tmp[24];
	u32 *dotr, *dotg, *dotb;
	int i;

	if (!base)
		return -ENODEV;

	for (i = 0; i < 24; i++)
		tmp[i] = i;

#if BIT_SWAP_IN_EN
	dotr = tmp;
	dotg = tmp + 8;
	dotb = tmp + 16;
#else
	dotb = tmp;
	dotg = tmp + 8;
	dotr = tmp + 16;
#endif

	if (SP7350_TCON_BIT_SW_CHNL_RGB == channel_mode) {
#if BIT_SWAP_IN_EN
		memcpy(dotmap, dotr, 8 * sizeof(tmp[0]));
		memcpy(dotmap + 8, dotg, 8 * sizeof(tmp[0]));
		memcpy(dotmap + 16, dotb, 8 * sizeof(tmp[0]));
#else
		memcpy(dotmap + 16, dotr, 8 * sizeof(tmp[0]));
		memcpy(dotmap + 8, dotg, 8 * sizeof(tmp[0]));
		memcpy(dotmap, dotb, 8 * sizeof(tmp[0]));
#endif
	} else if (SP7350_TCON_BIT_SW_CHNL_RBG == channel_mode) {
#if BIT_SWAP_IN_EN
		memcpy(dotmap, dotr, 8 * sizeof(tmp[0]));
		memcpy(dotmap + 8, dotb, 8 * sizeof(tmp[0]));
		memcpy(dotmap + 16, dotg, 8 * sizeof(tmp[0]));
#else
		memcpy(dotmap + 16, dotr, 8 * sizeof(tmp[0]));
		memcpy(dotmap + 8, dotb, 8 * sizeof(tmp[0]));
		memcpy(dotmap, dotg, 8 * sizeof(tmp[0]));
#endif
	} else if (SP7350_TCON_BIT_SW_CHNL_GBR == channel_mode) {
#if BIT_SWAP_IN_EN
		memcpy(dotmap, dotg, 8 * sizeof(tmp[0]));
		memcpy(dotmap + 8, dotb, 8 * sizeof(tmp[0]));
		memcpy(dotmap + 16, dotr, 8 * sizeof(tmp[0]));
#else
		memcpy(dotmap + 16, dotg, 8 * sizeof(tmp[0]));
		memcpy(dotmap + 8, dotb, 8 * sizeof(tmp[0]));
		memcpy(dotmap, dotr, 8 * sizeof(tmp[0]));
#endif
	} else if (SP7350_TCON_BIT_SW_CHNL_GRB == channel_mode) {
#if BIT_SWAP_IN_EN
		memcpy(dotmap, dotg, 8 * sizeof(tmp[0]));
		memcpy(dotmap + 8, dotr, 8 * sizeof(tmp[0]));
		memcpy(dotmap + 16, dotb, 8 * sizeof(tmp[0]));
#else
		memcpy(dotmap + 16, dotg, 8 * sizeof(tmp[0]));
		memcpy(dotmap + 8, dotr, 8 * sizeof(tmp[0]));
		memcpy(dotmap, dotb, 8 * sizeof(tmp[0]));
#endif
	} else if (SP7350_TCON_BIT_SW_CHNL_BRG == channel_mode) {
#if BIT_SWAP_IN_EN
		memcpy(dotmap, dotb, 8 * sizeof(tmp[0]));
		memcpy(dotmap + 8, dotr, 8 * sizeof(tmp[0]));
		memcpy(dotmap + 16, dotg, 8 * sizeof(tmp[0]));
#else
		memcpy(dotmap + 16, dotb, 8 * sizeof(tmp[0]));
		memcpy(dotmap + 8, dotr, 8 * sizeof(tmp[0]));
		memcpy(dotmap, dotg, 8 * sizeof(tmp[0]));
#endif
	} else if (SP7350_TCON_BIT_SW_CHNL_BGR == channel_mode) {
#if BIT_SWAP_IN_EN
		memcpy(dotmap, dotb, 8 * sizeof(tmp[0]));
		memcpy(dotmap + 8, dotg, 8 * sizeof(tmp[0]));
		memcpy(dotmap + 16, dotr, 8 * sizeof(tmp[0]));
#else
		memcpy(dotmap + 16, dotb, 8 * sizeof(tmp[0]));
		memcpy(dotmap + 8, dotg, 8 * sizeof(tmp[0]));
		memcpy(dotmap, dotr, 8 * sizeof(tmp[0]));
#endif
	} else {
		return -EINVAL;
	}

	if (SP7350_TCON_BIT_SW_BIT_LSB == bit_mode) {
		for (i = 0; i < 24; i++)
			tmp[i] = dotmap[23 - i];
		memcpy(dotmap, tmp, 24 * sizeof(tmp[0]));
	}

	for (i = 0; i < 8; i++) {
		value = FIELD_PREP(GENMASK(4, 0), dotmap[i * 3]) |
			FIELD_PREP(GENMASK(9, 5), dotmap[i * 3 + 1]) |
			FIELD_PREP(GENMASK(14, 10), dotmap[i * 3 + 2]);
		writel(value, base + TCON_BIT_SWAP_G0 + (i << 2));
		pr_info("DOUT[%2d %2d %2d] = DIN[%2d %2d %2d]\n",
			i * 3, i * 3 + 1, i * 3 + 2,
			dotmap[i * 3], dotmap[i * 3 + 1], dotmap[i * 3 + 2]);
	}
	return 0;
}

void sp7350_tcon_bitswap_enable(int enable)
{
	void __iomem *base = hwv_base();
	u32 value;

	if (!base)
		return;

	value = readl(base + TCON_BIT_SWAP_CFG);
	if (enable)
		value |= SP7350_TCON_BIT_SW_ON;
	else
		value &= ~SP7350_TCON_BIT_SW_ON;
	writel(value, base + TCON_BIT_SWAP_CFG);
}

/* ------------------------------------------------------------------------
 * MIPITX (debug dump; reads from DSI component's regs / ao_moon3)
 */
static const char * const mipitx_video_fmt[] = {
	"non-burst sync pulse", "non-burst sync event", "none", "none"
};
static const char * const mipitx_video_pkt[] = {
	"DSI-RGB565/CSI-16bits", "DSI-RGB666-18bits", "DSI-RGB666-24bits",
	"DSI-RGB888/CSI-24bits", "CSI-YUV422-20bits", "none", "none", "none"
};
static const u32 sp7350_txpll_prediv_int[] = { 1, 2, 5, 8 };
static const u32 sp7350_txpll_pstdiv_int[] = { 1, 2, 4, 8, 16 };
static const u32 sp7350_txpll_endiv5_int[] = { 1, 5 };

static void sp7350_mipitx_print(void)
{
	void __iomem *base = hwv_mipitx_base();
	u32 value, mipitx_mode, mipitx_mode1, mipitx_analog_en;
	u32 mipitx_csi_dt, mipitx_csi_fe;

	if (!base)
		return;

	value = readl(base + MIPITX_CORE_CTRL);
	mipitx_analog_en = FIELD_GET(GENMASK(24, 24), value);
	pr_info("  CORE (INPUT[%s] MIPITX Module[%s])\n",
		FIELD_GET(GENMASK(28, 28), value) ? "En " : "Dis",
		FIELD_GET(GENMASK(0, 0), value) ? "En " : "Dis");
	pr_info("  CORE LANE_NUM=%02ld\n",
		FIELD_GET(GENMASK(5, 4), value) + 1);

	value = readl(base + MIPITX_CTRL);
	mipitx_mode = FIELD_GET(GENMASK(0, 0), value);
	value = readl(base + MIPITX_ANALOG_CTRL2);
	mipitx_mode1 = FIELD_GET(GENMASK(0, 0), value);
	pr_info("  PHY [%s][%s] with [%s] Mode\n",
		mipitx_analog_en ? "En " : "Dis",
		mipitx_mode1 ? "Normal Mode" : "Under RESET",
		mipitx_mode ? "CSI" : "DSI");

	mipitx_csi_dt = FIELD_GET(GENMASK(9, 4), value);
	mipitx_csi_fe = FIELD_GET(GENMASK(19, 12), value);
	pr_info("  Param FE=%04d(CSI) DT=%04d(CSI)\n",
		mipitx_csi_fe, mipitx_csi_dt);

	value = readl(base + MIPITX_VM_HT_CTRL);
	pr_info("  Param (HSA/HFP/HBP)=(%04ld %04ld %04ld)\n",
		FIELD_GET(GENMASK(31, 24), value),
		FIELD_GET(GENMASK(23, 16), value),
		FIELD_GET(GENMASK(11, 0), value));

	value = readl(base + MIPITX_VM_VT0_CTRL);
	pr_info("  Param (VSA/VFP/VBP)=(%04ld %04ld %04ld)\n",
		FIELD_GET(GENMASK(23, 16), value),
		FIELD_GET(GENMASK(15, 8), value),
		FIELD_GET(GENMASK(7, 0), value));

	value = readl(base + MIPITX_VM_VT1_CTRL);
	pr_info("  Param VACT= %04ld(0x%04lx)\n",
		FIELD_GET(GENMASK(15, 0), value),
		FIELD_GET(GENMASK(15, 0), value));

	value = readl(base + MIPITX_FORMAT_CTRL);
	pr_info("  video fmt VTF(tim)=%s\n",
		mipitx_video_fmt[FIELD_GET(GENMASK(13, 12), value)]);
	pr_info("  video fmt VPF(pkt)=%s\n",
		mipitx_video_pkt[FIELD_GET(GENMASK(6, 4), value)]);

	value = readl(base + MIPITX_WORD_CNT);
	pr_info("  data PIXEL_CNT=%04ld(0x%04lx)\n",
		FIELD_GET(GENMASK(31, 16), value),
		FIELD_GET(GENMASK(31, 16), value));
	pr_info("  data  WORD_CNT=%04ld(0x%04lx)\n",
		FIELD_GET(GENMASK(15, 0), value),
		FIELD_GET(GENMASK(15, 0), value));

	value = readl(base + MIPITX_LANE_TIME_CTRL);
	pr_info("  tim T_HS-EXIT=(%04ld) T_LPX=(%04ld)\n",
		FIELD_GET(GENMASK(23, 16), value),
		FIELD_GET(GENMASK(7, 0), value));

	value = readl(base + MIPITX_CLK_TIME_CTRL0);
	pr_info("  tim T_CLK-(PREPARE/ZERO)=(%04ld %04ld)\n",
		FIELD_GET(GENMASK(24, 16), value),
		FIELD_GET(GENMASK(9, 0), value));

	value = readl(base + MIPITX_CLK_TIME_CTRL1);
	pr_info("  tim T_CLK-(TRAIL/PRE/POST)=(%04ld %04ld %04ld)\n",
		FIELD_GET(GENMASK(31, 25), value),
		FIELD_GET(GENMASK(24, 16), value),
		FIELD_GET(GENMASK(9, 0), value));

	value = readl(base + MIPITX_DATA_TIME_CTRL0);
	pr_info("  tim T_HS-(TRAIL/PREPARE/ZERO)=(%04ld %04ld %04ld)\n",
		FIELD_GET(GENMASK(31, 25), value),
		FIELD_GET(GENMASK(24, 16), value),
		FIELD_GET(GENMASK(9, 0), value));

	value = readl(base + MIPITX_INFO_STATUS);
	pr_info("  MIPITX_INFO_STATUS MIPITX %s (TX_PHY %s)\n",
		FIELD_GET(GENMASK(24, 24), value) ? "ON" : "OFF",
		FIELD_GET(GENMASK(0, 0), value) ? "X" : "O");

	value = readl(base + MIPITX_ULPS_DELAY);
	pr_info("  ULPS wake up delay=%04ld(0x%04lx)\n",
		FIELD_GET(GENMASK(15, 0), value),
		FIELD_GET(GENMASK(15, 0), value));

	value = readl(base + MIPITX_BLANK_POWER_CTRL);
	pr_info("  blank (HSA/HBP/HFP/BLLP)_BM=[%s %s %s %s]spd\n",
		FIELD_GET(GENMASK(12, 12), value) ? "H" : "L",
		FIELD_GET(GENMASK(8, 8), value) ? "H" : "L",
		FIELD_GET(GENMASK(4, 4), value) ? "H" : "L",
		FIELD_GET(GENMASK(0, 0), value) ? "H" : "L");

	value = readl(base + MIPITX_OP_CTRL);
	pr_info("  [%s]cmd trans at LP mode\n",
		FIELD_GET(GENMASK(20, 20), value) ? "En " : "Dis");

	value = readl(base + MIPITX_CLK_CTRL);
	pr_info("  [%s]clk lane H spd mode\n",
		FIELD_GET(GENMASK(0, 0), value) ? "En " : "Dis");
}

void sp7350_mipitx_decrypt_info(void)
{
	pr_info("G204 G205 MIPITX Info\n");
	sp7350_mipitx_print();
}

void sp7350_mipitx_resolution_chk(void)
{
	pr_info("MIPITX resolution chk\n");
	sp7350_mipitx_print();
}

void sp7350_mipitx_timing_get(void)
{
	pr_info("MIPITX Timing Get\n");
	sp7350_mipitx_print();
}

void sp7350_mipitx_pllclk_dbg(void)
{
	void __iomem *ao_moon3 = hwv_ao_moon3_base();
	u32 value1, value2;
	u32 tmp_value1, tmp_value2, tmp_value3;

	if (!ao_moon3)
		return;

	value1 = readl(ao_moon3 + MIPITX_AO_MOON3_14);
	value2 = readl(ao_moon3 + MIPITX_AO_MOON3_25);
	tmp_value1 = 25 * ((FIELD_GET(GENMASK(15, 15), value1) ? 2 : 1) *
			 (FIELD_GET(GENMASK(14, 7), value1) + 64)) /
			 (FIELD_GET(GENMASK(2, 1), value1) ? 2 : 1);
	tmp_value2 = (tmp_value1 * 10) /
			 ((sp7350_pllh_pstdiv_int[FIELD_GET(GENMASK(6, 3), value1)]) *
			  (sp7350_pllh_mipitx_sel_int[FIELD_GET(GENMASK(11, 7), value2)]));
	tmp_value3 = (tmp_value1 * 1000) /
			 ((sp7350_pllh_pstdiv_int[FIELD_GET(GENMASK(6, 3), value1)]) *
			  (sp7350_pllh_mipitx_sel_int[FIELD_GET(GENMASK(11, 7), value2)]));
	pr_info("     PLLH FVCO %04d MHz , pix_clk %03d.%02d MHz\n",
		tmp_value1, tmp_value2, (tmp_value3 - tmp_value2 * 100));
}

void sp7350_mipitx_txpll_dbg(void)
{
	void __iomem *base = hwv_mipitx_base();
	u32 value1, value2;
	u32 tmp_value1, tmp_value2, tmp_value3;

	if (!base)
		return;

	value1 = readl(base + MIPITX_ANALOG_CTRL6);
	tmp_value1 = 25 * ((FIELD_GET(GENMASK(4, 4), value1) ? 2 : 1) *
			 (FIELD_GET(GENMASK(13, 8), value1))) /
			 (sp7350_txpll_prediv_int[FIELD_GET(GENMASK(1, 0), value1)]);

	tmp_value2 = (tmp_value1) /
			 ((sp7350_txpll_pstdiv_int[FIELD_GET(GENMASK(18, 16), value1)]) *
			  (sp7350_txpll_endiv5_int[FIELD_GET(GENMASK(20, 20), value1)]));
	tmp_value3 = (tmp_value1 * 100) /
			 ((sp7350_txpll_pstdiv_int[FIELD_GET(GENMASK(18, 16), value1)]) *
			  (sp7350_txpll_endiv5_int[FIELD_GET(GENMASK(20, 20), value1)]));
	pr_info("    TXPLL FVCO %04d MHz , bit_clk %03d.%02d MHz\n",
		tmp_value1, tmp_value2, (tmp_value3 - (tmp_value2 * 100)));

	tmp_value2 = (tmp_value1) /
			 ((sp7350_txpll_pstdiv_int[FIELD_GET(GENMASK(18, 16), value1)]) *
			  (sp7350_txpll_endiv5_int[FIELD_GET(GENMASK(20, 20), value1)]) * 8);
	tmp_value3 = (tmp_value1 * 100) /
			 ((sp7350_txpll_pstdiv_int[FIELD_GET(GENMASK(18, 16), value1)]) *
			  (sp7350_txpll_endiv5_int[FIELD_GET(GENMASK(20, 20), value1)]) * 8);
	pr_info("    TXPLL ---- ---- --- , byteclk %03d.%02d MHz\n",
		tmp_value2, (tmp_value3 - (tmp_value2 * 100)));

	value2 = readl(base + MIPITX_LP_CK);
	tmp_value2 = (tmp_value1) /
			 ((sp7350_txpll_pstdiv_int[FIELD_GET(GENMASK(18, 16), value1)]) *
			  (sp7350_txpll_endiv5_int[FIELD_GET(GENMASK(20, 20), value1)]) * 8 *
			  (FIELD_GET(GENMASK(5, 0), value2) + 1));
	tmp_value3 = (tmp_value1 * 100) /
			 ((sp7350_txpll_pstdiv_int[FIELD_GET(GENMASK(18, 16), value1)]) *
			  (sp7350_txpll_endiv5_int[FIELD_GET(GENMASK(20, 20), value1)]) * 8 *
			  (FIELD_GET(GENMASK(5, 0), value2) + 1));
	pr_info("    TXPLL ---- ---- --- , LPCDclk %03d.%02d MHz\n",
		tmp_value2, (tmp_value3 - (tmp_value2 * 100)));
}

/* ------------------------------------------------------------------------
 * Snow SEED test
 *
 * Background:
 *   The DMIX PTG "snow" pattern is generated from an internal SEED LFSR.
 *   The SEED advances every frame in a fixed order, so the TCON_CHECKSUM of
 *   consecutive frames forms a deterministic sequence.  By resetting DMIX,
 *   TCON and TGEN (RST_B 1=>0), the internal SEED is re-synchronised and the
 *   checksum sequence restarts from the beginning.  Reading TCON_CHECKSUM in
 *   the field-start IRQ then yields the per-frame checksum values in order.
 *
 * Test procedure (test_mode = 0, repeatability):
 *   - DMIX/TCON/TGEN RESET
 *   - re-init DMIX/TGEN/TCON registers (cleared by the reset)
 *   - record first 5 TCON_CHECKSUM values in the field-start IRQ
 *   - repeat a few times with the same SEED and check that the 5 recorded
 *     checksum values are identical every time (proves the reset re-syncs
 *     the SEED deterministically).
 *
 * Test procedure (test_mode = 1, seed validity):
 *   - same as above, but write different SP7350_DMIX_PTG_SEED1/SEED2_SET
 *     values before each run and compare the recorded checksum sequences.
 *     Different sequences prove the SEED write takes effect.
 *
 * WARNING: this test is destructive to the running DRM pipeline.  DMIX/TCON/
 * TGEN block resets clear all their registers and the re-init performed here
 * only restores the minimum register set.  The DRM driver state (vblank etc.)
 * may be left inconsistent afterwards; reboot or re-run the DRM mode set if
 * the display no longer works after this test.
 */

#define SP7350_SNOW_SEED_FRAMES		5
#define SP7350_SNOW_SEED_ROUNDS		3

struct sp7350_snow_seed_test_ctx {
	struct drm_crtc *crtc;
	bool active;
	int round;
	int frame_idx;
	u32 frames[SP7350_SNOW_SEED_ROUNDS][SP7350_SNOW_SEED_FRAMES];
	u32 seed1[SP7350_SNOW_SEED_ROUNDS];
	u32 seed2[SP7350_SNOW_SEED_ROUNDS];
};

static struct sp7350_snow_seed_test_ctx snow_seed_ctx;

static void sp7350_snow_seed_fs_hook(struct drm_crtc *crtc)
{
	struct sp7350_snow_seed_test_ctx *ctx = &snow_seed_ctx;
	void __iomem *base = hwv_base();

	if (!READ_ONCE(ctx->active))
		return;
	if (ctx->round >= SP7350_SNOW_SEED_ROUNDS)
		return;
	if (!base || !crtc || crtc != ctx->crtc)
		return;
	smp_rmb();

	ctx->frames[ctx->round][ctx->frame_idx] =
		readl(base + TCON_CHECKSUM) & GENMASK(11, 0);
	ctx->frame_idx++;

	if (ctx->frame_idx >= SP7350_SNOW_SEED_FRAMES) {
		WRITE_ONCE(ctx->active, false);
		pr_info("  round %d done: seed1=%u seed2=%u\n",
			ctx->round, ctx->seed1[ctx->round], ctx->seed2[ctx->round]);
	}
}

void sp7350_dmix_snow_seed_test(u32 seed1, u32 seed2, u32 test_mode)
{
	struct sp7350_snow_seed_test_ctx *ctx = &snow_seed_ctx;
	struct drm_crtc *crtc = NULL;
	void __iomem *base = hwv_base();
	u32 value;
	int i, r;
	int identical = 1;

	if (!base)
		return;

	pr_info("snow seed test start: test_mode=%u seed1=0x%08x seed2=0x%08x\n",
		test_mode, seed1, seed2);
	pr_info("[WARN] destructive test: DMIX/TCON/TGEN will be reset, "
		"DRM pipeline state may be broken afterwards.\n");

	drm_for_each_crtc(crtc, &hw_validation_dev->base)
		break;
	if (!crtc) {
		pr_err("snow seed test: no crtc found\n");
		return;
	}

	/*
	 * The field-start IRQ handler only invokes our hook while the DRM
	 * vblank is enabled (sp_crtc->irq_hw_enabled).  Grab a vblank
	 * reference so the hook fires even if no user-space client keeps
	 * vblank enabled.
	 */
	if (drm_crtc_vblank_get(crtc)) {
		pr_err("snow seed test: failed to enable vblank\n");
		return;
	}

	ctx->crtc = crtc;
	ctx->active = false;
	memset(ctx->frames, 0, sizeof(ctx->frames));

	/* register field-start hook */
	sp7350_crtc_debug_fs_hook_set(sp7350_snow_seed_fs_hook);

	for (r = 0; r < SP7350_SNOW_SEED_ROUNDS; r++) {
		u32 seed1_val, seed2_val;

		if (test_mode == 0) {
			seed1_val = 0;
			seed2_val = 0;
		} else {
			seed1_val = (r == 0) ? seed1 : (seed1 + 1 + r);
			seed2_val = (r == 0) ? seed2 : (seed2 + 1 + r);
		}

		ctx->seed1[r] = seed1_val;
		ctx->seed2[r] = seed2_val;

		/*
		 * DMIX/TCON/TGEN RST_B: 1=>0 (assert) then 0=>1 (deassert).
		 * This re-synchronises the internal SEED generator.
		 */
		sp7350_dsi_debug_reset_dmix_tcon_tgen(1);
		udelay(10);
		sp7350_dsi_debug_reset_dmix_tcon_tgen(0);

		/* registers were cleared by the reset: re-init display */
		sp7350_crtc_debug_reinit(crtc);

		/* enable TCON checksum */
		value = readl(base + TCON_TCON5);
		value |= SP7350_TCON_CHK_SUM_EN;
		writel(value, base + TCON_TCON5);

		/* set snow pattern */
		sp7350_dmix_ptg_set(SP7350_DMIX_BIST_SNOW, 0x29f06e);

		/* write the SEED values */
		value = readl(base + DMIX_PTG_CONFIG_1);
		value &= ~(GENMASK(25, 24) | GENMASK(23, 16));
		value |= SP7350_DMIX_PTG_SEED1_SET(seed1_val) |
			 SP7350_DMIX_PTG_SEED2_SET(seed2_val);
		writel(value, base + DMIX_PTG_CONFIG_1);

		pr_info("  round %d: seed1=%u seed2=%u, waiting for %d frames...\n",
			r, seed1_val, seed2_val, SP7350_SNOW_SEED_FRAMES);

		/* arm capture AFTER display reconfigured */
		ctx->round = r;
		ctx->frame_idx = 0;
		smp_wmb();
		WRITE_ONCE(ctx->active, true);

		/* wait for the field-start hook to collect 5 frames */
		for (i = 0; i < 100 && READ_ONCE(ctx->active); i++) {
			usleep_range(2000, 5000);
		}

		if (READ_ONCE(ctx->active)) {
			pr_info("  round %d: timeout, only %d frame(s) captured\n",
				r, ctx->frame_idx);
			WRITE_ONCE(ctx->active, false);
		}

		/* dump this round */
		for (i = 0; i < ctx->frame_idx; i++)
			pr_info("    frame %d: checksum = 0x%03lx\n", i,
				(unsigned long)ctx->frames[r][i]);
	}

	/* unregister hook */
	sp7350_crtc_debug_fs_hook_set(NULL);
	drm_crtc_vblank_put(crtc);

	/* compare rounds */
	if (test_mode == 0) {
		for (r = 1; r < SP7350_SNOW_SEED_ROUNDS; r++) {
			for (i = 0; i < SP7350_SNOW_SEED_FRAMES; i++) {
				if (ctx->frames[0][i] != ctx->frames[r][i]) {
					identical = 0;
					break;
				}
			}
			if (!identical)
				break;
		}
		pr_info("snow seed repeatability: %s\n",
			identical ? "PASS (identical across rounds)" :
				   "FAIL (checksum sequence differs)");
	} else {
		for (i = 0; i < SP7350_SNOW_SEED_FRAMES; i++) {
			if (ctx->frames[0][i] != ctx->frames[1][i]) {
				identical = 0;
				break;
			}
		}
		pr_info("snow seed validity: %s\n",
			!identical ? "PASS (SEED change affects checksum)" :
				    "FAIL (checksum unchanged after SEED change)");
	}

	pr_info("snow seed test done\n");
}