/* SPDX-License-Identifier: GPL-2.0+ */
/*
 * Sunplus SP7350 SoC DRM debugfs / display hw validation header.
 *
 * The content compiled under CONFIG_DRM_SP7350_DISP_DEBUG is the debug/test
 * interface ported from the legacy display driver (drivers/media/platform/
 * sunplus/display/sp7350/sp7350_disp_debug.c). It is intentionally kept
 * self-contained: it does not modify the DRM driver's normal logic and is
 * only enabled when CONFIG_DRM_SP7350_DISP_DEBUG=y.
 */
#ifndef __SP7350_DRM_DEBUGFS_H__
#define __SP7350_DRM_DEBUGFS_H__

#include "sp7350_drm_drv.h"

#if defined(CONFIG_DRM_SP7350_DISP_DEBUG)

#include <linux/proc_fs.h>

/*
 * /proc/disp_mon entry and proc ops. Created in sp7350_drm_drv probe(),
 * removed in sp7350_drm_drv remove().
 */
extern struct proc_dir_entry *sp7350_disp_mon_entry;
extern const struct proc_ops sp_disp_mon_proc_ops;
#define SP7350_MON_PROC_NAME    "disp_mon"

/* Pull in plane.h for the SP7350_DMIX_* layer / fg_sel / bist pattern
 * macros that the debug command parser uses (these are already defined
 * in sp7350_drm_plane.h, so we must not redefine them here).
 */
#include "sp7350_drm_plane.h"

/*
 * HW validation context registration, called from sp7350_drm_bind()
 * after the crtc component has set sp_dev->crtc_regs.
 */
void sp7350_hw_validation_register(struct drm_device *drm);
void sp7350_hw_validation_unregister(struct drm_device *drm);

/* DSI register base accessors for MIPITX dump functions. */
void __iomem *sp7350_mipitx_debug_regs_get(struct drm_device *drm);
void __iomem *sp7350_mipitx_debug_ao_moon3_get(struct drm_device *drm);

/*
 * Local enum / constant copies that the test code needs but which live
 * in the legacy display driver headers. They match the original values
 * exactly so the ported test code is behaviour-identical.
 */
enum sp7350_layer_id {
	SP7350_LAYER_OSD0   = 0x0,
	SP7350_LAYER_OSD1   = 0x1,
	SP7350_LAYER_OSD2   = 0x2,
	SP7350_LAYER_OSD3   = 0x3,
};

/* TCON RGB Adjust sizes (from sp7350_disp_tcon.h) */
#define SP7350_TCON_RGB_ADJ_CP_SIZE              3
#define SP7350_TCON_RGB_ADJ_SLOPE_SIZE           4

/* TGEN DTG ADJ (from sp7350_disp_tgen.h) */
#define SP7350_TGEN_RESET                         BIT(0)
#define SP7350_TGEN_DTG_ADJ_MASKA                 GENMASK(13, 8)
#define SP7350_TGEN_DTG_ADJ_MASKB                 GENMASK(5, 0)
#define SP7350_TGEN_DTG_ADJ_MASKA_SET(adj)        FIELD_PREP(GENMASK(13, 8), adj)
#define SP7350_TGEN_DTG_ADJ_MASKB_SET(adj)        FIELD_PREP(GENMASK(5, 0), adj)
#define SP7350_TGEN_DTG_ADJ1_VPP0(adj)           FIELD_PREP(GENMASK(13, 8), adj)
#define SP7350_TGEN_DTG_ADJ2_OSD3(adj)           FIELD_PREP(GENMASK(13, 8), adj)
#define SP7350_TGEN_DTG_ADJ2_OSD2(adj)           FIELD_PREP(GENMASK(5, 0), adj)
#define SP7350_TGEN_DTG_ADJ3_OSD1(adj)           FIELD_PREP(GENMASK(13, 8), adj)
#define SP7350_TGEN_DTG_ADJ3_OSD0(adj)           FIELD_PREP(GENMASK(5, 0), adj)
#define SP7350_TGEN_DTG_ADJ4_PTG(adj)            FIELD_PREP(GENMASK(13, 8), adj)
#define SP7350_TGEN_DTG_ADJ_VPP0                 0x0
#define SP7350_TGEN_DTG_ADJ_VPP1                 0x1
#define SP7350_TGEN_DTG_ADJ_VPP2                 0x2
#define SP7350_TGEN_DTG_ADJ_OSD0                 0x3
#define SP7350_TGEN_DTG_ADJ_OSD1                 0x4
#define SP7350_TGEN_DTG_ADJ_OSD2                 0x5
#define SP7350_TGEN_DTG_ADJ_OSD3                 0x6
#define SP7350_TGEN_DTG_ADJ_PTG                  0x7
#define SP7350_TGEN_DTG_ADJ_ALL                  0x8

/* MIPITX mode */
#define SP7350_MIPITX_DSI       0
#define SP7350_MIPITX_CSI       1

/* TCON TPG (from sp7350_disp_tcon.h) */
#define SP7350_TCON_TPG_PATTERN                    GENMASK(5, 2)
#define SP7350_TCON_TPG_PATTERN_SET(pat)           FIELD_PREP(GENMASK(5, 2), pat)
#define SP7350_TCON_TPG_PATTERN_H_1_BAR            0x0
#define SP7350_TCON_TPG_PATTERN_H_2_RAMP           0x1
#define SP7350_TCON_TPG_PATTERN_H_3_ODD            0x2
#define SP7350_TCON_TPG_PATTERN_V_1_BAR            0x3
#define SP7350_TCON_TPG_PATTERN_V_2_RAMP           0x4
#define SP7350_TCON_TPG_PATTERN_V_3_ODD            0x5
#define SP7350_TCON_TPG_PATTERN_HV_1_CHK           0x6
#define SP7350_TCON_TPG_PATTERN_HV_2_FRAME         0x7
#define SP7350_TCON_TPG_PATTERN_HV_3_MOI_A         0x8
#define SP7350_TCON_TPG_PATTERN_HV_4_MOI_B         0x9
#define SP7350_TCON_TPG_PATTERN_HV_5_CONTR         0xa
#define SP7350_TCON_TPG_MODE                       GENMASK(1, 0)
#define SP7350_TCON_TPG_MODE_SET(mod)              FIELD_PREP(GENMASK(1, 0), mod)
#define SP7350_TCON_TPG_MODE_NORMAL                0x0
#define SP7350_TCON_TPG_MODE_INTERNAL              0x1
#define SP7350_TCON_TPG_MODE_EXTERNAL              0x2

/* TCON TCON0 (DOT / OUT_PACKAGE) */
#define SP7350_TCON_DOT_RGB888_MASK                BIT(15)
#define SP7350_TCON_DOT_RGB666                     0x0
#define SP7350_TCON_DOT_RGB888                     0x1
#define SP7350_TCON_OUT_PACKAGE_MASK                GENMASK(5, 3)
#define SP7350_TCON_OUT_PACKAGE_SET(fmt)           FIELD_PREP(GENMASK(5, 3), fmt)
#define SP7350_TCON_OUT_PACKAGE_DSI_RGB565         0x0
#define SP7350_TCON_OUT_PACKAGE_CSI_RGB565         0x1
#define SP7350_TCON_OUT_PACKAGE_CSI_YUY2           0x2
#define SP7350_TCON_OUT_PACKAGE_DSI_RGB666_18      0x3
#define SP7350_TCON_OUT_PACKAGE_DSI_RGB888         0x4
#define SP7350_TCON_OUT_PACKAGE_DSI_RGB666_24      0x5
#define SP7350_TCON_OUT_PACKAGE_CSI_RGB888         0x6
#define SP7350_TCON_DITHER_YUV_EN                  BIT(6)
#define SP7350_TCON_HVIF_EN                       BIT(1)
#define SP7350_TCON_YU_SWAP                       BIT(0)

/* TCON TCON5 */
#define SP7350_TCON_CHK_SUM_EN                     BIT(2)
#define SP7350_TCON_AFIFO_DIS                     BIT(3)

/* TCON RGB Adjust (from sp7350_disp_tcon.h) */
#define SP7350_TCON_RGB_ADJ_B_EN                   BIT(2)
#define SP7350_TCON_RGB_ADJ_G_EN                   BIT(1)
#define SP7350_TCON_RGB_ADJ_R_EN                   BIT(0)
#define SP7350_TCON_RGB_ADJ_CHANNEL_R_EN           1
#define SP7350_TCON_RGB_ADJ_CHANNEL_G_EN           2
#define SP7350_TCON_RGB_ADJ_CHANNEL_B_EN           4
#define SP7350_TCON_RGB_ADJ_CP_SDT_MASK            GENMASK(15, 8)
#define SP7350_TCON_RGB_ADJ_CP_SDT_SET(val)        FIELD_PREP(GENMASK(15, 8), val)
#define SP7350_TCON_RGB_ADJ_CP_SRC_MASK            GENMASK(7, 0)
#define SP7350_TCON_RGB_ADJ_CP_SRC_SET(val)        FIELD_PREP(GENMASK(7, 0), val)

/* TCON DITHER (TCON_DITHER_TVOUT) */
#define SP7350_TCON_DITHER_PANEL_DOT_MODE_MASK       GENMASK(9, 8)
#define SP7350_TCON_DITHER_PANEL_DOT_MODE_SET(mode)  FIELD_PREP(GENMASK(9, 8), mode)
#define SP7350_TCON_DITHER_PANEL_DOT_MODE_1DOT       0
#define SP7350_TCON_DITHER_PANEL_DOT_MODE_H2DOT      1
#define SP7350_TCON_DITHER_PANEL_DOT_MODE_V2DOT      2
#define SP7350_TCON_DITHER_PANEL_DOT_MODE_2DOT       3
#define SP7350_TCON_DITHER_6BIT_MODE                 BIT(6)
#define SP7350_TCON_DITHER_6BIT_MODE_MATCHED         0
#define SP7350_TCON_DITHER_6BIT_MODE_ROBUST          1
#define SP7350_TCON_DITHER_6BIT_TABLE_V_SHIFT_EN     BIT(5)
#define SP7350_TCON_DITHER_6BIT_TABLE_H_SHIFT_EN     BIT(4)
#define SP7350_TCON_DITHER_NEW_EN                    BIT(3)
#define SP7350_TCON_DITHER_TEMP_EN                   BIT(2)
#define SP7350_TCON_DITHER_INIT_MODE                 BIT(1)
#define SP7350_TCON_DITHER_INIT_MODE_METHOD2         0
#define SP7350_TCON_DITHER_INIT_MODE_METHOD1         1
#define SP7350_TCON_DITHER_RGBC_SEL                  BIT(0)
#define SP7350_TCON_DITHER_RGBC_SEL_R                0
#define SP7350_TCON_DITHER_RGBC_SEL_RGB              1

/* TCON BIT SWAP */
#define SP7350_TCON_BIT_SW_ON                       BIT(0)
#define SP7350_TCON_BIT_SW_BIT_MSB                  0
#define SP7350_TCON_BIT_SW_BIT_LSB                  1
#define SP7350_TCON_BIT_SW_CHNL_RGB                 0
#define SP7350_TCON_BIT_SW_CHNL_RBG                 1
#define SP7350_TCON_BIT_SW_CHNL_GBR                 2
#define SP7350_TCON_BIT_SW_CHNL_GRB                 3
#define SP7350_TCON_BIT_SW_CHNL_BRG                 4
#define SP7350_TCON_BIT_SW_CHNL_BGR                 5

/* ------------------------------------------------------------------------
 * Register-level test hooks (reimplemented against the DRM register base).
 * Bodies live in sp7350_drm_hw_validation.c.
 */
void sp7350_vpp_bist_info(void);
void sp7350_vpp_decrypt_info(void);
void sp7350_vpp_imgread_resolution_chk(void);
void sp7350_vpp_vscl_resolution_chk(void);
void sp7350_vpp_layer_onoff(int onoff);
void sp7350_vpp_bist_set(int img_vscl_sel, int bist_en, int vpp_bist_type);

void sp7350_osd_bist_set(int osd_layer_sel, int bist_en, int osd_bist_type);
void sp7350_osd_layer_onoff(int osd_layer_sel, int onoff);
void sp7350_osd_bist_info(void);
void sp7350_osd_decrypt_info(void);
void sp7350_osd_resolution_chk(void);
void sp7350_osd_header_show(void);

void sp7350_dmix_decrypt_info(void);
void sp7350_dmix_all_layer_info(void);
void sp7350_dmix_bist_info(void);
void sp7350_dmix_ptg_set(int pattern_sel, int bg_color_yuv);
void sp7350_dmix_layer_init(int layer, int fg_sel, int layer_mode);
void sp7350_dmix_color_adj_onoff(int enable);
int sp7350_dmix_color_adj_luma_cp_set(const u8 *cp_src, const u8 *cp_sdt, u32 cp_size);
int sp7350_dmix_color_adj_luma_slope_set(const u16 *slope, u32 slope_size);
int sp7350_dmix_color_adj_luma_cp_get(u8 *cp_src, u8 *cp_sdt, u32 cp_size);
int sp7350_dmix_color_adj_luma_slope_get(u16 *slope, u32 slope_size);
void sp7350_dmix_color_adj_crma_set(u16 satcos, u16 satsin);
void sp7350_dmix_color_adj_crma_get(u16 *satcos, u16 *satsin);

void sp7350_tgen_decrypt_info(void);
void sp7350_tgen_resolution_chk(void);
void sp7350_tgen_timing_get(void);
void sp7350_tgen_input_adjust(int tgen_input_adj, u32 adj_value);

void sp7350_tcon_decrypt_info(void);
void sp7350_tcon_resolution_chk(void);
void sp7350_tcon_bist_info(void);
void sp7350_tcon_bist_set(int bist_mode, int tcon_bist_pat);
void sp7350_tcon_gen_pix_set(int enable);
void sp7350_tcon_timing_get(void);
void sp7350_tcon_gamma_table_set(u32 updsel_rgb, const u16 *table, u32 tablesize);
void sp7350_tcon_gamma_table_get(u32 updsel_rgb, u16 *table, u32 tablesize);
void sp7350_tcon_gamma_table_enable(int enable);
int sp7350_tcon_rgb_adjust_cp_set(u32 channel_sel, const u8 *cp_src,
				 const u8 *cp_sdt, u32 cp_size);
int sp7350_tcon_rgb_adjust_slope_set(u32 channel_sel, const u16 *slope,
				     u32 slope_size);
int sp7350_tcon_rgb_adjust_cp_get(u32 channel_sel, u8 *cp_src,
				 u8 *cp_sdt, u32 cp_size);
int sp7350_tcon_rgb_adjust_slope_get(u32 channel_sel, u16 *slope,
				     u32 slope_size);
void sp7350_tcon_rgb_adjust_enable(u32 channel_sel);
void sp7350_tcon_enhanced_dither_6bit_set(u32 mode, u32 table_v_shift_en,
					 u32 table_h_shift_en);
void sp7350_tcon_enhanced_dither_8bit_set(void);
void sp7350_tcon_enhanced_dither_set(u32 rgbc_sel, u32 method,
				     u32 temporal_mode_en, u32 dot_mode);
void sp7350_tcon_enhanced_dither_enable(u32 enable);
int sp7350_tcon_bitswap_set(int bit_mode, int channel_mode);
void sp7350_tcon_bitswap_enable(int enable);

void sp7350_mipitx_decrypt_info(void);
void sp7350_mipitx_resolution_chk(void);
void sp7350_mipitx_timing_get(void);
/* Renamed to avoid colliding with the DSI driver's static
 * sp7350_mipitx_{pllclk,txpll}_get(struct sp7350_dsi_host *) helpers.
 */
void sp7350_mipitx_pllclk_dbg(void);
void sp7350_mipitx_txpll_dbg(void);

/*
 * Snow SEED test support.
 * sp7350_dmix_snow_seed_test() - run the seed repeatability / validity test.
 *   test_mode: 0=repeatability, 1=seed validity.
 *   seed1/seed2: SEED values for validity test; ignored for repeatability test.
 *
 * sp7350_crtc_debug_reinit() - re-init DMIX/TGEN/TCON after a block reset.
 *   Called automatically after each RESET in the seed test.
 *
 * sp7350_crtc_debug_fs_hook_set() - register a per-field-start hook that
 *   reads TCON_CHECKSUM and records the per-frame sequence.
 *
 * sp7350_dsi_debug_reset_dmix_tcon_tgen() - assert/deassert the block-level
 *   resets of DMIX (rstc[1]), TCON (rstc[2]) and TGEN (rstc[3]).
 */
void sp7350_dmix_snow_seed_test(u32 seed1, u32 seed2, u32 test_mode);
void sp7350_crtc_debug_reinit(struct drm_crtc *crtc);
void sp7350_crtc_debug_fs_hook_set(void (*hook)(struct drm_crtc *crtc));
void sp7350_dsi_debug_reset_dmix_tcon_tgen(int assert);

#endif /* CONFIG_DRM_SP7350_DISP_DEBUG */

#endif /* __SP7350_DRM_DEBUGFS_H__ */
