// SPDX-License-Identifier: GPL-2.0

#include <linux/clk.h>
#include <linux/device.h>
#include <linux/interrupt.h>
#include <linux/module.h>
#include <linux/platform_device.h>
#include <linux/reset.h>
#include <linux/debugfs.h>
#include <linux/irq.h>
#include <media/v4l2-device.h>
#include <media/v4l2-ioctl.h>
#include <media/v4l2-mem2mem.h>
#include <media/videobuf2-dma-contig.h>

#ifdef CONFIG_PM
#include <linux/pm_runtime.h>
#endif
#include "gdc.h"

#define to_gdc_ctx(fh) container_of(fh, struct gdc_ctx, fh)

static int gdc_dbgfs_clk_gating_set(void *data, uint64_t val)
{
	struct gdc_debugfs *dbgfs = (struct gdc_debugfs *)data;
	struct gdc_device *gdc_dev =
		container_of(dbgfs, struct gdc_device, dbgfs);

	dbgfs->gdc_clk.is_gating = (val) ? true : false;
	dbgfs->gdc_clk.pf(gdc_dev, dbgfs->gdc_clk.is_gating);

	return 0;
}

static int gdc_dbgfs_clk_gating_get(void *data, uint64_t *val)
{
	struct gdc_debugfs *dbgfs = (struct gdc_debugfs *)data;

	*val = (uint64_t)dbgfs->gdc_clk.is_gating;

	return 0;
}

static int gdc_dbgfs_clk_fun_enable_set(void *data, uint64_t val)
{
	struct gdc_debugfs *dbgfs = (struct gdc_debugfs *)data;

	dbgfs->gdc_clk.func_enable = (val) ? true : false;
	return 0;
}

static int gdc_dbgfs_clk_fun_enable_get(void *data, uint64_t *val)
{
	struct gdc_debugfs *dbgfs = (struct gdc_debugfs *)data;

	*val = (uint64_t)dbgfs->gdc_clk.func_enable;
	return 0;
}

DEFINE_SIMPLE_ATTRIBUTE(clkgating_fops, gdc_dbgfs_clk_gating_get,
			gdc_dbgfs_clk_gating_set, "%llu\n");
DEFINE_SIMPLE_ATTRIBUTE(clk_fun_enable_fops, gdc_dbgfs_clk_fun_enable_get,
			gdc_dbgfs_clk_fun_enable_set, "%llu\n");

static void gdc_debugfs_init(struct gdc_device *gdc_dev)
{
	gdc_dev->dbg_dir = debugfs_create_dir("gdc", NULL);
	debugfs_create_file("clk_gating", 0600, gdc_dev->dbg_dir,
			    &gdc_dev->dbgfs, &clkgating_fops);
	debugfs_create_file("clk_func_en", 0600, gdc_dev->dbg_dir,
			    &gdc_dev->dbgfs, &clk_fun_enable_fops);
}

static void gdc_debugfs_remove(struct gdc_device *gdc_dev)
{
	debugfs_remove_recursive(gdc_dev->dbg_dir);
}

static int gdc_hw_enable(struct gdc_device *gdc_dev)
{
#if defined(CONFIG_PM)
	int ret;

	if (gdc_dev->supply) {
		ret = regulator_enable(gdc_dev->supply);
		if (ret) {
			dev_err(gdc_dev->dev, "gdc enable regulator error\n");
			return ret;
		}
	}

	if (gdc_dev->iso) {
		ret = regulator_enable(gdc_dev->iso);
		if (ret) {
			dev_err(gdc_dev->dev, "gdc remove iso error\n");
			goto err_supply;
		}
	}

	if (gdc_dev->top_clk) {
		ret = clk_prepare_enable(gdc_dev->top_clk);
		if (ret) {
			dev_err(gdc_dev->dev, "top_clk prepare failed!\n");
			goto err_supply;
		}
	}

	/* enable then immediately gate gdc clock for runtime gating */
	if (gdc_dev->gdc_clk) {
		ret = clk_prepare_enable(gdc_dev->gdc_clk);
		if (ret) {
			dev_err(gdc_dev->dev, "gdc_clk prepare failed!\n");
			goto err_top_clk;
		}
		clk_disable(gdc_dev->gdc_clk);
	}

	if (gdc_dev->axi_clk) {
		ret = clk_prepare_enable(gdc_dev->axi_clk);
		if (ret) {
			dev_err(gdc_dev->dev, "axi_clk prepare failed!\n");
			goto err_gdc_clk;
		}
	}

	/* deassert top reset first */
	if (gdc_dev->top_rst) {
		ret = reset_control_deassert(gdc_dev->top_rst);
		if (ret) {
			dev_err(gdc_dev->dev, "Cannot deassert top_rst: %d\n", ret);
			goto err_axi_clk;
		}
	}

	if (gdc_dev->rst) {
		ret = reset_control_deassert(gdc_dev->rst);
		if (ret) {
			dev_err(gdc_dev->dev, "Cannot deassert rst: %d\n", ret);
			goto err_top_rst;
		}
	}

	if (gdc_dev->axi_rst) {
		ret = reset_control_deassert(gdc_dev->axi_rst);
		if (ret) {
			dev_err(gdc_dev->dev, "Cannot deassert axi_rst: %d\n", ret);
			goto err_rst;
		}
	}

	return 0;

err_rst:
	if (gdc_dev->rst)
		reset_control_assert(gdc_dev->rst);
err_top_rst:
	if (gdc_dev->top_rst)
		reset_control_assert(gdc_dev->top_rst);
err_axi_clk:
	if (gdc_dev->axi_clk)
		clk_disable_unprepare(gdc_dev->axi_clk);
err_gdc_clk:
	if (gdc_dev->gdc_clk)
		clk_disable_unprepare(gdc_dev->gdc_clk);
err_top_clk:
	if (gdc_dev->top_clk)
		clk_disable_unprepare(gdc_dev->top_clk);
err_supply:
	if (gdc_dev->supply)
		regulator_disable(gdc_dev->supply);
	return ret;
#else
	return 0;
#endif
}

static void gdc_process_done(struct gdc_ctx *ctx,
			     enum vb2_buffer_state state)
{
	struct v4l2_m2m_dev *m2m_dev = ctx->m2m_dev;

	v4l2_m2m_buf_done_and_job_finish(m2m_dev, ctx->m2m_ctx, state);
}

static void gdc_hw_disable(struct gdc_device *gdc_dev)
{
#if defined(CONFIG_PM)
	if (gdc_dev->axi_clk)
		clk_disable_unprepare(gdc_dev->axi_clk);

	if (gdc_dev->gdc_clk)
		clk_disable_unprepare(gdc_dev->gdc_clk);

	if (gdc_dev->top_clk)
		clk_disable_unprepare(gdc_dev->top_clk);

	if (gdc_dev->axi_rst)
		reset_control_assert(gdc_dev->axi_rst);

	if (gdc_dev->rst)
		reset_control_assert(gdc_dev->rst);

	if (gdc_dev->top_rst)
		reset_control_assert(gdc_dev->top_rst);

	if (gdc_dev->iso)
		regulator_disable(gdc_dev->iso);

	if (gdc_dev->supply)
		regulator_disable(gdc_dev->supply);
#endif
}

static void gdc_clk_gating(void *data, bool is_gating)
{
	struct gdc_device *gdc_dev = data;
	struct clk *gdc_clk = gdc_dev->gdc_clk;
	struct gdc_debugfs *dbgfs = &gdc_dev->dbgfs;

	if (gdc_clk) {
		if (!dbgfs->gdc_clk.func_enable)
			return;

		if (is_gating)
			clk_disable(gdc_clk);
		else
			clk_enable(gdc_clk);
	}
}

static irqreturn_t gdc_isr_handler(int irq, void *dev_id)
{
	struct gdc_device *gdc_dev = dev_id;
	struct gdc_ctx *ctx;

	rcu_read_lock();
	ctx = rcu_dereference(gdc_dev->current_ctx);
	if (ctx)
		complete(&ctx->gdc_completion);
	rcu_read_unlock();

	return IRQ_HANDLED;
}

static int gdc_parse_devicetree(struct platform_device *pdev,
				struct gdc_device *gdc_dev)
{
	struct resource *res;
	int ret;

	res = platform_get_resource(pdev, IORESOURCE_MEM, 0);
	gdc_dev->base_addr = devm_ioremap_resource(&pdev->dev, res);
	if (IS_ERR(gdc_dev->base_addr)) {
		dev_err(&pdev->dev, "gdc base failed!\n");
		return PTR_ERR(gdc_dev->base_addr);
	}

	gdc_dev->irq = platform_get_irq(pdev, 0);
	if (gdc_dev->irq < 0) {
		dev_err(&pdev->dev, "get irq failed!\n");
		return gdc_dev->irq;
	}

	ret = devm_request_irq(gdc_dev->dev, gdc_dev->irq,
			       gdc_isr_handler, IRQF_TRIGGER_RISING,
			       dev_name(gdc_dev->dev), gdc_dev);
	if (ret < 0) {
		dev_err(&pdev->dev, "request irq failed!\n");
		return ret;
	}

#if defined(CONFIG_PM)
	gdc_dev->supply = devm_regulator_get(&pdev->dev, "power");
	if (IS_ERR(gdc_dev->supply)) {
		dev_err(&pdev->dev, "Failed to get power regulator\n");
		gdc_dev->supply = NULL;
	}

	gdc_dev->iso = devm_regulator_get(&pdev->dev, "iso");
	if (IS_ERR(gdc_dev->iso)) {
		dev_err(&pdev->dev, "Failed to get iso regulator\n");
		gdc_dev->iso = NULL;
	}

	gdc_dev->top_rst = devm_reset_control_get_shared(&pdev->dev, "top");
	if (IS_ERR(gdc_dev->top_rst)) {
		dev_err(&pdev->dev, "Failed to get top reset controller\n");
		gdc_dev->top_rst = NULL;
	}

	gdc_dev->rst = devm_reset_control_get_shared(&pdev->dev, "gdc");
	if (IS_ERR(gdc_dev->rst)) {
		dev_err(&pdev->dev, "Failed to get reset controller\n");
		gdc_dev->rst = NULL;
	}

	gdc_dev->axi_rst = devm_reset_control_get_shared(&pdev->dev, "axi");
	if (IS_ERR(gdc_dev->axi_rst)) {
		dev_err(&pdev->dev, "Failed to get axi reset controller\n");
		gdc_dev->axi_rst = NULL;
	}
#endif

	gdc_dev->top_clk = devm_clk_get(gdc_dev->dev, "top");
	if (IS_ERR(gdc_dev->top_clk)) {
		dev_warn(gdc_dev->dev, "Failed to get top_clk!\n");
		gdc_dev->top_clk = NULL;
	}

	gdc_dev->gdc_clk = devm_clk_get(gdc_dev->dev, "gdc");
	if (IS_ERR(gdc_dev->gdc_clk)) {
		dev_warn(gdc_dev->dev, "Failed to get gdc_clk!\n");
		gdc_dev->gdc_clk = NULL;
	}

	gdc_dev->axi_clk = devm_clk_get(gdc_dev->dev, "axi");
	if (IS_ERR(gdc_dev->axi_clk)) {
		dev_warn(gdc_dev->dev, "Failed to get axi_clk!\n");
		gdc_dev->axi_clk = NULL;
	}

	if (of_property_read_u32(pdev->dev.of_node, "sunplus,node-number",
				 &gdc_dev->node_number) < 0)
		gdc_dev->node_number = -1;

	return 0;
}

static void gdc_get_frame_info(struct gdc_ctx *ctx)
{
	struct vb2_v4l2_buffer *src_buf, *dst_buf;
	struct vb2_buffer *vb2_buf;
	struct v4l2_format *format;
	int i;

	src_buf = v4l2_m2m_next_src_buf(ctx->m2m_ctx);
	vb2_buf = &src_buf->vb2_buf;
	format = &ctx->fmt[GDC_FMT_OUTPUT];

	ctx->gdc_settings.base_addr = ctx->gdc_dev->base_addr;
	ctx->gdc_settings.input.width = format->fmt.pix_mp.width;
	ctx->gdc_settings.input.height = format->fmt.pix_mp.height;
	ctx->gdc_settings.input.num_planes =
		format->fmt.pix_mp.num_planes - 1; /* exclude gdc config plane */
	for (i = 0; i < ctx->gdc_settings.input.num_planes; i++) {
		ctx->gdc_settings.input.mplanes[i].phy_addr =
			vb2_dma_contig_plane_dma_addr(vb2_buf, i);
		ctx->gdc_settings.input.mplanes[i].lineoffset =
			format->fmt.pix_mp.plane_fmt[i].bytesperline;
	}

	/* gdc config is located in the last input plane */
	ctx->gdc_settings.config_size = vb2_buf->planes[i].bytesused;
	ctx->gdc_settings.config_phy_addr =
		vb2_dma_contig_plane_dma_addr(vb2_buf, i);

	dst_buf = v4l2_m2m_next_dst_buf(ctx->m2m_ctx);
	vb2_buf = &dst_buf->vb2_buf;
	format = &ctx->fmt[GDC_FMT_CAPTURE];

	ctx->gdc_settings.output.width = format->fmt.pix_mp.width;
	ctx->gdc_settings.output.height = format->fmt.pix_mp.height;
	ctx->gdc_settings.output.num_planes = format->fmt.pix_mp.num_planes;
	for (i = 0; i < ctx->gdc_settings.output.num_planes; i++) {
		ctx->gdc_settings.output.mplanes[i].phy_addr =
			vb2_dma_contig_plane_dma_addr(vb2_buf, i);
		ctx->gdc_settings.output.mplanes[i].lineoffset =
			format->fmt.pix_mp.plane_fmt[i].bytesperline;
	}

	if (format->fmt.pix_mp.pixelformat == V4L2_PIX_FMT_NV12) {
		u64 offset = (u64)ctx->gdc_settings.input.width *
			     (u64)ctx->gdc_settings.input.height;
		ctx->gdc_settings.input.mplanes[1].phy_addr =
			ctx->gdc_settings.input.mplanes[0].phy_addr + offset;
		ctx->gdc_settings.input.mplanes[1].lineoffset =
			ctx->gdc_settings.input.mplanes[0].lineoffset;
		ctx->gdc_settings.input.num_planes++;

		offset = (u64)ctx->gdc_settings.output.width *
			 (u64)ctx->gdc_settings.output.height;
		ctx->gdc_settings.output.mplanes[1].phy_addr =
			ctx->gdc_settings.output.mplanes[0].phy_addr + offset;
		ctx->gdc_settings.output.mplanes[1].lineoffset =
			ctx->gdc_settings.output.mplanes[0].lineoffset;
		ctx->gdc_settings.output.num_planes++;
	}
}

static void gdc_process(struct work_struct *work)
{
	struct gdc_ctx *ctx =
		container_of(work, struct gdc_ctx, work);
	struct gdc_device *gdc_dev = ctx->gdc_dev;
	unsigned long timeout;
	enum vb2_buffer_state state;

	gdc_get_frame_info(ctx);

	reinit_completion(&ctx->gdc_completion);

	/* let ISR access the current context */
	rcu_assign_pointer(gdc_dev->current_ctx, ctx);

	gdc_clk_gating(gdc_dev, false);
	gdc_process_frame(&ctx->gdc_settings);
	gdc_start(&ctx->gdc_settings);

	timeout = wait_for_completion_timeout(&ctx->gdc_completion,
					      msecs_to_jiffies(100));
	if (timeout == 0) {
		state = VB2_BUF_STATE_ERROR;
		gdc_stop(&ctx->gdc_settings);
	} else {
		state = VB2_BUF_STATE_DONE;
		gdc_stop(&ctx->gdc_settings);
	}

	rcu_assign_pointer(gdc_dev->current_ctx, NULL);
	gdc_process_done(ctx, state);
	gdc_clk_gating(gdc_dev, true);
}

static int gdc_queue_setup(struct vb2_queue *queue,
			   unsigned int *num_buffers,
			   unsigned int *num_planes,
			   unsigned int sizes[],
			   struct device *alloc_devs[])
{
	struct gdc_ctx *ctx = vb2_get_drv_priv(queue);
	struct v4l2_format *fmt;
	int idx;

	if (queue->type == V4L2_BUF_TYPE_VIDEO_OUTPUT_MPLANE)
		fmt = &ctx->fmt[GDC_FMT_OUTPUT];
	else
		fmt = &ctx->fmt[GDC_FMT_CAPTURE];

	*num_planes = fmt->fmt.pix_mp.num_planes;
	for (idx = 0; idx < *num_planes; idx++)
		sizes[idx] = fmt->fmt.pix_mp.plane_fmt[idx].sizeimage;

	return 0;
}

static void gdc_buf_queue(struct vb2_buffer *buf)
{
	struct gdc_ctx *ctx = vb2_get_drv_priv(buf->vb2_queue);
	struct vb2_v4l2_buffer *vbuf = to_vb2_v4l2_buffer(buf);

	v4l2_m2m_buf_queue(ctx->m2m_ctx, vbuf);
}

static const struct vb2_ops gdc_queue_ops = {
	.queue_setup = gdc_queue_setup,
	.buf_queue = gdc_buf_queue,
};

static int gdc_querycap(struct file *file, void *priv,
			struct v4l2_capability *cap)
{
	strscpy(cap->driver, GDC_DRIVER_NAME, sizeof(cap->driver));
	strscpy(cap->card, GDC_DEV_NAME, sizeof(cap->card));
	strscpy(cap->bus_info, GDC_BUS_NAME, sizeof(cap->bus_info));
	return 0;
}

static int gdc_g_fmt_cap_mplane(struct file *file, void *fh,
				struct v4l2_format *format)
{
	struct gdc_ctx *ctx = to_gdc_ctx(fh);
	int idx = 0;

	format->type = ctx->fmt[GDC_FMT_CAPTURE].type;
	format->fmt.pix_mp.width = ctx->fmt[GDC_FMT_CAPTURE].fmt.pix_mp.width;
	format->fmt.pix_mp.height = ctx->fmt[GDC_FMT_CAPTURE].fmt.pix_mp.height;
	format->fmt.pix_mp.num_planes =
		ctx->fmt[GDC_FMT_CAPTURE].fmt.pix_mp.num_planes;
	format->fmt.pix_mp.pixelformat =
		ctx->fmt[GDC_FMT_CAPTURE].fmt.pix_mp.pixelformat;

	for (idx = 0; idx < format->fmt.pix_mp.num_planes; idx++) {
		format->fmt.pix_mp.plane_fmt[idx].sizeimage =
			ctx->fmt[GDC_FMT_CAPTURE].fmt.pix_mp.plane_fmt[idx].sizeimage;
		format->fmt.pix_mp.plane_fmt[idx].bytesperline =
			ctx->fmt[GDC_FMT_CAPTURE]
				.fmt.pix_mp.plane_fmt[idx]
				.bytesperline;
	}
	return 0;
}

static int gdc_g_fmt_out_mplane(struct file *file, void *fh,
				struct v4l2_format *format)
{
	struct gdc_ctx *ctx = to_gdc_ctx(fh);
	int idx = 0;

	format->type = ctx->fmt[GDC_FMT_OUTPUT].type;
	format->fmt.pix_mp.width = ctx->fmt[GDC_FMT_OUTPUT].fmt.pix_mp.width;
	format->fmt.pix_mp.height = ctx->fmt[GDC_FMT_OUTPUT].fmt.pix_mp.height;
	format->fmt.pix_mp.num_planes =
		ctx->fmt[GDC_FMT_OUTPUT].fmt.pix_mp.num_planes;
	format->fmt.pix_mp.pixelformat =
		ctx->fmt[GDC_FMT_OUTPUT].fmt.pix_mp.pixelformat;

	for (idx = 0; idx < format->fmt.pix_mp.num_planes; idx++) {
		format->fmt.pix_mp.plane_fmt[idx].sizeimage =
			ctx->fmt[GDC_FMT_OUTPUT].fmt.pix_mp.plane_fmt[idx].sizeimage;
		format->fmt.pix_mp.plane_fmt[idx].bytesperline =
			ctx->fmt[GDC_FMT_OUTPUT]
				.fmt.pix_mp.plane_fmt[idx]
				.bytesperline;
	}
	return 0;
}

static int gdc_s_fmt_cap_mplane(struct file *file, void *fh,
				struct v4l2_format *format)
{
	struct gdc_ctx *ctx = to_gdc_ctx(fh);
	int idx = 0;
	struct v4l2_pix_format_mplane *mplane = NULL;

	if (!format) {
		dev_err(ctx->gdc_dev->dev, "null pointer!\n");
		return -EINVAL;
	}

	if (format->type != V4L2_BUF_TYPE_VIDEO_CAPTURE_MPLANE) {
		dev_err(ctx->gdc_dev->dev, "wrong format type!\n");
		return -EINVAL;
	}

	mplane = &format->fmt.pix_mp;
	if (mplane->num_planes < 1 || mplane->num_planes > 3) {
		dev_err(ctx->gdc_dev->dev, "wrong format mplane num!\n");
		return -EINVAL;
	}

	for (idx = 0; idx < mplane->num_planes; idx++) {
		if (mplane->plane_fmt[idx].sizeimage < 0 ||
		    mplane->plane_fmt[idx].bytesperline < 0) {
			dev_err(ctx->gdc_dev->dev, "wrong mplane(%d) size!\n", idx);
			return -EINVAL;
		}
	}

	ctx->fmt[GDC_FMT_CAPTURE].type = format->type;
	ctx->fmt[GDC_FMT_CAPTURE].fmt.pix_mp.width = mplane->width;
	ctx->fmt[GDC_FMT_CAPTURE].fmt.pix_mp.height = mplane->height;
	ctx->fmt[GDC_FMT_CAPTURE].fmt.pix_mp.num_planes = mplane->num_planes;
	ctx->fmt[GDC_FMT_CAPTURE].fmt.pix_mp.pixelformat = mplane->pixelformat;

	for (idx = 0; idx < ctx->fmt[GDC_FMT_CAPTURE].fmt.pix_mp.num_planes; idx++) {
		ctx->fmt[GDC_FMT_CAPTURE].fmt.pix_mp.plane_fmt[idx].sizeimage =
			mplane->plane_fmt[idx].sizeimage;
		ctx->fmt[GDC_FMT_CAPTURE].fmt.pix_mp.plane_fmt[idx].bytesperline =
			mplane->plane_fmt[idx].bytesperline;
	}

	return 0;
}

static int gdc_s_fmt_out_mplane(struct file *file, void *fh,
				struct v4l2_format *format)
{
	struct gdc_ctx *ctx = to_gdc_ctx(fh);
	int idx = 0;
	struct v4l2_pix_format_mplane *mplane = NULL;

	if (!format) {
		dev_err(ctx->gdc_dev->dev, "null pointer!\n");
		return -EINVAL;
	}

	if (format->type != V4L2_BUF_TYPE_VIDEO_OUTPUT_MPLANE) {
		dev_err(ctx->gdc_dev->dev, "wrong format type!\n");
		return -EINVAL;
	}

	mplane = &format->fmt.pix_mp;
	if (mplane->num_planes < 1 || mplane->num_planes > 4) {
		dev_err(ctx->gdc_dev->dev, "wrong format mplane num!\n");
		return -EINVAL;
	}

	for (idx = 0; idx < mplane->num_planes; idx++) {
		if (mplane->plane_fmt[idx].sizeimage < 0 ||
		    mplane->plane_fmt[idx].bytesperline < 0) {
			dev_err(ctx->gdc_dev->dev, "wrong mplane(%d) size!\n", idx);
			return -EINVAL;
		}
	}

	ctx->fmt[GDC_FMT_OUTPUT].type = format->type;
	ctx->fmt[GDC_FMT_OUTPUT].fmt.pix_mp.width = mplane->width;
	ctx->fmt[GDC_FMT_OUTPUT].fmt.pix_mp.height = mplane->height;
	ctx->fmt[GDC_FMT_OUTPUT].fmt.pix_mp.num_planes = mplane->num_planes;
	ctx->fmt[GDC_FMT_OUTPUT].fmt.pix_mp.pixelformat = mplane->pixelformat;

	for (idx = 0; idx < ctx->fmt[GDC_FMT_OUTPUT].fmt.pix_mp.num_planes; idx++) {
		ctx->fmt[GDC_FMT_OUTPUT].fmt.pix_mp.plane_fmt[idx].sizeimage =
			mplane->plane_fmt[idx].sizeimage;
		ctx->fmt[GDC_FMT_OUTPUT].fmt.pix_mp.plane_fmt[idx].bytesperline =
			mplane->plane_fmt[idx].bytesperline;
	}

	return 0;
}

static int gdc_reqbufs(struct file *file, void *fh,
		       struct v4l2_requestbuffers *rb)
{
	struct gdc_ctx *ctx = to_gdc_ctx(fh);

	return v4l2_m2m_reqbufs(file, ctx->m2m_ctx, rb);
}

static int gdc_querybuf(struct file *file, void *fh,
			struct v4l2_buffer *buf)
{
	struct gdc_ctx *ctx = to_gdc_ctx(fh);

	return v4l2_m2m_querybuf(file, ctx->m2m_ctx, buf);
}

static int gdc_qbuf(struct file *file, void *fh,
		    struct v4l2_buffer *buf)
{
	struct gdc_ctx *ctx = to_gdc_ctx(fh);

	return v4l2_m2m_qbuf(file, ctx->m2m_ctx, buf);
}

static int gdc_dqbuf(struct file *file, void *fh,
		     struct v4l2_buffer *buf)
{
	struct gdc_ctx *ctx = to_gdc_ctx(fh);

	return v4l2_m2m_dqbuf(file, ctx->m2m_ctx, buf);
}

static int gdc_streamon(struct file *file, void *fh,
			enum v4l2_buf_type type)
{
	struct gdc_ctx *ctx = to_gdc_ctx(fh);

	v4l2_m2m_resume(ctx->m2m_dev);
	return v4l2_m2m_streamon(file, ctx->m2m_ctx, type);
}

static int gdc_streamoff(struct file *file, void *fh,
			 enum v4l2_buf_type type)
{
	struct gdc_ctx *ctx = to_gdc_ctx(fh);
	struct v4l2_m2m_dev *m2m_dev = ctx->m2m_dev;
	struct v4l2_m2m_ctx *m2m_ctx = ctx->m2m_ctx;
	struct vb2_v4l2_buffer *vbuf;

	v4l2_m2m_suspend(m2m_dev);
	cancel_work_sync(&ctx->work);

	/* drain pending buffers back to vb2 in error state */
	for (;;) {
		if (V4L2_TYPE_IS_OUTPUT(type))
			vbuf = v4l2_m2m_src_buf_remove(m2m_ctx);
		else
			vbuf = v4l2_m2m_dst_buf_remove(m2m_ctx);

		if (!vbuf)
			break;
		v4l2_m2m_buf_done(vbuf, VB2_BUF_STATE_ERROR);
		v4l2_m2m_job_finish(m2m_dev, m2m_ctx);
	}

	return v4l2_m2m_streamoff(file, m2m_ctx, type);
}

static const struct v4l2_ioctl_ops gdc_ioctl_ops = {
	.vidioc_querycap = gdc_querycap,

	.vidioc_g_fmt_vid_cap_mplane = gdc_g_fmt_cap_mplane,
	.vidioc_g_fmt_vid_out_mplane = gdc_g_fmt_out_mplane,
	.vidioc_s_fmt_vid_cap_mplane = gdc_s_fmt_cap_mplane,
	.vidioc_s_fmt_vid_out_mplane = gdc_s_fmt_out_mplane,

	.vidioc_reqbufs = gdc_reqbufs,
	.vidioc_querybuf = gdc_querybuf,

	.vidioc_qbuf = gdc_qbuf,
	.vidioc_dqbuf = gdc_dqbuf,
	.vidioc_streamon = gdc_streamon,
	.vidioc_streamoff = gdc_streamoff,
};

static int queue_init(void *priv, struct vb2_queue *src_vq,
		      struct vb2_queue *dst_vq)
{
	struct gdc_ctx *ctx = priv;
	struct gdc_device *gdc_dev = ctx->gdc_dev;
	int ret;

	src_vq->type = V4L2_BUF_TYPE_VIDEO_OUTPUT_MPLANE;
	src_vq->io_modes = VB2_MMAP | VB2_DMABUF;
	src_vq->drv_priv = ctx;
	src_vq->ops = &gdc_queue_ops;
	src_vq->mem_ops = &vb2_dma_contig_memops;
	src_vq->timestamp_flags = V4L2_BUF_FLAG_TIMESTAMP_COPY;
	src_vq->dev = gdc_dev->v4l2_dev.dev;
	ret = vb2_queue_init(src_vq);
	if (ret)
		return ret;

	dst_vq->type = V4L2_BUF_TYPE_VIDEO_CAPTURE_MPLANE;
	dst_vq->io_modes = VB2_MMAP | VB2_DMABUF;
	dst_vq->drv_priv = ctx;
	dst_vq->ops = &gdc_queue_ops;
	dst_vq->mem_ops = &vb2_dma_contig_memops;
	dst_vq->timestamp_flags = V4L2_BUF_FLAG_TIMESTAMP_COPY;
	dst_vq->dev = gdc_dev->v4l2_dev.dev;
	return vb2_queue_init(dst_vq);
}

static void device_run(void *priv)
{
	struct gdc_ctx *ctx = priv;

	queue_work(ctx->gdc_dev->workqueue, &ctx->work);
}

static const struct v4l2_m2m_ops m2m_ops = {
	.device_run = device_run,
};

static int gdc_open(struct file *file)
{
	struct gdc_device *gdc_dev = video_drvdata(file);
	struct video_device *vdev = video_devdata(file);
	struct gdc_ctx *ctx;
	struct v4l2_m2m_ctx *m2m_ctx = NULL;
	int ret = 0;

	ctx = kzalloc(sizeof(*ctx), GFP_KERNEL);
	if (!ctx)
		return -ENOMEM;

	v4l2_fh_init(&ctx->fh, vdev);
	v4l2_fh_add(&ctx->fh);
	ctx->gdc_dev = gdc_dev;
	file->private_data = &ctx->fh;

	/* Create per-instance M2M device for isolation between test cases */
	ctx->m2m_dev = v4l2_m2m_init(&m2m_ops);
	if (IS_ERR(ctx->m2m_dev)) {
		ret = PTR_ERR(ctx->m2m_dev);
		goto err1;
	}

	m2m_ctx = v4l2_m2m_ctx_init(ctx->m2m_dev, ctx, queue_init);
	if (IS_ERR(m2m_ctx)) {
		ret = PTR_ERR(m2m_ctx);
		goto err2;
	}
	ctx->m2m_ctx = m2m_ctx;
	ctx->fh.m2m_ctx = m2m_ctx;

	init_completion(&ctx->gdc_completion);
	INIT_WORK(&ctx->work, gdc_process);

	return 0;

err2:
	v4l2_m2m_release(ctx->m2m_dev);
err1:
	v4l2_fh_del(&ctx->fh);
	v4l2_fh_exit(&ctx->fh);
	kfree(ctx);

	return ret;
}

static int gdc_release(struct file *file)
{
	struct v4l2_fh *fh = file->private_data;
	struct gdc_ctx *ctx = to_gdc_ctx(fh);
	struct v4l2_m2m_ctx *m2m_ctx;
	struct v4l2_m2m_dev *m2m_dev;
	struct vb2_v4l2_buffer *vbuf;
	int ret = 0;

	cancel_work_sync(&ctx->work);

	m2m_ctx = ctx->m2m_ctx;
	m2m_dev = ctx->m2m_dev;

	while ((vbuf = v4l2_m2m_dst_buf_remove(m2m_ctx)) != NULL) {
		v4l2_m2m_buf_done(vbuf, VB2_BUF_STATE_ERROR);
		v4l2_m2m_job_finish(m2m_dev, m2m_ctx);
	}

	while ((vbuf = v4l2_m2m_src_buf_remove(m2m_ctx)) != NULL) {
		v4l2_m2m_buf_done(vbuf, VB2_BUF_STATE_ERROR);
		v4l2_m2m_job_finish(m2m_dev, m2m_ctx);
	}

	ret = v4l2_m2m_streamoff(file, m2m_ctx, V4L2_BUF_TYPE_VIDEO_CAPTURE_MPLANE);
	ret = v4l2_m2m_streamoff(file, m2m_ctx, V4L2_BUF_TYPE_VIDEO_OUTPUT_MPLANE);

	v4l2_m2m_ctx_release(ctx->m2m_ctx);
	v4l2_m2m_release(m2m_dev);

	v4l2_fh_del(fh);
	v4l2_fh_exit(fh);
	kfree(ctx);
	file->private_data = NULL;

	return ret;
}

static __poll_t gdc_poll(struct file *file, struct poll_table_struct *wait)
{
	__poll_t ret = v4l2_m2m_fop_poll(file, wait);

	/* user can't handle EPOLLERR, just return nothing */
	if (ret == EPOLLERR)
		return 0;

	return ret;
}

static const struct v4l2_file_operations gdc_fops = {
	.owner = THIS_MODULE,
	.open = gdc_open,
	.release = gdc_release,
	.poll = gdc_poll,
	.unlocked_ioctl = video_ioctl2,
};

static struct video_device gdc_videodev = {
	.vfl_dir = VFL_DIR_M2M,
	.device_caps = V4L2_CAP_STREAMING | V4L2_CAP_VIDEO_CAPTURE_MPLANE |
		       V4L2_CAP_VIDEO_OUTPUT_MPLANE,
	.fops = &gdc_fops,
	.ioctl_ops = &gdc_ioctl_ops,
	.release = video_device_release_empty,
};

static int gdc_register_video_dev(struct gdc_device *gdc_dev)
{
	struct video_device *vdev = &gdc_dev->vdev;
	int ret;

	*vdev = gdc_videodev;
	vdev->v4l2_dev = &gdc_dev->v4l2_dev;

	ret = video_register_device(vdev, VFL_TYPE_VIDEO, gdc_dev->node_number);
	if (ret < 0) {
		dev_err(gdc_dev->dev, "video_register_device failed\n");
		return ret;
	}

	video_set_drvdata(vdev, gdc_dev);

	return 0;
}

#ifdef CONFIG_PM
static int gdc_suspend(struct device *dev)
{
	struct gdc_device *gdc_dev = dev_get_drvdata(dev);

	gdc_clk_gating(gdc_dev, false);
	disable_irq(gdc_dev->irq);
	gdc_clk_gating(gdc_dev, true);

	return 0;
}

static int gdc_resume(struct device *dev)
{
	struct gdc_device *gdc_dev = dev_get_drvdata(dev);

	gdc_clk_gating(gdc_dev, false);
	enable_irq(gdc_dev->irq);
	gdc_clk_gating(gdc_dev, true);

	return 0;
}
#endif

static const struct dev_pm_ops gdc_pm = {
#if defined(CONFIG_PM)
	SET_SYSTEM_SLEEP_PM_OPS(gdc_suspend, gdc_resume)
#endif
};

static int gdc_probe(struct platform_device *pdev)
{
	struct gdc_device *gdc_dev;
	int ret;

	if (!pdev->dev.of_node) {
		dev_err(&pdev->dev, "No of_node\n");
		return -ENODEV;
	}

	gdc_dev = devm_kzalloc(&pdev->dev, sizeof(*gdc_dev), GFP_KERNEL);
	if (!gdc_dev) {
		dev_err(&pdev->dev, "could not allocate memory\n");
		return -ENOMEM;
	}

	gdc_dev->dev = &pdev->dev;
	gdc_dev->dbgfs.gdc_clk.pf = &gdc_clk_gating;
	platform_set_drvdata(pdev, gdc_dev);

	ret = gdc_parse_devicetree(pdev, gdc_dev);
	if (ret < 0)
		return ret;

	ret = gdc_hw_enable(gdc_dev);
	if (ret < 0)
		return ret;

	ret = v4l2_device_register(gdc_dev->dev, &gdc_dev->v4l2_dev);
	if (ret < 0) {
		dev_err(&pdev->dev, "V4L2 device registration failed!\n");
		return ret;
	}

	gdc_dev->workqueue = alloc_workqueue("gdc_wq", WQ_UNBOUND, 1);
	if (!gdc_dev->workqueue) {
		dev_err(gdc_dev->dev, "initial gdc_wq error\n");
		ret = -ENOMEM;
		goto err_v4l2;
	}

	ret = gdc_register_video_dev(gdc_dev);
	if (ret < 0)
		goto err_wq;

	gdc_debugfs_init(gdc_dev);
	gdc_dev->dbgfs.gdc_clk.func_enable = true;

	return 0;

err_wq:
	destroy_workqueue(gdc_dev->workqueue);
err_v4l2:
	v4l2_device_unregister(&gdc_dev->v4l2_dev);
	return ret;
}

static int gdc_remove(struct platform_device *pdev)
{
	struct gdc_device *gdc_dev = platform_get_drvdata(pdev);

	if (gdc_dev->workqueue) {
		flush_workqueue(gdc_dev->workqueue);
		destroy_workqueue(gdc_dev->workqueue);
	}

	video_unregister_device(&gdc_dev->vdev);
	v4l2_device_unregister(&gdc_dev->v4l2_dev);
	gdc_hw_disable(gdc_dev);
	gdc_debugfs_remove(gdc_dev);

	return 0;
}

static const struct of_device_id gdc_dt_match[] = {
	{ .compatible = "sunplus,sp7350-gdc" },
	{}
};

MODULE_DEVICE_TABLE(of, gdc_dt_match);

static struct platform_driver gdc_driver = {
	.driver = {
		.owner = THIS_MODULE,
		.name = GDC_DRIVER_NAME,
		.pm = &gdc_pm,
		.of_match_table = of_match_ptr(gdc_dt_match),
	},
	.probe  = gdc_probe,
	.remove = gdc_remove,
};

module_platform_driver(gdc_driver);
MODULE_AUTHOR("YuBo Leng <yb.leng@sunmedia.com.cn>");
MODULE_DESCRIPTION("Sunplus GDC Driver");
MODULE_LICENSE("GPL v2");
