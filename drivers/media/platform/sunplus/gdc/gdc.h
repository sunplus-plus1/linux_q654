/* SPDX-License-Identifier: GPL-2.0 */

#ifndef _GDC_H
#define _GDC_H

#include <linux/clk.h>
#include <linux/completion.h>
#include <linux/device.h>
#include <linux/debugfs.h>
#include <linux/dma-mapping.h>
#include <linux/reset.h>
#include <linux/types.h>
#include <linux/workqueue.h>
#include <media/v4l2-device.h>
#include <media/v4l2-fh.h>
#include <media/v4l2-ioctl.h>
#include <media/v4l2-mem2mem.h>
#include <linux/regulator/consumer.h>

#define GDC_DRIVER_NAME "gdc"
#define GDC_DEV_NAME "gdc"
#define GDC_BUS_NAME "gdc"

enum { GDC_FMT_OUTPUT, GDC_FMT_CAPTURE, GDC_FMT_MAX };

/**
 * struct gdc_clk - GDC clock management structure
 * @func_enable: clock function enable flag
 * @is_gating: clock gating state
 * @pf: callback function for clock gating control
 */
struct gdc_clk {
	bool func_enable;
	bool is_gating;
	void (*pf)(void *data, bool is_gating);
};

/**
 * struct gdc_debugfs - GDC debugfs structure
 * @gdc_clk: clock debugfs data
 */
struct gdc_debugfs {
	struct gdc_clk gdc_clk;
};

/**
 * struct gdc_device - GDC device structure
 * @dev: pointer to device structure
 * @v4l2_dev: V4L2 device
 * @vdev: video device
 * @m2m_dev: mem-to-mem device
 * @base_addr: mapped register address
 * @workqueue: workqueue for processing frames
 * @dbg_dir: debugfs directory
 * @current_ctx: current context (RCU protected)
 * @gdc_clk: GDC core clock
 * @top_clk: top-level clock
 * @axi_clk: AXI bus clock
 * @dbgfs: debugfs data
 * @irq: interrupt number
 * @rst: GDC reset control
 * @top_rst: top-level reset control
 * @axi_rst: AXI bus reset control
 * @supply: power regulator
 * @iso: iso regulator
 * @node_number: device node number
 */
struct gdc_device {
	struct device *dev;
	struct v4l2_device v4l2_dev;
	struct video_device vdev;
	struct v4l2_m2m_dev *m2m_dev;
	void __iomem *base_addr;
	struct workqueue_struct *workqueue;
	struct dentry *dbg_dir;
	struct gdc_ctx __rcu *current_ctx;
	struct clk *gdc_clk;
	struct clk *top_clk;
	struct clk *axi_clk;
	struct gdc_debugfs dbgfs;
	u32 irq;
	struct reset_control *rst;
	struct reset_control *top_rst;
	struct reset_control *axi_rst;
	struct regulator *supply;
	struct regulator *iso;
	int node_number;
};

/**
 * struct gdc_mplanes - GDC multi-planar buffer information
 * @phy_addr: physical address of the plane
 * @lineoffset: line offset in bytes
 */
struct gdc_mplanes {
	dma_addr_t phy_addr;
	u32 lineoffset;
};

/**
 * struct gdc_frame - GDC frame information
 * @width: frame width in pixels
 * @height: frame height in pixels
 * @num_planes: number of planes
 * @mplanes: plane information array
 */
struct gdc_frame {
	u32 width;
	u32 height;
	u32 num_planes;
	struct gdc_mplanes mplanes[3];
};

/**
 * struct gdc_setting - GDC hardware settings
 * @base_addr: mapped register address
 * @input: input frame information
 * @output: output frame information
 * @config_phy_addr: physical address of config buffer
 * @config_size: size of config buffer
 */
struct gdc_setting {
	void __iomem *base_addr;
	struct gdc_frame input;
	struct gdc_frame output;
	dma_addr_t config_phy_addr;
	u32 config_size;
};

/**
 * struct gdc_ctx - GDC context structure
 * @fh: V4L2 file handle
 * @gdc_dev: pointer to GDC device
 * @fmt: format information for output/capture
 * @work: work structure for frame processing
 * @m2m_dev: mem-to-mem device
 * @m2m_ctx: mem-to-mem context
 * @gdc_completion: completion for interrupt handling
 * @gdc_settings: hardware settings
 */
struct gdc_ctx {
	struct v4l2_fh fh;
	struct gdc_device *gdc_dev;
	struct v4l2_format fmt[GDC_FMT_MAX];
	struct work_struct work;
	struct v4l2_m2m_dev *m2m_dev;
	struct v4l2_m2m_ctx *m2m_ctx;
	struct completion gdc_completion;
	struct gdc_setting gdc_settings;
};

/**
 * gdc_process_frame() - Write frame configuration to hardware
 * @setting: GDC settings structure
 */
void gdc_process_frame(struct gdc_setting *setting);

/**
 * gdc_start() - Start GDC frame processing
 * @setting: GDC settings structure
 */
void gdc_start(struct gdc_setting *setting);

/**
 * gdc_stop() - Stop GDC frame processing
 * @setting: GDC settings structure
 */
void gdc_stop(struct gdc_setting *setting);

#endif /* _GDC_H */
