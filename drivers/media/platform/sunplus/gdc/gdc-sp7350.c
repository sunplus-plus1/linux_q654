// SPDX-License-Identifier: GPL-2.0

#include "gdc.h"
#define GDC_ID_ADDR				(0x00)
#define GDC_START_FLAG_MASK		(0x01)
#define GDC_STOP_FLAG_MASK		(0x02)
#define GDC_CONFIG_ADDR			(0x10)
#define GDC_CONFIG_SIZE			(0x14)
#define GDC_DATA_IN_WIDTH		(0x20)
#define GDC_DATA_IN_HEIGHT		(0x24)
#define GDC_DATA_1IN_ADDR		(0x28)
#define GDC_DATA_1IN_LINE_OFFSET	(0x2C)
#define GDC_DATA_2IN_ADDR		(0x30)
#define GDC_DATA_2IN_LINE_OFFSET	(0x34)
#define GDC_DATA_3IN_ADDR		(0x38)
#define GDC_DATA_3IN_LINE_OFFSET	(0x3C)
#define GDC_DATA_OUT_WIDTH		(0x40)
#define GDC_DATA_OUT_HEIGHT		(0x44)
#define GDC_DATA_1OUT_ADDR		(0x48)
#define GDC_DATA_1OUT_LINE_OFFSET	(0x4C)
#define GDC_DATA_2OUT_ADDR		(0x50)
#define GDC_DATA_2OUT_LINE_OFFSET	(0x54)
#define GDC_DATA_3OUT_ADDR		(0x58)
#define GDC_DATA_3OUT_LINE_OFFSET	(0x5C)
#define GDC_STATUS_ADDR			(0x60)
#define GDC_START_FLAG_ADDR		(0x64)
#define GDC_STOP_FLAG_ADDR		(0x64)
#define GDC_CAPABILITY_ADDR		(0x68)

#define gdc_write32(base, reg, val)		writel((val), (base) + (reg))
#define gdc_write32_mask(base, reg, val, mask)				\
	writel((readl((base) + (reg)) & ~(mask)) | ((val) & (mask)),	\
	       (base) + (reg))

void gdc_start(struct gdc_setting *setting)
{
	gdc_write32_mask(setting->base_addr, GDC_START_FLAG_ADDR, 0x0,
			 GDC_START_FLAG_MASK);
	gdc_write32_mask(setting->base_addr, GDC_START_FLAG_ADDR, 0x1,
			 GDC_START_FLAG_MASK);
}

void gdc_stop(struct gdc_setting *setting)
{
	gdc_write32_mask(setting->base_addr, GDC_STOP_FLAG_ADDR, 0x2,
			 GDC_STOP_FLAG_MASK);
	gdc_write32_mask(setting->base_addr, GDC_STOP_FLAG_ADDR, 0x0,
			 GDC_STOP_FLAG_MASK);
}

static void gdc_write_config(struct gdc_setting *setting)
{
	gdc_write32(setting->base_addr, GDC_CONFIG_ADDR,
		    setting->config_phy_addr);
	gdc_write32(setting->base_addr, GDC_CONFIG_SIZE,
		    setting->config_size);
}

static void gdc_write_datain(struct gdc_setting *setting)
{
	int i;
	u32 offset = 0x08;
	struct gdc_mplanes *mplanes = &setting->input.mplanes[0];

	gdc_write32_mask(setting->base_addr, GDC_DATA_IN_WIDTH,
			 setting->input.width, 0xFFFF);
	gdc_write32_mask(setting->base_addr, GDC_DATA_IN_HEIGHT,
			 setting->input.height, 0xFFFF);

	for (i = 0; i < setting->input.num_planes; i++) {
		gdc_write32(setting->base_addr,
			    GDC_DATA_1IN_ADDR + i * offset,
			    (mplanes + i)->phy_addr);
		gdc_write32(setting->base_addr,
			    GDC_DATA_1IN_LINE_OFFSET + i * offset,
			    (mplanes + i)->lineoffset);
	}
}

static void gdc_write_dataout(struct gdc_setting *setting)
{
	int i;
	u32 offset = 0x08;
	struct gdc_mplanes *mplanes = &setting->output.mplanes[0];

	gdc_write32_mask(setting->base_addr, GDC_DATA_OUT_WIDTH,
			 setting->output.width, 0xFFFF);
	gdc_write32_mask(setting->base_addr, GDC_DATA_OUT_HEIGHT,
			 setting->output.height, 0xFFFF);

	for (i = 0; i < setting->output.num_planes; i++) {
		gdc_write32(setting->base_addr,
			    GDC_DATA_1OUT_ADDR + i * offset,
			    (mplanes + i)->phy_addr);
		gdc_write32(setting->base_addr,
			    GDC_DATA_1OUT_LINE_OFFSET + i * offset,
			    (mplanes + i)->lineoffset);
	}
}

void gdc_process_frame(struct gdc_setting *setting)
{
	gdc_write_config(setting);
	gdc_write_datain(setting);
	gdc_write_dataout(setting);
}
