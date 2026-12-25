/*
 * Copyright (C) 2010 - 2018 Novatek, Inc.
 * Copyright (C) 2021 XiaoMi, Inc.
 *
 * $Revision: 43560 $
 * $Date: 2019-04-19 11:34:19 +0800 (週五, 19 四月 2019) $
 *
 * This program is free software; you can redistribute it and/or modify
 * it under the terms of the GNU General Public License as published by
 * the Free Software Foundation; either version 2 of the License, or
 * (at your option) any later version.
 *
 * This program is distributed in the hope that it will be useful, but WITHOUT
 * ANY WARRANTY; without even the implied warranty of MERCHANTABILITY or
 * FITNESS FOR A PARTICULAR PURPOSE.  See the GNU General Public License for
 * more details.
 *
 */
#include <linux/kernel.h>
#include <linux/ktime.h>
#include <linux/kobject.h>
#include <linux/sysfs.h>
#include <linux/module.h>
#include <linux/interrupt.h>
#include <linux/irq.h>
#include <linux/gpio.h>
#include <linux/proc_fs.h>
#include <linux/input/mt.h>
#include <linux/of_gpio.h>
#include <linux/of_irq.h>
#include <linux/pm_runtime.h>

#if defined(CONFIG_FB)
#include <linux/notifier.h>
#include <linux/fb.h>
#elif defined(CONFIG_HAS_EARLYSUSPEND)
#include <linux/earlysuspend.h>
#endif

#include "nt36xxx.h"
//#include <linux/spi/spi-geni-qcom.h>
#if NVT_TOUCH_ESD_PROTECT
#include <linux/jiffies.h>
#endif /* #if NVT_TOUCH_ESD_PROTECT */

#if defined(CONFIG_TOUCHSCREEN_COMMON)
#include "tpd.h"
#endif

#ifdef CHECK_TOUCH_VENDOR
extern char mtkfb_lcm_name[256];

//---Touch Vendor ID---
static uint8_t touch_vendor_id = 0;
#endif

#if NVT_TOUCH_ESD_PROTECT
static struct delayed_work nvt_esd_check_work;
static struct workqueue_struct *nvt_esd_check_wq;
static unsigned long irq_timer = 0;
uint8_t esd_check = false;
uint8_t esd_retry = 0;
#endif /* #if NVT_TOUCH_ESD_PROTECT */

#if NVT_TOUCH_EXT_PROC
extern int32_t nvt_extra_proc_init(void);
extern void nvt_extra_proc_deinit(void);
#endif

#ifdef CONFIG_TOUCHSCREEN_NT36XXX_HOSTDL_SPI_MP_CTRLRAM
extern int32_t nvt_mp_proc_init(void);
extern void nvt_mp_proc_deinit(void);
#endif

/*2019.12.06 longcheer taocheng add charger mode begin*/
/*function description*/
#if NVT_USB_PLUGIN
static void nvt_ts_usb_plugin_work_func(struct work_struct *work);
DECLARE_WORK(nvt_usb_plugin_work, nvt_ts_usb_plugin_work_func);
extern touchscreen_usb_plugin_data_t g_touchscreen_usb_pulgin;
#endif
/*2019.12.06 longcheer taocheng add charger mode end*/

struct nvt_ts_data *ts;
static struct device *spi_geni_master_dev;

#if BOOT_UPDATE_FIRMWARE
static struct workqueue_struct *nvt_fwu_wq;
extern void Boot_Update_Firmware(struct work_struct *work);
#endif

#if defined(CONFIG_FB)
static void nvt_ts_resume_work(struct work_struct *work);
static int nvt_fb_notifier_callback(struct notifier_block *self, unsigned long event, void *data);
#elif defined(CONFIG_HAS_EARLYSUSPEND)
static void nvt_ts_early_suspend(struct early_suspend *h);
static void nvt_ts_late_resume(struct early_suspend *h);
#endif

#if WAKEUP_GESTURE
static int lct_nvt_tp_gesture_callback(bool flag);
#endif

uint32_t ENG_RST_ADDR  = 0x7FFF80;
uint32_t SWRST_N8_ADDR = 0; //read from dtsi
uint32_t SPI_RD_FAST_ADDR = 0;	//read from dtsi

#if TOUCH_KEY_NUM > 0
const uint16_t touch_key_array[TOUCH_KEY_NUM] = {
	KEY_BACK,
	KEY_HOME,
	KEY_MENU
};
#endif

#if WAKEUP_GESTURE
const uint16_t gesture_key_array[] = {
	KEY_WAKEUP,  //GESTURE_WORD_C
	KEY_WAKEUP,  //GESTURE_WORD_W
	KEY_WAKEUP,  //GESTURE_WORD_V
	KEY_WAKEUP,  //GESTURE_DOUBLE_CLICK
	KEY_WAKEUP,  //GESTURE_WORD_Z
	KEY_WAKEUP,  //GESTURE_WORD_M
	KEY_WAKEUP,  //GESTURE_WORD_O
	KEY_WAKEUP,  //GESTURE_WORD_e
	KEY_WAKEUP,  //GESTURE_WORD_S
	KEY_WAKEUP,  //GESTURE_SLIDE_UP
	KEY_WAKEUP,  //GESTURE_SLIDE_DOWN
	KEY_WAKEUP,  //GESTURE_SLIDE_LEFT
	KEY_WAKEUP,  //GESTURE_SLIDE_RIGHT
};
#endif

#ifdef CONFIG_MTK_SPI
const struct mt_chip_conf spi_ctrdata = {
	.setuptime = 25,
	.holdtime = 25,
	.high_time = 5,	/* 10MHz (SPI_SPEED=100M / (high_time+low_time(10ns)))*/
	.low_time = 5,
	.cs_idletime = 2,
	.ulthgh_thrsh = 0,
	.cpol = 0,
	.cpha = 0,
	.rx_mlsb = 1,
	.tx_mlsb = 1,
	.tx_endian = 0,
	.rx_endian = 0,
	.com_mod = DMA_TRANSFER,
	.pause = 0,
	.finish_intr = 1,
	.deassert = 0,
	.ulthigh = 0,
	.tckdly = 0,
};
#endif

#ifdef CONFIG_SPI_MT65XX
const struct mtk_chip_config spi_ctrdata = {
	.cs_setuptime = 35,
};
#endif

uint8_t bTouchIsAwake = 0;

#if WAKEUP_GESTURE
#define WAKEUP_OFF 4
#define WAKEUP_ON 5
int nvt_gesture_switch(struct input_dev *dev, unsigned int type, unsigned int code, int value)
{
	NVT_LOG("Enter. type = %u, code = %u, value = %d\n", type, code, value);
	if (type == EV_SYN && code == SYN_CONFIG) {
		if (value == WAKEUP_OFF)
			lct_nvt_tp_gesture_callback(false);
		else if (value == WAKEUP_ON)
			lct_nvt_tp_gesture_callback(true);
	}
	NVT_LOG("Exit\n");
	return 0;
}
#endif
/*2019.12.6 longcheer taocheng add charger mode begin*/
/*function description*/
#if NVT_USB_PLUGIN
void nvt_ts_usb_event_callback(void)
{
	schedule_work(&nvt_usb_plugin_work);
}

static int last_nvt_usb_state = -1;

static void nvt_ts_usb_plugin_work_func(struct work_struct *work)
{
	uint8_t buf[8] = {0};
	int32_t ret = 0;
	int cur_state = !!g_touchscreen_usb_pulgin.usb_plugged_in;

	if (!bTouchIsAwake)
		return;

	if (cur_state == READ_ONCE(last_nvt_usb_state))
		return;

	msleep(35);
	mutex_lock(&ts->lock);
	cur_state = !!g_touchscreen_usb_pulgin.usb_plugged_in;
	if (!bTouchIsAwake || cur_state == READ_ONCE(last_nvt_usb_state)) {
		mutex_unlock(&ts->lock);
		return;
	}
	NVT_LOG("usb_plugged_in = %d\n", cur_state);

	//---set xdata index to EVENT BUF ADDR---
	ret = nvt_set_page(ts->mmap->EVENT_BUF_ADDR | EVENT_MAP_HOST_CMD);
	if (ret < 0) {
		NVT_ERR("Set event buffer index fail!\n");
		goto exit;
	}

	buf[0] = EVENT_MAP_HOST_CMD;
	if (cur_state)
		buf[1] = 0x53;// power plug ac on
	else
		buf[1] = 0x51;// power plug off

	ret = CTP_SPI_WRITE(ts->client, buf, 2);
	if (ret < 0) {
		NVT_ERR("Write pwr plug switch command fail!\n");
		goto exit;
	}
	WRITE_ONCE(last_nvt_usb_state, cur_state);

exit:
	mutex_unlock(&ts->lock);
	NVT_LOG("--\n");
}
#endif
/*2019.12.6 longcheer taocheng add charger mode end*/

/*******************************************************
Description:
	Novatek touchscreen irq enable/disable function.

return:
	n.a.
*******************************************************/
static void nvt_irq_enable(bool enable)
{
	struct irq_desc *desc;

	if (enable) {
		if (!ts->irq_enabled) {
			enable_irq(ts->client->irq);
			ts->irq_enabled = true;
		}
	} else {
		if (ts->irq_enabled) {
			disable_irq(ts->client->irq);
			ts->irq_enabled = false;
		}
	}

	desc = irq_to_desc(ts->client->irq);
	NVT_LOG("enable=%d, desc->depth=%d\n", enable, desc->depth);
}

/*******************************************************
Description:
	Novatek touchscreen spi read/write core function.

return:
	Executive outcomes. 0---succeed.
*******************************************************/
static inline int32_t spi_read_write(struct spi_device *client, uint8_t *buf, size_t len , NVT_SPI_RW rw)
{
	struct spi_message m;
	struct spi_transfer t = {
		.len    = len,
	};

	memcpy(ts->xbuf, buf, len);

	switch (rw) {
		case NVTREAD:
			t.tx_buf = ts->xbuf;
			t.rx_buf = ts->rbuf;
			t.len    = (len + DUMMY_BYTES);
			break;

		case NVTWRITE:
			t.tx_buf = ts->xbuf;
			break;
	}

	spi_message_init(&m);
	spi_message_add_tail(&t, &m);
	return spi_sync(client, &m);
}

/*******************************************************
Description:
	Novatek touchscreen spi read function.

return:
	Executive outcomes. 2---succeed. -5---I/O error
*******************************************************/
int32_t CTP_SPI_READ(struct spi_device *client, uint8_t *buf, uint16_t len)
{
	int32_t ret = -1;
	int32_t retries = 0;

	if (unlikely(!buf || len == 0 || len > NVT_TRANSFER_LEN + 1))
		return -EINVAL;

	mutex_lock(&ts->xbuf_lock);

	buf[0] = SPI_READ_MASK(buf[0]);

	while (retries < 5) {
		ret = spi_read_write(client, buf, len, NVTREAD);
		if (ret == 0) break;
		retries++;
		msleep(20);
		NVT_ERR("error, retry=%d\n", retries);
	}

	if (unlikely(retries == 5)) {
		NVT_ERR("read error, ret=%d\n", ret);
		ret = -EIO;
	} else {
		memcpy((buf+1), (ts->rbuf+2), (len-1));
	}

	mutex_unlock(&ts->xbuf_lock);

	return ret;
}

static int32_t nvt_ts_read_touch_packet(struct spi_device *client, uint8_t *buf, uint16_t len)
{
	int retry;
	int32_t ret = -EIO;

	if (unlikely(!buf || len == 0 || len > NVT_TRANSFER_LEN + 1))
		return -EINVAL;

	mutex_lock(&ts->xbuf_lock);

	buf[0] = SPI_READ_MASK(buf[0]);

	for (retry = 0; retry < 2; retry++) {
		ret = spi_read_write(client, buf, len, NVTREAD);
		if (ret == 0) {
			memcpy(buf + 1, ts->rbuf + 2, len - 1);
			break;
		}
		if (retry == 0)
			usleep_range(200, 400);
	}

	mutex_unlock(&ts->xbuf_lock);

	if (ret < 0) {
		NVT_ERR("touch packet SPI read failed: %d\n", ret);
		return -EIO;
	}

	return 0;
}

/*******************************************************
Description:
	Novatek touchscreen spi write function.

return:
	Executive outcomes. 1---succeed. -5---I/O error
*******************************************************/
int32_t CTP_SPI_WRITE(struct spi_device *client, uint8_t *buf, uint16_t len)
{
	int32_t ret = -1;
	int32_t retries = 0;

	if (unlikely(!buf || len == 0 || len > NVT_TRANSFER_LEN + 1))
		return -EINVAL;

	mutex_lock(&ts->xbuf_lock);

	buf[0] = SPI_WRITE_MASK(buf[0]);

	while (retries < 5) {
		ret = spi_read_write(client, buf, len, NVTWRITE);
		if (ret == 0)	break;
		retries++;
		msleep(20);
		NVT_ERR("error, retry=%d\n", retries);
	}

	if (unlikely(retries == 5)) {
		NVT_ERR("error, ret=%d\n", ret);
		ret = -EIO;
	}

	mutex_unlock(&ts->xbuf_lock);

	return ret;
}

/*******************************************************
Description:
	Novatek touchscreen set index/page/addr address.

return:
	Executive outcomes. 0---succeed. -5---access fail.
*******************************************************/
int32_t nvt_set_page(uint32_t addr)
{
	uint8_t buf[4] = {0};

	buf[0] = 0xFF;	//set index/page/addr command
	buf[1] = (addr >> 15) & 0xFF;
	buf[2] = (addr >> 7) & 0xFF;

	return CTP_SPI_WRITE(ts->client, buf, 3);
}

/*******************************************************
Description:
	Novatek touchscreen write data to specify address.

return:
	Executive outcomes. 0---succeed. -5---access fail.
*******************************************************/
int32_t nvt_write_addr(uint32_t addr, uint8_t data)
{
	int32_t ret = 0;
	uint8_t buf[4] = {0};

	//---set xdata index---
	buf[0] = 0xFF;	//set index/page/addr command
	buf[1] = (addr >> 15) & 0xFF;
	buf[2] = (addr >> 7) & 0xFF;
	ret = CTP_SPI_WRITE(ts->client, buf, 3);
	if (ret) {
		NVT_ERR("set page 0x%06X failed, ret = %d\n", addr, ret);
		return ret;
	}

	//---write data to index---
	buf[0] = addr & (0x7F);
	buf[1] = data;
	ret = CTP_SPI_WRITE(ts->client, buf, 2);
	if (ret) {
		NVT_ERR("write data to 0x%06X failed, ret = %d\n", addr, ret);
		return ret;
	}

	return ret;
}

/*******************************************************
Description:
	Novatek touchscreen enable hw bld crc function.

return:
	N/A.
*******************************************************/
void nvt_bld_crc_enable(void)
{
	uint8_t buf[2] = {0};

	//---set xdata index to BLD_CRC_EN_ADDR---
	nvt_set_page(ts->mmap->BLD_CRC_EN_ADDR);

	//---read data from index---
	buf[0] = ts->mmap->BLD_CRC_EN_ADDR & (0x7F);
	buf[1] = 0xFF;
	CTP_SPI_READ(ts->client, buf, 2);

	//---write data to index---
	buf[0] = ts->mmap->BLD_CRC_EN_ADDR & (0x7F);
	buf[1] = buf[1] | (0x01 << 7);
	CTP_SPI_WRITE(ts->client, buf, 2);
}

/*******************************************************
Description:
	Novatek touchscreen clear status & enable fw crc function.

return:
	N/A.
*******************************************************/
void nvt_fw_crc_enable(void)
{
	uint8_t buf[2] = {0};

	//---set xdata index to EVENT BUF ADDR---
	nvt_set_page(ts->mmap->EVENT_BUF_ADDR);

	//---clear fw reset status---
	buf[0] = EVENT_MAP_RESET_COMPLETE & (0x7F);
	buf[1] = 0x00;
	CTP_SPI_WRITE(ts->client, buf, 2);

	//---enable fw crc---
	buf[0] = EVENT_MAP_HOST_CMD & (0x7F);
	buf[1] = 0xAE;	//enable fw crc command
	CTP_SPI_WRITE(ts->client, buf, 2);
}

/*******************************************************
Description:
	Novatek touchscreen set boot ready function.

return:
	N/A.
*******************************************************/
void nvt_boot_ready(void)
{
	//---write BOOT_RDY status cmds---
	nvt_write_addr(ts->mmap->BOOT_RDY_ADDR, 1);

	mdelay(5);

	if (!ts->hw_crc) {
		//---write BOOT_RDY status cmds---
		nvt_write_addr(ts->mmap->BOOT_RDY_ADDR, 0);

		//---write POR_CD cmds---
		nvt_write_addr(ts->mmap->POR_CD_ADDR, 0xA0);
	}
}

/*******************************************************
Description:
	Novatek touchscreen eng reset cmd
    function.

return:
	n.a.
*******************************************************/
void nvt_eng_reset(void)
{
	//---eng reset cmds to ENG_RST_ADDR---
	nvt_write_addr(ENG_RST_ADDR, 0x5A);

	mdelay(1);	//wait tMCU_Idle2TP_REX_Hi after TP_RST
}

/*******************************************************
Description:
	Novatek touchscreen reset MCU
    function.

return:
	n.a.
*******************************************************/
void nvt_sw_reset(void)
{
	//---software reset cmds to SWRST_N8_ADDR---
	nvt_write_addr(SWRST_N8_ADDR, 0x55);

	msleep(10);
}

/*******************************************************
Description:
	Novatek touchscreen reset MCU then into idle mode
    function.

return:
	n.a.
*******************************************************/
void nvt_sw_reset_idle(void)
{
	//---MCU idle cmds to SWRST_N8_ADDR---
	nvt_write_addr(SWRST_N8_ADDR, 0xAA);

	usleep_range(15000, 16000);
}

/*******************************************************
Description:
	Novatek touchscreen reset MCU (boot) function.

return:
	n.a.
*******************************************************/
void nvt_bootloader_reset(void)
{
	//---reset cmds to SWRST_N8_ADDR---
	nvt_write_addr(SWRST_N8_ADDR, 0x69);

	mdelay(5);	//wait tBRST2FR after Bootload RST

	if (SPI_RD_FAST_ADDR) {
		/* disable SPI_RD_FAST */
		nvt_write_addr(SPI_RD_FAST_ADDR, 0x00);
	}
}

/*******************************************************
Description:
	Novatek touchscreen clear FW status function.

return:
	Executive outcomes. 0---succeed. -1---fail.
*******************************************************/
int32_t nvt_clear_fw_status(void)
{
	uint8_t buf[8] = {0};
	int32_t i = 0, ret = 0;
	const int32_t retry = 100;

	ret = nvt_set_page(ts->mmap->EVENT_BUF_ADDR | EVENT_MAP_HANDSHAKING_or_SUB_CMD_BYTE);
	if (ret < 0)
		return ret;

	for (i = 0; i < retry; i++) {
		buf[0] = EVENT_MAP_HANDSHAKING_or_SUB_CMD_BYTE;
		buf[1] = 0x00;
		ret = CTP_SPI_WRITE(ts->client, buf, 2);
		if (ret < 0)
			return ret;

		buf[0] = EVENT_MAP_HANDSHAKING_or_SUB_CMD_BYTE;
		buf[1] = 0xFF;
		ret = CTP_SPI_READ(ts->client, buf, 2);
		if (ret < 0)
			return ret;

		if (buf[1] == 0x00)
			break;

		usleep_range(1000, 1200);
	}

	if (i >= retry) {
		NVT_ERR("failed, i=%d, buf[1]=0x%02X\n", i, buf[1]);
		return -1;
	}
	return 0;
}

static int32_t nvt_check_fw_status_common(bool abort_on_touch)
{
	uint8_t buf[8] = {0};
	int32_t i = 0, ret = 0;
	const int32_t retry = 500;

	ret = nvt_set_page(ts->mmap->EVENT_BUF_ADDR | EVENT_MAP_HANDSHAKING_or_SUB_CMD_BYTE);
	if (ret < 0)
		return ret;

	for (i = 0; i < retry; i++) {
		buf[0] = EVENT_MAP_HANDSHAKING_or_SUB_CMD_BYTE;
		buf[1] = 0x00;
		ret = CTP_SPI_READ(ts->client, buf, 2);
		if (ret < 0)
			return ret;

		if ((buf[1] & 0xF0) == 0xA0)
			return 0;

		if (i < 12)
			udelay(100);
		else
			usleep_range(250, 400);
	}

	NVT_ERR("failed, i=%d, buf[1]=0x%02X\n", i, buf[1]);
	return -ETIMEDOUT;
}

int32_t nvt_check_fw_status(void)
{
	return nvt_check_fw_status_common(false);
}

static int32_t nvt_check_fw_status_diff(void)
{
	return nvt_check_fw_status_common(true);
}

int32_t nvt_check_fw_reset_state(RST_COMPLETE_STATE check_reset_state)
{
	uint8_t buf[8] = {0};
	int32_t ret = 0;
	int32_t retry = 0;
	int32_t retry_max = (check_reset_state == RESET_STATE_INIT) ? 50 : 250;

	//---set xdata index to EVENT BUF ADDR---
	ret = nvt_set_page(ts->mmap->EVENT_BUF_ADDR | EVENT_MAP_RESET_COMPLETE);
	if (ret < 0) {
		NVT_ERR("set reset-state page failed, ret=%d\n", ret);
		return ret;
	}

	while (1) {
		//---read reset state---
		buf[0] = EVENT_MAP_RESET_COMPLETE;
		buf[1] = 0x00;
		ret = CTP_SPI_READ(ts->client, buf, 6);
		if (ret < 0) {
			NVT_ERR("read reset state failed, ret=%d\n", ret);
			return ret;
		}

		if ((buf[1] >= check_reset_state) && (buf[1] <= RESET_STATE_MAX)) {
			ret = 0;
			break;
		}

		retry++;
		if(unlikely(retry > retry_max)) {
			NVT_ERR("error, retry=%d, buf[1]=0x%02X, 0x%02X, 0x%02X, 0x%02X, 0x%02X\n",
				retry, buf[1], buf[2], buf[3], buf[4], buf[5]);
			ret = -1;
			break;
		}

		usleep_range(1500, 2000);
	}

	return ret;
}

/*******************************************************
Description:
	Novatek touchscreen get novatek project id information
	function.

return:
	Executive outcomes. 0---success. -1---fail.
*******************************************************/
int32_t nvt_read_pid(void)
{
	uint8_t buf[3] = {0};

	//---set xdata index to EVENT BUF ADDR---
	int32_t ret = nvt_set_page(ts->mmap->EVENT_BUF_ADDR | EVENT_MAP_PROJECTID);
	if (ret < 0) {
		NVT_ERR("set project-id page failed, ret=%d\n", ret);
		return ret;
	}

	//---read project id---
	buf[0] = EVENT_MAP_PROJECTID;
	buf[1] = 0x00;
	buf[2] = 0x00;
	ret = CTP_SPI_READ(ts->client, buf, 3);
	if (ret < 0) {
		NVT_ERR("read project id failed, ret=%d\n", ret);
		nvt_set_page(ts->mmap->EVENT_BUF_ADDR);
		return ret;
	}

	ts->nvt_pid = (buf[2] << 8) + buf[1];

	//---set xdata index to EVENT BUF ADDR---
	ret = nvt_set_page(ts->mmap->EVENT_BUF_ADDR);
	if (ret < 0) {
		NVT_ERR("restore event-buffer page failed, ret=%d\n", ret);
		return ret;
	}

	NVT_LOG("PID=%04X\n", ts->nvt_pid);

	return 0;
}

/*******************************************************
Description:
	Novatek touchscreen get firmware related information
	function.

return:
	Executive outcomes. 0---success. -1---fail.
*******************************************************/
int32_t nvt_get_fw_info(void)
{
	uint8_t buf[64] = {0};
	uint8_t tp_info_buf[64] = {0};
	uint32_t retry_count = 0;
	int32_t ret = 0;

info_retry:
	//---set xdata index to EVENT BUF ADDR---
	ret = nvt_set_page(ts->mmap->EVENT_BUF_ADDR | EVENT_MAP_FWINFO);
	if (ret < 0) {
		NVT_ERR("set firmware-info page failed, ret=%d\n", ret);
		return ret;
	}

	//---read fw info---
	buf[0] = EVENT_MAP_FWINFO;
	ret = CTP_SPI_READ(ts->client, buf, 17);
	if (ret < 0) {
		NVT_ERR("read firmware info failed, ret=%d\n", ret);
		nvt_set_page(ts->mmap->EVENT_BUF_ADDR);
		return ret;
	}
	ts->fw_ver = buf[1];
	ts->x_num = buf[3];
	ts->y_num = buf[4];
	ts->abs_x_max = (uint16_t)((buf[5] << 8) | buf[6]);
	ts->abs_y_max = (uint16_t)((buf[7] << 8) | buf[8]);
	ts->max_button_num = buf[11];

	//---clear x_num, y_num if fw info is broken---
	if ((buf[1] + buf[2]) != 0xFF) {
		NVT_ERR("FW info is broken! fw_ver=0x%02X, ~fw_ver=0x%02X\n", buf[1], buf[2]);
		ts->fw_ver = 0;
		ts->x_num = 18;
		ts->y_num = 32;
		ts->abs_x_max = TOUCH_DEFAULT_MAX_WIDTH;
		ts->abs_y_max = TOUCH_DEFAULT_MAX_HEIGHT;
		ts->max_button_num = TOUCH_KEY_NUM;

		if(retry_count < 3) {
			retry_count++;
			NVT_ERR("retry_count=%d\n", retry_count);
			goto info_retry;
		} else {
			NVT_ERR("Set default fw_ver=%d, x_num=%d, y_num=%d, "
					"abs_x_max=%d, abs_y_max=%d, max_button_num=%d!\n",
					ts->fw_ver, ts->x_num, ts->y_num,
					ts->abs_x_max, ts->abs_y_max, ts->max_button_num);
			ret = -1;
		}
	} else {
		ret = 0;
	}

#ifdef CHECK_TOUCH_VENDOR
	switch(ts->touch_vendor_id) {
	case TP_VENDOR_DJN:
		snprintf(tp_info_buf, sizeof(tp_info_buf), "[Vendor]dijing,[FW]0x%02x,[IC]nt36525b\n", ts->fw_ver);
		update_lct_tp_info(tp_info_buf, NULL);
		break;

	case TP_VENDOR_HLT:
		snprintf(tp_info_buf, sizeof(tp_info_buf), "[Vendor]helitai,[FW]0x%02x,[IC]nt36525b\n", ts->fw_ver);
		update_lct_tp_info(tp_info_buf, NULL);
		break;

	case TP_VENDOR_EBBG:
		snprintf(tp_info_buf, sizeof(tp_info_buf), "[Vendor]shenchao,[FW]0x%02x,[IC]nt36525b\n", ts->fw_ver);
		update_lct_tp_info(tp_info_buf, NULL);
		break;
	case TP_VENDOR_XNL:
		snprintf(tp_info_buf, sizeof(tp_info_buf), "[Vendor]XINLI,[FW]0x%02x,[IC]nt36525b\n", ts->fw_ver);
		update_lct_tp_info(tp_info_buf, NULL);
		break;
	}
#else
	snprintf(tp_info_buf, sizeof(tp_info_buf), "[Vendor]unknow,[FW]0x%02x,[IC]nt36525b\n", ts->fw_ver);
	update_lct_tp_info(tp_info_buf, NULL);
#endif

	//---Get Novatek PID---
	{
		int32_t pid_ret = nvt_read_pid();

		if (pid_ret < 0)
			return pid_ret;
	}

	return ret;
}

/*******************************************************
  Create Device Node (Proc Entry)
*******************************************************/
#if NVT_TOUCH_PROC
static struct proc_dir_entry *NVT_proc_entry;
#define DEVICE_NAME	"NVTSPI"

/*******************************************************
Description:
	Novatek touchscreen /proc/NVTSPI read function.

return:
	Executive outcomes. 2---succeed. -5,-14---failed.
*******************************************************/
static ssize_t nvt_flash_read(struct file *file, char __user *buff, size_t count, loff_t *offp)
{
	uint8_t *str = NULL;
	int32_t ret = 0;
	int32_t retries = 0;
	int8_t spi_wr = 0;
	uint8_t *buf;

	if ((count > NVT_TRANSFER_LEN + 3) || (count < 3)) {
		NVT_ERR("invalid transfer len!\n");
		return -EFAULT;
	}

	/* allocate buffer for spi transfer */
	str = (uint8_t *)kzalloc((count), GFP_KERNEL);
	if(str == NULL) {
		NVT_ERR("kzalloc for buf failed!\n");
		ret = -ENOMEM;
		goto kzalloc_failed;
	}

	buf = (uint8_t *)kzalloc((count), GFP_KERNEL | GFP_DMA);
	if(buf == NULL) {
		NVT_ERR("kzalloc for buf failed!\n");
		ret = -ENOMEM;
		kfree(str);
		str = NULL;
		goto kzalloc_failed;
	}

	if (copy_from_user(str, buff, count)) {
		NVT_ERR("copy from user error\n");
		ret = -EFAULT;
		goto out;
	}

#if NVT_TOUCH_ESD_PROTECT
	/*
	 * stop esd check work to avoid case that 0x77 report righ after here to enable esd check again
	 * finally lead to trigger esd recovery bootloader reset
	 */
	cancel_delayed_work_sync(&nvt_esd_check_work);
	nvt_esd_check_enable(false);
#endif /* #if NVT_TOUCH_ESD_PROTECT */

	spi_wr = str[0] >> 7;
	memcpy(buf, str+2, ((str[0] & 0x7F) << 8) | str[1]);

	if (spi_wr == NVTWRITE) {	//SPI write
		while (retries < 20) {
			ret = CTP_SPI_WRITE(ts->client, buf, ((str[0] & 0x7F) << 8) | str[1]);
			if (!ret)
				break;
			else
				NVT_ERR("error, retries=%d, ret=%d\n", retries, ret);

			retries++;
		}

		if (unlikely(retries == 20)) {
			NVT_ERR("error, ret = %d\n", ret);
			ret = -EIO;
			goto out;
		}
	} else if (spi_wr == NVTREAD) {	//SPI read
		while (retries < 20) {
			ret = CTP_SPI_READ(ts->client, buf, ((str[0] & 0x7F) << 8) | str[1]);
			if (!ret)
				break;
			else
				NVT_ERR("error, retries=%d, ret=%d\n", retries, ret);

			retries++;
		}

		memcpy(str+2, buf, ((str[0] & 0x7F) << 8) | str[1]);
		// copy buff to user if spi transfer
		if (retries < 20) {
			if (copy_to_user(buff, str, count)) {
				ret = -EFAULT;
				goto out;
			}
		}

		if (unlikely(retries == 20)) {
			NVT_ERR("error, ret = %d\n", ret);
			ret = -EIO;
			goto out;
		}
	} else {
		NVT_ERR("Call error, str[0]=%d\n", str[0]);
		ret = -EFAULT;
		goto out;
	}

out:
	kfree(str);
    kfree(buf);
kzalloc_failed:
	return ret;
}

/*******************************************************
Description:
	Novatek touchscreen /proc/NVTSPI open function.

return:
	Executive outcomes. 0---succeed. -12---failed.
*******************************************************/
static int32_t nvt_flash_open(struct inode *inode, struct file *file)
{
	struct nvt_flash_data *dev;

	dev = kzalloc(sizeof(struct nvt_flash_data), GFP_KERNEL);
	if (dev == NULL) {
		NVT_ERR("Failed to allocate memory for nvt flash data\n");
		return -ENOMEM;
	}

	rwlock_init(&dev->lock);
	file->private_data = dev;

	return 0;
}

/*******************************************************
Description:
	Novatek touchscreen /proc/NVTSPI close function.

return:
	Executive outcomes. 0---succeed.
*******************************************************/
static int32_t nvt_flash_close(struct inode *inode, struct file *file)
{
	struct nvt_flash_data *dev = file->private_data;

	kfree(dev);

	return 0;
}

static const struct file_operations nvt_flash_fops = {
	.owner = THIS_MODULE,
	.open = nvt_flash_open,
	.release = nvt_flash_close,
	.read = nvt_flash_read,
};

/*******************************************************
Description:
	Novatek touchscreen /proc/NVTSPI initial function.

return:
	Executive outcomes. 0---succeed. -12---failed.
*******************************************************/
static int32_t nvt_flash_proc_init(void)
{
	NVT_proc_entry = proc_create(DEVICE_NAME, 0600, NULL,&nvt_flash_fops);
	if (NVT_proc_entry == NULL) {
		NVT_ERR("Failed!\n");
		return -ENOMEM;
	} else {
		NVT_LOG("Succeeded!\n");
	}

	NVT_LOG("============================================================\n");
	NVT_LOG("Create /proc/%s\n", DEVICE_NAME);
	NVT_LOG("============================================================\n");

	return 0;
}

/*******************************************************
Description:
	Novatek touchscreen /proc/NVTSPI deinitial function.

return:
	n.a.
*******************************************************/
static void nvt_flash_proc_deinit(void)
{
	if (NVT_proc_entry != NULL) {
		remove_proc_entry(DEVICE_NAME, NULL);
		NVT_proc_entry = NULL;
		NVT_LOG("Removed /proc/%s\n", DEVICE_NAME);
	}
}
#endif

#if WAKEUP_GESTURE
#define GESTURE_WORD_C          12
#define GESTURE_WORD_W          13
#define GESTURE_WORD_V          14
#define GESTURE_DOUBLE_CLICK    15
#define GESTURE_WORD_Z          16
#define GESTURE_WORD_M          17
#define GESTURE_WORD_O          18
#define GESTURE_WORD_e          19
#define GESTURE_WORD_S          20
#define GESTURE_SLIDE_UP        21
#define GESTURE_SLIDE_DOWN      22
#define GESTURE_SLIDE_LEFT      23
#define GESTURE_SLIDE_RIGHT     24
/* customized gesture id */
#define DATA_PROTOCOL           30

/* function page definition */
#define FUNCPAGE_GESTURE         1

/*******************************************************
Description:
	Novatek touchscreen wake up gesture key report function.

return:
	n.a.
*******************************************************/
void nvt_ts_wakeup_gesture_report(uint8_t gesture_id, uint8_t *data)
{
	uint32_t keycode = 0;
	uint8_t func_type = data[2];
	uint8_t func_id = data[3];

	/* support fw specifal data protocol */
	if ((gesture_id == DATA_PROTOCOL) && (func_type == FUNCPAGE_GESTURE)) {
		gesture_id = func_id;
	} else if (gesture_id > DATA_PROTOCOL) {
		NVT_ERR("gesture_id %d is invalid, func_type=%d, func_id=%d\n", gesture_id, func_type, func_id);
		return;
	}

	switch (gesture_id) {
		case GESTURE_WORD_C:
			NVT_LOG("Gesture : Word-C.\n");
			keycode = gesture_key_array[0];
			break;
		case GESTURE_WORD_W:
			NVT_LOG("Gesture : Word-W.\n");
			keycode = gesture_key_array[1];
			break;
		case GESTURE_WORD_V:
			NVT_LOG("Gesture : Word-V.\n");
			keycode = gesture_key_array[2];
			break;
		case GESTURE_DOUBLE_CLICK:
			NVT_LOG("Gesture : Double Click.\n");
			keycode = gesture_key_array[3];
			break;
		case GESTURE_WORD_Z:
			NVT_LOG("Gesture : Word-Z.\n");
			keycode = gesture_key_array[4];
			break;
		case GESTURE_WORD_M:
			NVT_LOG("Gesture : Word-M.\n");
			keycode = gesture_key_array[5];
			break;
		case GESTURE_WORD_O:
			NVT_LOG("Gesture : Word-O.\n");
			keycode = gesture_key_array[6];
			break;
		case GESTURE_WORD_e:
			NVT_LOG("Gesture : Word-e.\n");
			keycode = gesture_key_array[7];
			break;
		case GESTURE_WORD_S:
			NVT_LOG("Gesture : Word-S.\n");
			keycode = gesture_key_array[8];
			break;
		case GESTURE_SLIDE_UP:
			NVT_LOG("Gesture : Slide UP.\n");
			keycode = gesture_key_array[9];
			break;
		case GESTURE_SLIDE_DOWN:
			NVT_LOG("Gesture : Slide DOWN.\n");
			keycode = gesture_key_array[10];
			break;
		case GESTURE_SLIDE_LEFT:
			NVT_LOG("Gesture : Slide LEFT.\n");
			keycode = gesture_key_array[11];
			break;
		case GESTURE_SLIDE_RIGHT:
			NVT_LOG("Gesture : Slide RIGHT.\n");
			keycode = gesture_key_array[12];
			break;
		default:
			break;
	}

	if (keycode > 0) {
		input_report_key(ts->input_dev, keycode, 1);
		input_sync(ts->input_dev);
		input_report_key(ts->input_dev, keycode, 0);
		input_sync(ts->input_dev);
	}
}
#endif

/*******************************************************
Description:
	Novatek touchscreen parse device tree function.

return:
	n.a.
*******************************************************/
#ifdef CONFIG_OF
static int32_t nvt_parse_dt(struct device *dev)
{
	struct device_node *np = dev->of_node;
	int32_t ret = 0;

#if NVT_TOUCH_SUPPORT_HW_RST
	ts->reset_gpio = of_get_named_gpio_flags(np, "novatek,reset-gpio", 0, &ts->reset_flags);
	NVT_LOG("novatek,reset-gpio=%d\n", ts->reset_gpio);
	if (!gpio_is_valid(ts->reset_gpio)) {
		NVT_ERR("invalid novatek,reset-gpio=%d\n", ts->reset_gpio);
		return -EINVAL;
	}
#endif
	ts->irq_gpio = of_get_named_gpio_flags(np, "novatek,irq-gpio", 0, &ts->irq_flags);
	NVT_LOG("novatek,irq-gpio=%d\n", ts->irq_gpio);

	ret = of_property_read_u32(np, "novatek,swrst-n8-addr", &SWRST_N8_ADDR);
	if (ret) {
		NVT_ERR("error reading novatek,swrst-n8-addr. ret=%d\n", ret);
		return ret;
	} else {
		NVT_LOG("SWRST_N8_ADDR=0x%06X\n", SWRST_N8_ADDR);
	}

	ret = of_property_read_u32(np, "novatek,spi-rd-fast-addr", &SPI_RD_FAST_ADDR);
	if (ret) {
		NVT_LOG("not support novatek,spi-rd-fast-addr\n");
		SPI_RD_FAST_ADDR = 0;
		ret = 0;
	} else {
		NVT_LOG("SPI_RD_FAST_ADDR=0x%06X\n", SPI_RD_FAST_ADDR);
	}

	return ret;
}
#else
static int32_t nvt_parse_dt(struct device *dev)
{
#if NVT_TOUCH_SUPPORT_HW_RST
	ts->reset_gpio = NVTTOUCH_RST_PIN;
#endif
	ts->irq_gpio = NVTTOUCH_INT_PIN;
	return 0;
}
#endif

/*******************************************************
Description:
	Novatek touchscreen config and request gpio

return:
	Executive outcomes. 0---succeed. not 0---failed.
*******************************************************/
static int nvt_gpio_config(struct nvt_ts_data *ts)
{
	int32_t ret = 0;

#if NVT_TOUCH_SUPPORT_HW_RST
	/* Request the reset line and hold it low until the reset sequence. */
	if (!gpio_is_valid(ts->reset_gpio)) {
		NVT_ERR("invalid reset GPIO: %d\n", ts->reset_gpio);
		return -EINVAL;
	}
	ret = gpio_request_one(ts->reset_gpio, GPIOF_OUT_INIT_LOW, "NVT-tp-rst");
	if (ret) {
		NVT_ERR("Failed to request NVT-tp-rst GPIO (%d)\n", ret);
		return ret;
	}
#endif

	/* request INT-pin (Input) */
	if (gpio_is_valid(ts->irq_gpio)) {
		ret = gpio_request_one(ts->irq_gpio, GPIOF_IN, "NVT-int");
		if (ret) {
			NVT_ERR("Failed to request NVT-int GPIO\n");
			goto err_request_irq_gpio;
		}
	}

	return ret;

err_request_irq_gpio:
#if NVT_TOUCH_SUPPORT_HW_RST
	gpio_free(ts->reset_gpio);
#endif
	return ret;
}

/*******************************************************
Description:
	Novatek touchscreen deconfig gpio

return:
	n.a.
*******************************************************/
static void nvt_gpio_deconfig(struct nvt_ts_data *ts)
{
	if (gpio_is_valid(ts->irq_gpio))
		gpio_free(ts->irq_gpio);
#if NVT_TOUCH_SUPPORT_HW_RST
	if (gpio_is_valid(ts->reset_gpio))
		gpio_free(ts->reset_gpio);
#endif
}

#if NVT_TOUCH_WDT_RECOVERY
static struct work_struct nvt_wdt_recovery_work;
static struct workqueue_struct *nvt_wdt_recovery_wq;
static atomic_t wdt_recovery_pending = ATOMIC_INIT(0);
static unsigned long last_wdt_recovery_jiffies;
#endif
static atomic_t active_fingers = ATOMIC_INIT(0);
static uint8_t diff_drift_streak = 0;
#if NVT_TOUCH_DIFF_CHECK
static struct delayed_work nvt_diff_check_work;
static struct workqueue_struct *nvt_diff_check_wq;

static bool drift_monitor_enable = true;
static bool debug_logs = false;
static unsigned int delay_after_touch_ms = 800;
static unsigned int idle_interval_ms = 4000;

static int high_avg_limit = 45;
static int low_avg_limit = -12;
static int high_cell_limit = 45;
static int high_area_percent = 65;
static int low_cell_limit = -12;
static int low_area_percent = 45;
static int high_peak_limit = 250;

static struct kobject *nvt_dm_mod_kobj;
static struct kobject *nvt_dm_params_kobj;
static struct kobject *nvt_dm_test_kobj;

static bool fifo_fast_read = false;
static bool game_mode_boost = false;

static void nvt_apply_game_mode_boost(bool enable)
{
	uint8_t buf[4] = {0};
	int32_t ret;

	if (!bTouchIsAwake)
		return;

	ret = nvt_set_page(ts->mmap->EVENT_BUF_ADDR | EVENT_MAP_HOST_CMD);
	if (ret < 0)
		return;

	/* 0x71: hardware sensitivity level (2 = max, 0 = default) */
	buf[0] = EVENT_MAP_HOST_CMD;
	buf[1] = 0x71;
	buf[2] = enable ? 2 : 0;
	CTP_SPI_WRITE(ts->client, buf, 3);

	NVT_LOG("nvt_test_functions: game_mode_boost=%d applied\n", enable ? 1 : 0);
}

static ssize_t fifo_fast_read_show(struct kobject *kobj, struct kobj_attribute *attr, char *buf)
{
	return scnprintf(buf, PAGE_SIZE, "%d\n", READ_ONCE(fifo_fast_read) ? 1 : 0);
}

static ssize_t fifo_fast_read_store(struct kobject *kobj, struct kobj_attribute *attr, const char *buf, size_t count)
{
	bool val;
	int ret = kstrtobool(buf, &val);
	if (ret)
		return ret;
	WRITE_ONCE(fifo_fast_read, val);
	NVT_LOG("nvt_test_functions: fifo_fast_read=%d\n", val ? 1 : 0);
	return count;
}

static ssize_t game_mode_boost_show(struct kobject *kobj, struct kobj_attribute *attr, char *buf)
{
	return scnprintf(buf, PAGE_SIZE, "%d\n", READ_ONCE(game_mode_boost) ? 1 : 0);
}

static ssize_t game_mode_boost_store(struct kobject *kobj, struct kobj_attribute *attr, const char *buf, size_t count)
{
	bool val;
	int ret = kstrtobool(buf, &val);
	if (ret)
		return ret;
	WRITE_ONCE(game_mode_boost, val);
	if (bTouchIsAwake && ts) {
		mutex_lock(&ts->lock);
		nvt_apply_game_mode_boost(val);
		mutex_unlock(&ts->lock);
	}
	return count;
}

static ssize_t drift_monitor_enable_show(struct kobject *kobj, struct kobj_attribute *attr, char *buf)
{
	return scnprintf(buf, PAGE_SIZE, "%d\n", READ_ONCE(drift_monitor_enable) ? 1 : 0);
}

static ssize_t drift_monitor_enable_store(struct kobject *kobj, struct kobj_attribute *attr, const char *buf, size_t count)
{
	bool val;
	int ret = kstrtobool(buf, &val);
	if (ret)
		return ret;

	WRITE_ONCE(drift_monitor_enable, val);
	if (val) {
		diff_drift_streak = 0;
		if (bTouchIsAwake && nvt_diff_check_wq)
			mod_delayed_work(nvt_diff_check_wq, &nvt_diff_check_work,
					 msecs_to_jiffies(clamp_t(unsigned int, READ_ONCE(delay_after_touch_ms), 50U, 10000U)));
		if (READ_ONCE(debug_logs))
			NVT_LOG("nvt_drift_monitor: enabled via sysfs\n");
	} else {
		if (nvt_diff_check_wq)
			cancel_delayed_work_sync(&nvt_diff_check_work);
		if (READ_ONCE(debug_logs))
			NVT_LOG("nvt_drift_monitor: disabled via sysfs\n");
	}
	return count;
}

static ssize_t debug_logs_show(struct kobject *kobj, struct kobj_attribute *attr, char *buf)
{
	return scnprintf(buf, PAGE_SIZE, "%d\n", READ_ONCE(debug_logs) ? 1 : 0);
}

static ssize_t debug_logs_store(struct kobject *kobj, struct kobj_attribute *attr, const char *buf, size_t count)
{
	bool val;
	int ret = kstrtobool(buf, &val);
	if (ret)
		return ret;
	WRITE_ONCE(debug_logs, val);
	return count;
}

#define NVT_UINT_ATTR(_name, _var, _min, _max) \
static ssize_t _name##_show(struct kobject *kobj, struct kobj_attribute *attr, char *buf) \
{ return scnprintf(buf, PAGE_SIZE, "%u\n", READ_ONCE(_var)); } \
static ssize_t _name##_store(struct kobject *kobj, struct kobj_attribute *attr, const char *buf, size_t count) \
{ unsigned int v; int r = kstrtouint(buf, 0, &v); if (r) return r; WRITE_ONCE(_var, clamp_t(unsigned int, v, _min, _max)); return count; } \
static struct kobj_attribute nvt_attr_##_name = __ATTR(_name, 0644, _name##_show, _name##_store)

#define NVT_INT_ATTR(_name, _var, _min, _max) \
static ssize_t _name##_show(struct kobject *kobj, struct kobj_attribute *attr, char *buf) \
{ return scnprintf(buf, PAGE_SIZE, "%d\n", READ_ONCE(_var)); } \
static ssize_t _name##_store(struct kobject *kobj, struct kobj_attribute *attr, const char *buf, size_t count) \
{ int v; int r = kstrtoint(buf, 0, &v); if (r) return r; WRITE_ONCE(_var, clamp_t(int, v, _min, _max)); return count; } \
static struct kobj_attribute nvt_attr_##_name = __ATTR(_name, 0644, _name##_show, _name##_store)

static struct kobj_attribute nvt_attr_drift_monitor_enable =
	__ATTR(drift_monitor_enable, 0644, drift_monitor_enable_show, drift_monitor_enable_store);
static struct kobj_attribute nvt_attr_debug_logs =
	__ATTR(debug_logs, 0644, debug_logs_show, debug_logs_store);

NVT_UINT_ATTR(spi_flash_speed_x10, spi_flash_speed_x10, 0U, 500U);
NVT_UINT_ATTR(delay_after_touch_ms, delay_after_touch_ms, 50U, 10000U);
NVT_UINT_ATTR(idle_interval_ms, idle_interval_ms, 500U, 60000U);
NVT_INT_ATTR(high_peak_limit, high_peak_limit, 0, 4096);
NVT_INT_ATTR(high_avg_limit, high_avg_limit, 1, 2000);
NVT_INT_ATTR(high_cell_limit, high_cell_limit, 1, 2000);
NVT_INT_ATTR(high_area_percent, high_area_percent, 1, 100);
NVT_INT_ATTR(low_avg_limit, low_avg_limit, -2000, -1);
NVT_INT_ATTR(low_cell_limit, low_cell_limit, -2000, -1);
NVT_INT_ATTR(low_area_percent, low_area_percent, 1, 100);

static struct kobj_attribute nvt_attr_fifo_fast_read =
	__ATTR(fifo_fast_read, 0644, fifo_fast_read_show, fifo_fast_read_store);
static struct kobj_attribute nvt_attr_game_mode_boost =
	__ATTR(game_mode_boost, 0644, game_mode_boost_show, game_mode_boost_store);

static struct attribute *nvt_dm_test_attrs[] = {
	&nvt_attr_fifo_fast_read.attr,
	&nvt_attr_game_mode_boost.attr,
	NULL,
};

static const struct attribute_group nvt_dm_test_attr_group = {
	.attrs = nvt_dm_test_attrs,
};

static struct attribute *nvt_dm_attrs[] = {
	&nvt_attr_spi_flash_speed_x10.attr,
	&nvt_attr_drift_monitor_enable.attr,
	&nvt_attr_debug_logs.attr,
	&nvt_attr_delay_after_touch_ms.attr,
	&nvt_attr_idle_interval_ms.attr,
	&nvt_attr_high_peak_limit.attr,
	&nvt_attr_high_avg_limit.attr,
	&nvt_attr_high_cell_limit.attr,
	&nvt_attr_high_area_percent.attr,
	&nvt_attr_low_avg_limit.attr,
	&nvt_attr_low_cell_limit.attr,
	&nvt_attr_low_area_percent.attr,
	NULL,
};

static const struct attribute_group nvt_dm_attr_group = {
	.attrs = nvt_dm_attrs,
};

#endif
#if NVT_TOUCH_WDT_RECOVERY
static uint8_t recovery_cnt = 0;
static uint8_t spi_err_cnt = 0;
#endif

static void nvt_release_all_fingers(void);

static unsigned int recovery_backoff_ms = 500;
static unsigned long last_fw_recovery_jiffies;
static atomic_t recovery_in_progress = ATOMIC_INIT(0);

static void nvt_hw_reset_pulse(void)
{
#if NVT_TOUCH_SUPPORT_HW_RST
	if (gpio_is_valid(ts->reset_gpio)) {
		gpio_set_value(ts->reset_gpio, 0);
		usleep_range(2000, 2500);
		gpio_set_value(ts->reset_gpio, 1);
		usleep_range(10000, 11000);
		if (gpio_get_value(ts->reset_gpio) == 0)
			NVT_ERR("reset_gpio failed to return high after pulse!\n");
	}
#endif
}

static int nvt_do_fw_recovery(const char *reason, bool verbose)
{
	bool was_irq_enabled;
	int32_t ret = 0;

	if (!bTouchIsAwake)
		return -EAGAIN;

	if (atomic_xchg(&recovery_in_progress, 1))
		return -EBUSY;

	was_irq_enabled = READ_ONCE(ts->irq_enabled);
	if (was_irq_enabled)
		nvt_irq_enable(false);

	mutex_lock(&ts->lock);

	if (!bTouchIsAwake) {
		ret = -EAGAIN;
		goto out_unlock;
	}

	if (time_before(jiffies, last_fw_recovery_jiffies + msecs_to_jiffies(READ_ONCE(recovery_backoff_ms)))) {
		if (verbose)
			NVT_LOG("nvt: %s recovery rate-limited (%ums backoff)\n",
				reason, READ_ONCE(recovery_backoff_ms));
		ret = -EAGAIN;
		goto out_unlock;
	}

	nvt_release_all_fingers();
	nvt_hw_reset_pulse();

	ret = nvt_update_firmware(ts->boot_update_firmware_name);
	if (ret == 0)
		ret = nvt_check_fw_reset_state(RESET_STATE_REK);

	last_fw_recovery_jiffies = jiffies;
	if (ret) {
		recovery_backoff_ms = min(recovery_backoff_ms * 2U, 8000U);
		if (verbose)
			NVT_ERR("nvt: %s firmware recovery failed (%d), next backoff=%ums\n",
				reason, ret, recovery_backoff_ms);
	} else {
		recovery_backoff_ms = 500U;
		if (verbose)
			NVT_LOG("nvt: %s firmware recovery completed\n", reason);
	}

out_unlock:
	if (was_irq_enabled && bTouchIsAwake)
		nvt_irq_enable(true);
	mutex_unlock(&ts->lock);
	atomic_set(&recovery_in_progress, 0);
	return ret;
}

#if NVT_TOUCH_ESD_PROTECT
static atomic_t irq_empty_cnt = ATOMIC_INIT(0);
void nvt_esd_check_enable(uint8_t enable)
{
	/* update interrupt timer */
	irq_timer = jiffies;
	/* clear esd_retry counter, if protect function is enabled */
	esd_retry = enable ? 0 : esd_retry;
	/* enable/disable esd check flag */
	esd_check = enable;
}

static uint8_t nvt_fw_recovery(uint8_t *point_data)
{
	uint8_t i = 0;
	uint8_t detected = true;

	/* check pattern */
	for (i=1 ; i<7 ; i++) {
		if (point_data[i] != 0x77) {
			detected = false;
			break;
		}
	}

	return detected;
}



static void nvt_esd_check_func(struct work_struct *work)
{
	unsigned int timer = jiffies_to_msecs(jiffies - irq_timer);
	int empty_irqs = atomic_xchg(&irq_empty_cnt, 0);
	bool irq_storm = (empty_irqs > 450);
	bool touch_stuck = (timer > NVT_TOUCH_ESD_CHECK_PERIOD) && (atomic_read(&active_fingers) > 0);

	if (esd_check && bTouchIsAwake && ((timer > NVT_TOUCH_ESD_CHECK_PERIOD) || irq_storm)) {
		mutex_lock(&ts->lock);
		if (irq_storm || touch_stuck) {
			NVT_ERR("ESD recovery triggered (timer=%d, storm=%d/%d, touch_stuck=%d, retry=%d)\n",
				timer, irq_storm, empty_irqs, touch_stuck, esd_retry);
			nvt_release_all_fingers();
#if NVT_TOUCH_WDT_RECOVERY
			if (nvt_wdt_recovery_wq && !atomic_xchg(&wdt_recovery_pending, 1))
				queue_work(nvt_wdt_recovery_wq, &nvt_wdt_recovery_work);
#endif
			esd_retry++;
		}
		irq_timer = jiffies;
		mutex_unlock(&ts->lock);
	}

	queue_delayed_work(nvt_esd_check_wq, &nvt_esd_check_work,
			msecs_to_jiffies(NVT_TOUCH_ESD_CHECK_PERIOD));
}
#endif /* #if NVT_TOUCH_ESD_PROTECT */

#if NVT_TOUCH_DIFF_CHECK
#ifndef TEST_MODE_2
#define TEST_MODE_2 0x22
#endif
#ifndef NORMAL_MODE
#define NORMAL_MODE 0x00
#endif
static int32_t nvt_diff_buf[1024];
static uint8_t diff_recovery_fail_cnt = 0;
extern int32_t nvt_change_mode(uint8_t mode);
extern int32_t nvt_get_fw_pipe(void);
extern int32_t nvt_read_mdata(uint32_t xdata_addr, uint32_t xdata_btn_addr);
extern int32_t nvt_get_mdata(int32_t *buf, uint8_t *m_x_num, uint8_t *m_y_num);

/* Returns: 1 = drift detected, 0 = ok, <0 = invalid/error measurement */
static int nvt_check_diff_drift(void)
{
	int total = ts->x_num * ts->y_num;
	int i, pos_cnt = 0, neg_cnt = 0, ret = 0;
	int64_t sum = 0;
	int32_t min_val = INT_MAX, max_val = INT_MIN, avg_val = 0;
	uint8_t x_num = 0, y_num = 0, pipe = 0;
	int p_val = READ_ONCE(high_cell_limit);
	int p_pct = clamp(READ_ONCE(high_area_percent), 1, 100);
	int p_avg = READ_ONCE(high_avg_limit);
	int n_val = READ_ONCE(low_cell_limit);
	int n_pct = clamp(READ_ONCE(low_area_percent), 1, 100);
	int n_avg = READ_ONCE(low_avg_limit);
	int p_peak = READ_ONCE(high_peak_limit);
	bool log_sum = READ_ONCE(debug_logs);
	bool is_drift = false;
	ktime_t t_start = ktime_get(), t_mode_in, t_read_done, t_end;
	s64 elapsed_us = 0, in_us = 0, read_us = 0, out_us = 0;

	if (total <= 0 || total > 1024)
		return -EINVAL;

	if (atomic_read(&recovery_in_progress))
		return -EBUSY;

	{
		uint8_t clr_buf[2] = { EVENT_MAP_HANDSHAKING_or_SUB_CMD_BYTE, 0x00 };
		ret = nvt_set_page(ts->mmap->EVENT_BUF_ADDR | EVENT_MAP_HANDSHAKING_or_SUB_CMD_BYTE);
		if (ret < 0)
			goto out_bus;
		ret = CTP_SPI_WRITE(ts->client, clr_buf, 2);
		if (ret < 0)
			goto out_bus;
		ret = nvt_change_mode(TEST_MODE_2);
		if (ret < 0)
			goto out_bus;
		ret = nvt_check_fw_status_diff();
		if (ret < 0)
			goto out_bus;
	}

	t_mode_in = ktime_get();
	ret = nvt_get_fw_pipe();
	if (ret < 0)
		goto out_bus;
	pipe = (uint8_t)ret;
	ret = (pipe == 0) ? nvt_read_mdata(ts->mmap->DIFF_PIPE0_ADDR, ts->mmap->DIFF_BTN_PIPE0_ADDR)
			  : nvt_read_mdata(ts->mmap->DIFF_PIPE1_ADDR, ts->mmap->DIFF_BTN_PIPE1_ADDR);
	if (ret < 0)
		goto out_bus;

	ret = nvt_get_mdata(nvt_diff_buf, &x_num, &y_num);
	if (ret < 0)
		goto out_bus;

	if ((x_num != ts->x_num) || (y_num != ts->y_num)) {
		if (log_sum)
			NVT_ERR("nvt_drift_monitor: invalid matrix size (%u x %u != %u x %u)\n",
				x_num, y_num, ts->x_num, ts->y_num);
		ret = -EIO;
	}

out_bus:
	t_read_done = ktime_get();
	{
		int cleanup_ret = nvt_change_mode(NORMAL_MODE);
		if (cleanup_ret < 0) {
			NVT_ERR("nvt_drift_monitor: failed to restore NORMAL_MODE (%d)\n", cleanup_ret);
			if (ret >= 0)
				ret = cleanup_ret;
		}
		cleanup_ret = nvt_set_page(ts->mmap->EVENT_BUF_ADDR);
		if (cleanup_ret < 0) {
			NVT_ERR("nvt_drift_monitor: failed to restore EVENT_BUF page (%d)\n", cleanup_ret);
			if (ret >= 0)
				ret = cleanup_ret;
		}
	}
	t_end = ktime_get();
	if (ret < 0)
		return ret;

#if NVT_TOUCH_WDT_RECOVERY
	recovery_cnt = 0;
	spi_err_cnt = 0;
#endif

	for (i = 0; i < total; i++) {
		int32_t v = nvt_diff_buf[i];
		sum += v;
		if (v < min_val)
			min_val = v;
		if (v > max_val)
			max_val = v;
		if (v >= p_val)
			pos_cnt++;
		if (v <= n_val)
			neg_cnt++;
	}

	avg_val = (int32_t)div_s64(sum, total);
	elapsed_us = ktime_us_delta(t_end, t_start);
	in_us = ktime_us_delta(t_mode_in, t_start);
	read_us = ktime_us_delta(t_read_done, t_mode_in);
	out_us = ktime_us_delta(t_end, t_read_done);

	if ((pos_cnt * 100 >= total * p_pct) || (avg_val >= p_avg) ||
	    (neg_cnt * 100 >= total * n_pct) || (avg_val <= n_avg) ||
	    (p_peak > 0 && max_val >= p_peak))
		is_drift = true;

	if (is_drift) {
		diff_drift_streak++;
		if (log_sum)
			NVT_ERR("nvt_drift_monitor: DRIFT DETECTED DIFF[avg=%d, min=%d, max=%d, pos=%d/%d, neg=%d/%d] pipe=%u fw=0x%02X pid=%04X streak=%d took=%lldus(in=%lld,read=%lld,out=%lld) -> recovering\n",
				avg_val, min_val, max_val, pos_cnt, total, neg_cnt, total, pipe, ts->fw_ver, ts->nvt_pid, diff_drift_streak, elapsed_us, in_us, read_us, out_us);
		return 1;
	}

	if (log_sum)
		NVT_LOG("nvt_drift_monitor: ok DIFF[avg=%d, min=%d, max=%d, pos=%d/%d, neg=%d/%d] pipe=%u took=%lldus(in=%lld,read=%lld,out=%lld)\n",
			avg_val, min_val, max_val, pos_cnt, total, neg_cnt, total, pipe, elapsed_us, in_us, read_us, out_us);
	diff_drift_streak = 0;
	return 0;
}

static void nvt_diff_check_func(struct work_struct *work)
{
	unsigned long next_delay = msecs_to_jiffies(clamp_t(unsigned int, READ_ONCE(idle_interval_ms), 500, 60000));
	int status = 0;
	bool log_sum = READ_ONCE(debug_logs);

	if (!bTouchIsAwake || !READ_ONCE(drift_monitor_enable))
		return;

	if (atomic_read(&active_fingers) > 0) {
		queue_delayed_work(nvt_diff_check_wq, &nvt_diff_check_work, msecs_to_jiffies(200));
		return;
	}

	mutex_lock(&ts->lock);
	if (bTouchIsAwake && READ_ONCE(drift_monitor_enable) && (atomic_read(&active_fingers) == 0))
		status = nvt_check_diff_drift();
	mutex_unlock(&ts->lock);

	if (status == -EINTR || status == -EBUSY) {
		next_delay = msecs_to_jiffies(clamp_t(unsigned int, READ_ONCE(delay_after_touch_ms), 50U, 10000U));
	} else if (status < 0) {
		if (log_sum)
			NVT_ERR("nvt_drift_monitor: measurement invalid (%d), skipping recovery\n", status);
		next_delay = msecs_to_jiffies(2000);
	} else if (status > 0) {
		int rec_ret = nvt_do_fw_recovery("DIFF", log_sum);
		if (rec_ret == 0)
			diff_recovery_fail_cnt = 0;

		if (rec_ret != 0 && rec_ret != -EBUSY && rec_ret != -EAGAIN) {
			if (diff_recovery_fail_cnt < 2) {
				diff_recovery_fail_cnt++;
				next_delay = msecs_to_jiffies(1000);
			} else {
				if (log_sum)
					NVT_ERR("nvt_drift_monitor: recovery failed after retries, backing off\n");
				diff_recovery_fail_cnt = 0;
				next_delay = msecs_to_jiffies(clamp_t(unsigned int, READ_ONCE(idle_interval_ms), 500, 60000));
			}
		} else {
			if (diff_drift_streak <= 5) {
				next_delay = msecs_to_jiffies(1000);
			} else {
				if (log_sum)
					NVT_ERR("nvt_drift_monitor: touch is going crazy (streak=%u), falling back to idle interval\n",
						diff_drift_streak);
				next_delay = msecs_to_jiffies(clamp_t(unsigned int, READ_ONCE(idle_interval_ms), 500, 60000));
			}
		}
	}

	if (bTouchIsAwake && READ_ONCE(drift_monitor_enable) && nvt_diff_check_wq)
		queue_delayed_work(nvt_diff_check_wq, &nvt_diff_check_work, next_delay);
}
#endif /* #if NVT_TOUCH_DIFF_CHECK */

#if NVT_TOUCH_WDT_RECOVERY
static void nvt_wdt_recovery_work_func(struct work_struct *work)
{
	nvt_do_fw_recovery("WDT", true);
	atomic_set(&wdt_recovery_pending, 0);
}

static uint8_t nvt_wdt_fw_recovery(uint8_t *point_data)
{
	uint32_t recovery_cnt_max = 2;
	uint8_t recovery_enable = false;
	uint8_t i = 0;

	recovery_cnt++;

	/* check pattern */
	for (i = 1; i < 7; i++) {
		if ((point_data[i] != 0xFD) && (point_data[i] != 0xFE)) {
			recovery_cnt = 0;
			break;
		}
	}

	if (recovery_cnt == 1)
		nvt_release_all_fingers();

	if (recovery_cnt > recovery_cnt_max) {
		recovery_enable = true;
		recovery_cnt = 0;
	}

	return recovery_enable;
}
#endif /* #if NVT_TOUCH_WDT_RECOVERY */

static void nvt_release_all_fingers(void)
{
	int i;

#if MT_PROTOCOL_B
	for (i = 0; i < ts->max_touch_num; i++) {
		input_mt_slot(ts->input_dev, i);
		input_report_abs(ts->input_dev, ABS_MT_TOUCH_MAJOR, 0);
		input_report_abs(ts->input_dev, ABS_MT_PRESSURE, 0);
		input_mt_report_slot_state(ts->input_dev, MT_TOOL_FINGER, false);
	}
#else
	input_mt_sync(ts->input_dev);
#endif
	input_report_key(ts->input_dev, BTN_TOUCH, 0);
	input_sync(ts->input_dev);
	atomic_set(&active_fingers, 0);
}

#define POINT_DATA_LEN 65
/*******************************************************
Description:
	Novatek touchscreen work function.

return:
	n.a.
*******************************************************/
atomic_t touch_irq_pending = ATOMIC_INIT(0);

bool nvt_touch_irq_asserted(void)
{
	return gpio_is_valid(ts->irq_gpio) && (gpio_get_value(ts->irq_gpio) == 0);
}

static irqreturn_t nvt_ts_work_func(int irq, void *data)
{
	int32_t ret = -1;
	uint8_t point_data[POINT_DATA_LEN + 1 + DUMMY_BYTES] = {0};
	uint32_t position = 0;
	uint32_t input_x = 0;
	uint32_t input_y = 0;
	uint8_t input_id = 0;
#if MT_PROTOCOL_B
	uint8_t press_id[TOUCH_MAX_FINGER_NUM] = {0};
#endif /* MT_PROTOCOL_B */
	int32_t i = 0;
	int32_t finger_cnt = 0;

#if WAKEUP_GESTURE
#ifdef CONFIG_PM
	if (ts->dev_pm_suspend && ts->is_gesture_mode) {
		ret = wait_for_completion_timeout(&ts->dev_pm_suspend_completion, msecs_to_jiffies(700));
		if (!ret) {
			NVT_ERR("system(spi bus) can't finished resuming procedure, skip it");
			return IRQ_HANDLED;
		}
	}
#endif
#endif

	mutex_lock(&ts->lock);
	atomic_set(&touch_irq_pending, 0);

	if (unlikely(READ_ONCE(fifo_fast_read)) && likely(bTouchIsAwake)) {
		/* 20 bytes = 1 addr + 3 finger slots (18B) + 4th slot header byte (fits in 32B HW FIFO) */
		ret = nvt_ts_read_touch_packet(ts->client, point_data, 20);
		if (likely(ret == 0)) {
			uint8_t id0 = point_data[1] >> 3;
			/* Fallback to full 66B DMA read if 4th+ finger present or special WDT/ESD code */
			if (unlikely(point_data[19] != 0 || id0 == 0x1F || point_data[1] == 0x77 ||
				     point_data[2] == 0xFF || point_data[3] == 0xFF || point_data[4] == 0xFF || point_data[5] == 0xFF)) {
				memset(point_data, 0, sizeof(point_data));
				ret = nvt_ts_read_touch_packet(ts->client, point_data, POINT_DATA_LEN + 1);
			}
		}
	} else {
		ret = nvt_ts_read_touch_packet(ts->client, point_data, POINT_DATA_LEN + 1);
	}
	if (unlikely(ret < 0)) {
		NVT_ERR("CTP_SPI_READ failed.(%d)\n", ret);
#if NVT_TOUCH_WDT_RECOVERY
		if (++spi_err_cnt >= 3) {
			spi_err_cnt = 0;
			nvt_release_all_fingers();
			NVT_ERR("SPI consecutive errors, scheduling async recovery\n");
			if (nvt_wdt_recovery_wq && !atomic_xchg(&wdt_recovery_pending, 1))
				queue_work(nvt_wdt_recovery_wq, &nvt_wdt_recovery_work);
		}
#endif
		goto XFER_ERROR;
	}
#if NVT_TOUCH_WDT_RECOVERY
	spi_err_cnt = 0;
#endif

#if NVT_TOUCH_WDT_RECOVERY
	/* Recover only after the controller reports the WDT pattern. */
	if (nvt_wdt_fw_recovery(point_data)) {
		NVT_ERR("WDT pattern detected, scheduling async recovery\n");
		nvt_release_all_fingers();
		if (nvt_wdt_recovery_wq && !atomic_xchg(&wdt_recovery_pending, 1))
			queue_work(nvt_wdt_recovery_wq, &nvt_wdt_recovery_work);
		goto XFER_ERROR;
	}
#endif /* #if NVT_TOUCH_WDT_RECOVERY */

#if NVT_TOUCH_ESD_PROTECT
	/* ESD protect by FW handshake (0x77) */
	if (nvt_fw_recovery(point_data)) {
		NVT_ERR("ESD 0x77 handshake detected, scheduling async recovery\n");
		nvt_release_all_fingers();
		nvt_esd_check_enable(true);
#if NVT_TOUCH_WDT_RECOVERY
		if (nvt_wdt_recovery_wq && !atomic_xchg(&wdt_recovery_pending, 1))
			queue_work(nvt_wdt_recovery_wq, &nvt_wdt_recovery_work);
#endif
		goto XFER_ERROR;
	}
#endif /* #if NVT_TOUCH_ESD_PROTECT */

#if WAKEUP_GESTURE
	if (unlikely(bTouchIsAwake == 0)) {
		input_id = (uint8_t)(point_data[1] >> 3);
		nvt_ts_wakeup_gesture_report(input_id, point_data);
		mutex_unlock(&ts->lock);
		return IRQ_HANDLED;
	}
#endif

	for (i = 0; i < ts->max_touch_num; i++) {
		position = 1 + 6 * i;
		input_id = (uint8_t) (point_data[position] >> 3);

		if ((input_id == 0) || (input_id > ts->max_touch_num))
			continue;

		if (likely(((point_data[position] & 0x07) == 0x01) || ((point_data[position] & 0x07) == 0x02))) {	//finger down (enter & moving)
#if NVT_TOUCH_ESD_PROTECT
			/* update interrupt timer */
			irq_timer = jiffies;
#endif /* #if NVT_TOUCH_ESD_PROTECT */
			input_x = (uint32_t) (point_data[position + 1] << 4) + (uint32_t) (point_data[position + 3] >> 4);
			input_y = (uint32_t) (point_data[position + 2] << 4) + (uint32_t) (point_data[position + 3] & 0x0F);

#if MT_PROTOCOL_B
			press_id[input_id - 1] = 1;
			input_mt_slot(ts->input_dev, input_id - 1);
			input_mt_report_slot_state(ts->input_dev, MT_TOOL_FINGER, true);
#else /* MT_PROTOCOL_B */
			input_report_abs(ts->input_dev, ABS_MT_TRACKING_ID, input_id - 1);
			input_report_key(ts->input_dev, BTN_TOUCH, 1);
#endif /* MT_PROTOCOL_B */

			input_report_abs(ts->input_dev, ABS_MT_POSITION_X, input_x);
			input_report_abs(ts->input_dev, ABS_MT_POSITION_Y, input_y);
			input_report_abs(ts->input_dev, ABS_MT_PRESSURE, TOUCH_FORCE_NUM);

#if !(MT_PROTOCOL_B) /* MT_PROTOCOL_B */
			input_mt_sync(ts->input_dev);
#endif /* MT_PROTOCOL_B */

			finger_cnt++;
		}
	}

#if MT_PROTOCOL_B
	for (i = 0; i < ts->max_touch_num; i++) {
		if (likely(press_id[i] != 1)) {
			input_mt_slot(ts->input_dev, i);
			input_report_abs(ts->input_dev, ABS_MT_PRESSURE, 0);
			input_mt_report_slot_state(ts->input_dev, MT_TOOL_FINGER, false);
		}
	}

	input_report_key(ts->input_dev, BTN_TOUCH, (finger_cnt > 0));
#else /* MT_PROTOCOL_B */
	if (finger_cnt == 0) {
		input_report_key(ts->input_dev, BTN_TOUCH, 0);
		input_mt_sync(ts->input_dev);
	}
#endif /* MT_PROTOCOL_B */

	{
		int prev_fingers = atomic_xchg(&active_fingers, finger_cnt);
#if NVT_TOUCH_DIFF_CHECK
		if (nvt_diff_check_wq) {
			if (prev_fingers == 0 && finger_cnt > 0) {
				cancel_delayed_work(&nvt_diff_check_work);
			} else if (prev_fingers > 0 && finger_cnt == 0 &&
				   bTouchIsAwake && READ_ONCE(drift_monitor_enable)) {
				unsigned int rdelay = clamp_t(unsigned int, READ_ONCE(delay_after_touch_ms), 50, 10000);
				mod_delayed_work(nvt_diff_check_wq, &nvt_diff_check_work, msecs_to_jiffies(rdelay));
			}
		}
#endif
	}
#if NVT_TOUCH_ESD_PROTECT
	if (finger_cnt > 0)
		atomic_set(&irq_empty_cnt, 0);
	else
		atomic_inc(&irq_empty_cnt);
#endif

#if TOUCH_KEY_NUM > 0
	if (point_data[61] == 0xF8) {
#if NVT_TOUCH_ESD_PROTECT
		/* update interrupt timer */
		irq_timer = jiffies;
#endif /* #if NVT_TOUCH_ESD_PROTECT */
		for (i = 0; i < ts->max_button_num; i++) {
			input_report_key(ts->input_dev, touch_key_array[i], ((point_data[62] >> i) & 0x01));
		}
	} else {
		for (i = 0; i < ts->max_button_num; i++) {
			input_report_key(ts->input_dev, touch_key_array[i], 0);
		}
	}
#endif

	input_sync(ts->input_dev);

XFER_ERROR:

	mutex_unlock(&ts->lock);

	return IRQ_HANDLED;
}


/*******************************************************
Description:
	Novatek touchscreen check chip version trim function.

return:
	Executive outcomes. 0---NVT IC. -1---not NVT IC.
*******************************************************/
static int8_t nvt_ts_check_chip_ver_trim(void)
{
	uint8_t buf[8] = {0};
	int32_t retry = 0;
	int32_t list = 0;
	int32_t i = 0;
	int32_t found_nvt_chip = 0;
	int32_t ret = -1;

	//---Check for 5 times---
	for (retry = 5; retry > 0; retry--) {

		nvt_bootloader_reset();

		//---set xdata index to 0x1F64E---
		nvt_set_page(0x1F64E);

		buf[0] = 0x4E;
		buf[1] = 0x00;
		buf[2] = 0x00;
		buf[3] = 0x00;
		buf[4] = 0x00;
		buf[5] = 0x00;
		buf[6] = 0x00;
		CTP_SPI_READ(ts->client, buf, 7);
		NVT_LOG("buf[1]=0x%02X, buf[2]=0x%02X, buf[3]=0x%02X, buf[4]=0x%02X, buf[5]=0x%02X, buf[6]=0x%02X\n",
			buf[1], buf[2], buf[3], buf[4], buf[5], buf[6]);

		// compare read chip id on supported list
		for (list = 0; list < (sizeof(trim_id_table) / sizeof(struct nvt_ts_trim_id_table)); list++) {
			found_nvt_chip = 0;

			// compare each byte
			for (i = 0; i < NVT_ID_BYTE_MAX; i++) {
				if (trim_id_table[list].mask[i]) {
					if (buf[i + 1] != trim_id_table[list].id[i])
						break;
				}
			}

			if (i == NVT_ID_BYTE_MAX) {
				found_nvt_chip = 1;
			}

			if (found_nvt_chip) {
				NVT_LOG("This is NVT touch IC\n");
				ts->mmap = trim_id_table[list].mmap;
				ts->carrier_system = trim_id_table[list].hwinfo->carrier_system;
				ts->hw_crc = trim_id_table[list].hwinfo->hw_crc;
				ret = 0;
				goto out;
			} else {
				ts->mmap = NULL;
				ret = -1;
			}
		}

		usleep_range(10000, 11000);
	}

out:
	return ret;
}

#if WAKEUP_GESTURE
/*******************************************************
Description:
	Novatek touchscreen driver get regulator function.

return:
	Executive outcomes. 0---succeed. negative---failed
*******************************************************/
static int32_t nvt_ts_get_regulator(bool get)
{
	int32_t ret = 0;

	NVT_LOG("get/put regulator : %d \n", get);

	if (!get) {
		goto put_regulator;
	}

	ts->pwr_vdd = regulator_get(&ts->client->dev, "touch_vddio");
	if (IS_ERR_OR_NULL(ts->pwr_vdd)) {
		ret = PTR_ERR(ts->pwr_vdd);
		NVT_ERR("Failed to get vdd regulator");
		goto put_regulator;
	} else {
        if (regulator_count_voltages(ts->pwr_vdd) > 0) {
            ret = regulator_set_voltage(ts->pwr_vdd,
                                        1800000,
                                        1800000);
            if (ret) {
                NVT_ERR("vddio regulator set_vtg failed,ret=%d", ret);
                goto put_regulator;
            }
        }
	}

	ts->pwr_lab = regulator_get(&ts->client->dev, "touch_lab");
	if (IS_ERR_OR_NULL(ts->pwr_lab)) {
		ret = PTR_ERR(ts->pwr_lab);
		NVT_ERR("Failed to get lab regulator");
		goto put_regulator;
	}

	ts->pwr_ibb = regulator_get(&ts->client->dev, "touch_ibb");
	if (IS_ERR_OR_NULL(ts->pwr_ibb)) {
		ret = PTR_ERR(ts->pwr_ibb);
		NVT_ERR("Failed to get ibb regulator");
		goto put_regulator;
	}

	return 0;

put_regulator:
	if (ts->pwr_vdd) {
		regulator_put(ts->pwr_vdd);
		ts->pwr_vdd = NULL;
	}

	if (ts->pwr_lab) {
		regulator_put(ts->pwr_lab);
		ts->pwr_lab = NULL;
	}

	if (ts->pwr_ibb) {
		regulator_put(ts->pwr_ibb);
		ts->pwr_ibb = NULL;
	}

	return ret;
}

/*******************************************************
Description:
	Novatek touchscreen driver enable regulator function.

return:
	Executive outcomes. 0---succeed. negative---failed
*******************************************************/
static int32_t nvt_ts_enable_regulator(bool en)
{
	static bool status = false;
	int32_t ret = 0;

	if (status == en) {
		NVT_LOG("Already %s touch regulator", en?"enable":"disable");
		return 0;
	}
	status = en;
	NVT_LOG("%s touch regulator", en?"enable":"disable");

	if (!en) {
		goto disable_ibb_regulator;
	}

	if (ts->pwr_vdd) {
		ret = regulator_enable(ts->pwr_vdd);
		if (ret < 0) {
			NVT_ERR("Failed to enable vdd regulator");
			goto exit;
		}
	}

	if (ts->pwr_lab) {
		ret = regulator_enable(ts->pwr_lab);
		if (ret < 0) {
			NVT_ERR("Failed to enable lab regulator");
			goto disable_vdd_regulator;
		}
	}

	if (ts->pwr_ibb) {
		ret = regulator_enable(ts->pwr_ibb);
		if (ret < 0) {
			NVT_ERR("Failed to enable ibb regulator");
			goto disable_lab_regulator;
		}
	}

	return 0;

disable_ibb_regulator:
	if (ts->pwr_ibb)
		regulator_disable(ts->pwr_ibb);

disable_lab_regulator:
	if (ts->pwr_lab)
		regulator_disable(ts->pwr_lab);

disable_vdd_regulator:
	if (ts->pwr_vdd)
		regulator_disable(ts->pwr_vdd);

exit:
	return ret;
}
#endif

#if LCT_TP_WORK_EN
static void nvt_ts_release_all_finger(void)
{
	struct input_dev *input_dev = ts->input_dev;
#if MT_PROTOCOL_B
	u32 finger_count = 0;
	u32 max_touches = ts->max_touch_num;
#endif

	mutex_lock(&ts->lock);
#if MT_PROTOCOL_B
	for (finger_count = 0; finger_count < max_touches; finger_count++) {
		input_mt_slot(input_dev, finger_count);
		input_mt_report_slot_state(input_dev, MT_TOOL_FINGER, false);
	}
#else
	input_mt_sync(input_dev);
#endif
	input_report_key(input_dev, BTN_TOUCH, 0);
	input_sync(input_dev);
	mutex_unlock(&ts->lock);
	NVT_LOG("release all finger\n");
}

int lct_nvt_tp_work_callback(bool en)
{
	nvt_irq_enable(en);
	if (!en) nvt_ts_release_all_finger();
	set_lct_tp_work_status(en);
	NVT_LOG("%s Touchpad\n", en?"Enable":"Disable");
	return 0;
}
#endif

#if LCT_TP_GRIP_AREA_EN
static int lct_tp_get_screen_angle_callback(void)
{
	uint8_t tmp[8] = {0};
	int32_t ret = -EIO;
	uint8_t edge_reject_switch;

	if (!bTouchIsAwake) {
		NVT_ERR("tp is suspended\n");
		return ret;
	}

	NVT_LOG("++\n");

	mutex_lock(&ts->lock);

	msleep(35);

	//--set xdata index to EVENT_BUF_ADDR ---
	ret = nvt_set_page(ts->mmap->EVENT_BUF_ADDR | EVENT_MAP_HOST_CMD);
	if (ret < 0) {
		NVT_ERR("Set event buffer index fail!\n");
		goto out;
	}

	tmp[0] = 0x5C;
	tmp[1] = 0x00;
	ret = CTP_SPI_READ(ts->client, tmp, 2);
	if (ret < 0) {
		NVT_ERR("Read edge reject switch status fail!\n");
		goto out;
	}

	edge_reject_switch = ((tmp[1] >> 5) & 0x03);
	switch (edge_reject_switch) {
	case 1: ret = 0; break;
	case 2: ret = 270; break;
	case 3: ret = 90; break;
	default: break;
	}
	NVT_LOG("edge_reject_switch = %d, angle = %d\n", edge_reject_switch, ret);

out:
	mutex_unlock(&ts->lock);
	NVT_LOG("--\n");
	return ret;
}

static int lct_tp_set_screen_angle_callback(int angle)
{
	uint8_t tmp[3];
	int ret = -EIO;

	if (!bTouchIsAwake) {
		NVT_ERR("tp is suspended\n");
		return ret;
	}

	NVT_LOG("++\n");

	mutex_lock(&ts->lock);

	//--set xdata index to EVENT_BUF_ADDR ---
	ret = nvt_set_page(ts->mmap->EVENT_BUF_ADDR | EVENT_MAP_HOST_CMD);
	if (ret < 0) {
		NVT_ERR("Set event buffer index fail!\n");
		goto out;
	}

	tmp[0] = EVENT_MAP_HOST_CMD;
	if (angle == 90) {
		tmp[1] = 0xBC;
	} else if (angle == 270) {
		tmp[1] = 0xBB;
	} else {
		tmp[1] = 0xBA;
	}
	ret = CTP_SPI_WRITE(ts->client, tmp, 2);
	if (ret < 0) {
		NVT_LOG("i2c read error!\n");
		goto out;
	}
	ret = 0;

out:
	mutex_unlock(&ts->lock);
	NVT_LOG("--\n");
	return ret;
}
#endif

/*******************************************************
Description:
	Novatek touchscreen driver probe function.

return:
	Executive outcomes. 0---succeed. negative---failed
*******************************************************/
static int32_t nvt_ts_probe(struct spi_device *client)
{
	int32_t ret = 0;
#if ((TOUCH_KEY_NUM > 0) || WAKEUP_GESTURE)
	int32_t retry = 0;
#endif

	NVT_LOG("start\n");

	spi_geni_master_dev = NULL;

	ts = kzalloc(sizeof(struct nvt_ts_data), GFP_KERNEL);
	if (IS_ERR_OR_NULL(ts)) {
		NVT_ERR("failed to allocated memory for nvt ts data\n");
		return -ENOMEM;
	}

	ts->xbuf = (uint8_t *)kzalloc((NVT_TRANSFER_LEN+1), GFP_KERNEL);
	if(IS_ERR_OR_NULL(ts->xbuf)) {
		NVT_ERR("kzalloc for xbuf failed!\n");
		if (ts) {
			kfree(ts);
			ts = NULL;
		}
		return -ENOMEM;
	}

#ifdef CHECK_TOUCH_VENDOR
	ts->touch_vendor_id = touch_vendor_id;
	switch(ts->touch_vendor_id) {
	case TP_VENDOR_DJN:
		memcpy(ts->boot_update_firmware_name, BOOT_UPDATE_DJN_FIRMWARE_NAME, sizeof(BOOT_UPDATE_DJN_FIRMWARE_NAME));
		memcpy(ts->mp_update_firmware_name, MP_UPDATE_DJN_FIRMWARE_NAME, sizeof(MP_UPDATE_DJN_FIRMWARE_NAME));
		break;

	case TP_VENDOR_HLT:
		memcpy(ts->boot_update_firmware_name, BOOT_UPDATE_HLT_FIRMWARE_NAME, sizeof(BOOT_UPDATE_HLT_FIRMWARE_NAME));
		memcpy(ts->mp_update_firmware_name, MP_UPDATE_HLT_FIRMWARE_NAME, sizeof(MP_UPDATE_HLT_FIRMWARE_NAME));
		break;

	case TP_VENDOR_EBBG:
		memcpy(ts->boot_update_firmware_name, BOOT_UPDATE_EBBG_FIRMWARE_NAME, sizeof(BOOT_UPDATE_EBBG_FIRMWARE_NAME));
		memcpy(ts->mp_update_firmware_name, MP_UPDATE_EBBG_FIRMWARE_NAME, sizeof(MP_UPDATE_EBBG_FIRMWARE_NAME));
		break;
	case TP_VENDOR_XNL:
		memcpy(ts->boot_update_firmware_name, BOOT_UPDATE_XNL_FIRMWARE_NAME, sizeof(BOOT_UPDATE_XNL_FIRMWARE_NAME));
		break;



	default:
		goto err_vendor_check;
	}
#else
	memcpy(ts->boot_update_firmware_name, BOOT_UPDATE_FIRMWARE_NAME, sizeof(BOOT_UPDATE_FIRMWARE_NAME));
	memcpy(ts->mp_update_firmware_name, MP_UPDATE_FIRMWARE_NAME, sizeof(MP_UPDATE_FIRMWARE_NAME));
#endif

	ts->client = client;
	spi_set_drvdata(client, ts);

	//---prepare for spi parameter---
	if (ts->client->master->flags & SPI_MASTER_HALF_DUPLEX) {
		NVT_ERR("Full duplex not supported by master\n");
		ret = -EIO;
		goto err_ckeck_full_duplex;
	}
	ts->client->bits_per_word = 8;
	ts->client->mode = SPI_MODE_0;

#ifdef CONFIG_MTK_SPI
    /* old usage of MTK spi API */
    memcpy(&ts->spi_ctrl, &spi_ctrdata, sizeof(struct mt_chip_conf));
    ts->client->controller_data = (void *)&ts->spi_ctrl;
#endif

#ifdef CONFIG_SPI_MT65XX
    /* new usage of MTK spi API */
    memcpy(&ts->spi_ctrl, &spi_ctrdata, sizeof(struct mtk_chip_config));
    ts->client->controller_data = (void *)&ts->spi_ctrl;
#endif
	if (ts->client->max_speed_hz < 10000000) {
		u32 dts_speed_hz = ts->client->max_speed_hz;
		ts->client->max_speed_hz = 10000000;
		ret = spi_setup(ts->client);
		if (ret < 0) {
			ts->client->max_speed_hz = dts_speed_hz;
			ret = spi_setup(ts->client);
		}
	} else {
		ret = spi_setup(ts->client);
	}
	if (ret < 0) {
		NVT_ERR("Failed to perform SPI setup\n");
		goto err_spi_setup;
	}
	NVT_LOG("mode=%d, max_speed_hz=%d\n", ts->client->mode, ts->client->max_speed_hz);

	//---parse dts---
	ret = nvt_parse_dt(&client->dev);
	if (ret) {
		NVT_ERR("device-tree parsing failed (%d)\n", ret);
		goto err_spi_setup;
	}

	//---config regulator---
#if WAKEUP_GESTURE
	ret = nvt_ts_get_regulator(true);
	if (ret < 0) {
		NVT_ERR("Failed to get register\n");
		goto err_get_regulator;
	}

	ret = nvt_ts_enable_regulator(false);//default disable regulator
	if (ret < 0) {
		NVT_ERR("Failed to enable regulator\n");
		goto err_enable_regulator;
	}
#endif

	//---request and config GPIOs---
	ret = nvt_gpio_config(ts);
	if (ret) {
		NVT_ERR("gpio config error!\n");
		goto err_gpio_config_failed;
	}

	mutex_init(&ts->lock);
	mutex_init(&ts->xbuf_lock);
	mutex_init(&ts->reg_lock);

	//---eng reset before TP_RESX high
	nvt_eng_reset();

#if NVT_TOUCH_SUPPORT_HW_RST
	gpio_set_value(ts->reset_gpio, 0);
	usleep_range(1000, 1200);
	gpio_set_value(ts->reset_gpio, 1);
	usleep_range(10000, 11000);
#endif

	// need 10ms delay after POR(power on reset)
	usleep_range(10000, 11000);

	//---check chip version trim---
	ret = nvt_ts_check_chip_ver_trim();
	if (ret) {
		NVT_ERR("chip is not identified\n");
		ret = -EINVAL;
		goto err_chipvertrim_failed;
	}

	ts->abs_x_max = TOUCH_DEFAULT_MAX_WIDTH;
	ts->abs_y_max = TOUCH_DEFAULT_MAX_HEIGHT;

	//---allocate input device---
	ts->input_dev = input_allocate_device();
	if (ts->input_dev == NULL) {
		NVT_ERR("allocate input device failed\n");
		ret = -ENOMEM;
		goto err_input_dev_alloc_failed;
	}

	ts->max_touch_num = TOUCH_MAX_FINGER_NUM;

#if TOUCH_KEY_NUM > 0
	ts->max_button_num = TOUCH_KEY_NUM;
#endif

	ts->int_trigger_type = INT_TRIGGER_TYPE;


	//---set input device info.---
	ts->input_dev->evbit[0] = BIT_MASK(EV_SYN) | BIT_MASK(EV_KEY) | BIT_MASK(EV_ABS) ;
	ts->input_dev->keybit[BIT_WORD(BTN_TOUCH)] = BIT_MASK(BTN_TOUCH);
	ts->input_dev->propbit[0] = BIT(INPUT_PROP_DIRECT);

#if MT_PROTOCOL_B
	input_mt_init_slots(ts->input_dev, ts->max_touch_num, INPUT_MT_DIRECT | INPUT_MT_DROP_UNUSED);
#endif

	input_set_abs_params(ts->input_dev, ABS_MT_PRESSURE, 0, TOUCH_FORCE_NUM, 0, 0);    //pressure = TOUCH_FORCE_NUM

#if TOUCH_MAX_FINGER_NUM > 1
	input_set_abs_params(ts->input_dev, ABS_MT_TOUCH_MAJOR, 0, 255, 0, 0);    //area = 255

	input_set_abs_params(ts->input_dev, ABS_MT_POSITION_X, 0, ts->abs_x_max - 1, 0, 0);
	input_set_abs_params(ts->input_dev, ABS_MT_POSITION_Y, 0, ts->abs_y_max - 1, 0, 0);
#if MT_PROTOCOL_B
	// no need to set ABS_MT_TRACKING_ID, input_mt_init_slots() already set it
#else
	input_set_abs_params(ts->input_dev, ABS_MT_TRACKING_ID, 0, ts->max_touch_num, 0, 0);
#endif //MT_PROTOCOL_B
#endif //TOUCH_MAX_FINGER_NUM > 1

#if TOUCH_KEY_NUM > 0
	for (retry = 0; retry < ts->max_button_num; retry++) {
		input_set_capability(ts->input_dev, EV_KEY, touch_key_array[retry]);
	}
#endif

#if WAKEUP_GESTURE
	ts->input_dev->event =nvt_gesture_switch;
	for (retry = 0; retry < ARRAY_SIZE(gesture_key_array); retry++) {
		input_set_capability(ts->input_dev, EV_KEY, gesture_key_array[retry]);
	}
#endif

	strlcpy(ts->phys, "input/ts", sizeof(ts->phys));
	ts->input_dev->name = NVT_TS_NAME;
	ts->input_dev->phys = ts->phys;
	ts->input_dev->id.bustype = BUS_SPI;

	//---register input device---
	ret = input_register_device(ts->input_dev);
	if (ret) {
		NVT_ERR("register input device (%s) failed. ret=%d\n", ts->input_dev->name, ret);
		goto err_input_register_device_failed;
	}

	//---set int-pin & request irq---
	client->irq = gpio_to_irq(ts->irq_gpio);
	if (client->irq) {
		NVT_LOG("int_trigger_type=%d\n", ts->int_trigger_type);
		ts->irq_enabled = true;
		ret = request_threaded_irq(client->irq, NULL, nvt_ts_work_func,
				ts->int_trigger_type | IRQF_ONESHOT, NVT_SPI_NAME, ts);
		if (ret != 0) {
			NVT_ERR("request irq failed. ret=%d\n", ret);
			goto err_int_request_failed;
		} else {
			nvt_irq_enable(false);
			NVT_LOG("request irq %d succeed\n", client->irq);
		}
	}

#if WAKEUP_GESTURE
	device_init_wakeup(&ts->input_dev->dev, 1);
#endif

#if BOOT_UPDATE_FIRMWARE
	nvt_fwu_wq = alloc_workqueue("nvt_fwu_wq", WQ_UNBOUND | WQ_MEM_RECLAIM, 1);
	if (!nvt_fwu_wq) {
		NVT_ERR("nvt_fwu_wq create workqueue failed\n");
		ret = -ENOMEM;
		goto err_create_nvt_fwu_wq_failed;
	}
	INIT_DELAYED_WORK(&ts->nvt_fwu_work, Boot_Update_Firmware);
	// please make sure boot update start after display reset(RESX) sequence
	queue_delayed_work(nvt_fwu_wq, &ts->nvt_fwu_work, msecs_to_jiffies(5000));
#endif

	NVT_LOG("NVT_TOUCH_ESD_PROTECT is %d, NVT_TOUCH_DIFF_CHECK is %d\n", NVT_TOUCH_ESD_PROTECT, NVT_TOUCH_DIFF_CHECK);
#if NVT_TOUCH_DIFF_CHECK
	{
		struct kobject *builtin_mod = kset_find_obj(module_kset, KBUILD_MODNAME);
		struct kobject *mod_parent = builtin_mod ? builtin_mod->parent : kernel_kobj;
		nvt_dm_mod_kobj = kobject_create_and_add("nvt_drift_monitor", mod_parent);
		if (builtin_mod)
			kobject_put(builtin_mod);
	}
	if (nvt_dm_mod_kobj) {
		nvt_dm_params_kobj = kobject_create_and_add("parameters", nvt_dm_mod_kobj);
		if (nvt_dm_params_kobj) {
			if (sysfs_create_group(nvt_dm_params_kobj, &nvt_dm_attr_group)) {
				kobject_put(nvt_dm_params_kobj);
				nvt_dm_params_kobj = NULL;
			} else {
				nvt_dm_test_kobj = kobject_create_and_add("test_functions", nvt_dm_params_kobj);
				if (nvt_dm_test_kobj && sysfs_create_group(nvt_dm_test_kobj, &nvt_dm_test_attr_group)) {
					kobject_put(nvt_dm_test_kobj);
					nvt_dm_test_kobj = NULL;
				}
			}
		}
	}
	INIT_DELAYED_WORK(&nvt_diff_check_work, nvt_diff_check_func);
	nvt_diff_check_wq = alloc_workqueue("nvt_diff_check_wq", WQ_MEM_RECLAIM, 1);
	if (nvt_diff_check_wq && READ_ONCE(drift_monitor_enable))
		queue_delayed_work(nvt_diff_check_wq, &nvt_diff_check_work, msecs_to_jiffies(1000));
#endif
#if NVT_TOUCH_ESD_PROTECT
	INIT_DELAYED_WORK(&nvt_esd_check_work, nvt_esd_check_func);
	nvt_esd_check_wq = alloc_workqueue("nvt_esd_check_wq", WQ_MEM_RECLAIM, 1);
	if (!nvt_esd_check_wq) {
		NVT_ERR("nvt_esd_check_wq create workqueue failed\n");
		ret = -ENOMEM;
		goto err_create_nvt_esd_check_wq_failed;
	}
	nvt_esd_check_enable(true);
	queue_delayed_work(nvt_esd_check_wq, &nvt_esd_check_work,
			msecs_to_jiffies(NVT_TOUCH_ESD_CHECK_PERIOD));
#endif /* #if NVT_TOUCH_ESD_PROTECT */

	//---set device node---
#if NVT_TOUCH_PROC
	ret = nvt_flash_proc_init();
	if (ret != 0) {
		NVT_ERR("nvt flash proc init failed. ret=%d\n", ret);
		goto err_flash_proc_init_failed;
	}
#endif

#if NVT_TOUCH_EXT_PROC
	ret = nvt_extra_proc_init();
	if (ret != 0) {
		NVT_ERR("nvt extra proc init failed. ret=%d\n", ret);
		goto err_extra_proc_init_failed;
	}
#endif

#ifdef CONFIG_TOUCHSCREEN_NT36XXX_HOSTDL_SPI_MP_CTRLRAM
	ret = nvt_mp_proc_init();
	if (ret != 0) {
		NVT_ERR("nvt mp proc init failed. ret=%d\n", ret);
		goto err_mp_proc_init_failed;
	}
#endif

	//create longcheer procfs node
	ret = init_lct_tp_info("[Vendor]unkown,[FW]unkown,[IC]unkown\n", NULL);
	if (ret < 0) {
		NVT_ERR("init_lct_tp_info Failed!\n");
		goto err_init_lct_tp_info_failed;
	} else {
		NVT_LOG("init_lct_tp_info Succeeded!\n");
	}

#if WAKEUP_GESTURE
	ret = init_lct_tp_gesture(lct_nvt_tp_gesture_callback);
	if (ret < 0) {
		NVT_ERR("init_lct_tp_gesture Failed!\n");
		goto err_init_lct_tp_gesture_failed;
	} else {
		NVT_LOG("init_lct_tp_gesture Succeeded!\n");
	}
#endif

#if LCT_TP_GRIP_AREA_EN
	ret = init_lct_tp_grip_area(lct_tp_set_screen_angle_callback, lct_tp_get_screen_angle_callback);
	if (ret < 0) {
		NVT_ERR("init_lct_tp_grip_area Failed!\n");
		goto err_init_lct_tp_grip_area_failed;
	} else {
		NVT_LOG("init_lct_tp_grip_area Succeeded!\n");
	}
#endif

#if LCT_TP_WORK_EN
	ret = init_lct_tp_work(lct_nvt_tp_work_callback);
	if (ret < 0) {
		NVT_ERR("init_lct_tp_work Failed!\n");
		goto err_init_lct_tp_work_failed;
	} else {
		NVT_LOG("init_lct_tp_work Succeeded!\n");
	}
#endif

#if defined(CONFIG_FB)
	ts->workqueue = create_singlethread_workqueue("nvt_ts_workqueue");
	if (!ts->workqueue) {
		NVT_ERR("create nvt_ts_workqueue fail");
		ret = -ENOMEM;
		goto err_create_nvt_ts_workqueue_failed;
	}
	INIT_WORK(&ts->resume_work, nvt_ts_resume_work);
	ts->fb_notif.notifier_call = nvt_fb_notifier_callback;
	ret = fb_register_client(&ts->fb_notif);
	if(ret) {
		NVT_ERR("register fb_notifier failed. ret=%d\n", ret);
		goto err_register_fb_notif_failed;
	}
#elif defined(CONFIG_HAS_EARLYSUSPEND)
	ts->early_suspend.level = EARLY_SUSPEND_LEVEL_BLANK_SCREEN + 1;
	ts->early_suspend.suspend = nvt_ts_early_suspend;
	ts->early_suspend.resume = nvt_ts_late_resume;
	ret = register_early_suspend(&ts->early_suspend);
	if(ret) {
		NVT_ERR("register early suspend failed. ret=%d\n", ret);
		goto err_register_early_suspend_failed;
	}
#endif

#if NVT_TOUCH_WDT_RECOVERY
	nvt_wdt_recovery_wq = alloc_workqueue("nvt_wdt_recovery_wq",
					      WQ_UNBOUND | WQ_MEM_RECLAIM, 1);
	if (!nvt_wdt_recovery_wq) {
		NVT_ERR("nvt_wdt_recovery_wq create failed\n");
		ret = -ENOMEM;
		goto err_create_nvt_fwu_wq_failed;
	}
	INIT_WORK(&nvt_wdt_recovery_work, nvt_wdt_recovery_work_func);
	last_wdt_recovery_jiffies = jiffies - msecs_to_jiffies(2000);
#endif

	bTouchIsAwake = 1;
#if NVT_TOUCH_DIFF_CHECK
	if (READ_ONCE(game_mode_boost))
		nvt_apply_game_mode_boost(true);
#endif
	NVT_LOG("end\n");

	nvt_irq_enable(true);

#ifdef CONFIG_PM
	ts->dev_pm_suspend = false;
	init_completion(&ts->dev_pm_suspend_completion);
#endif

	pm_runtime_enable(&ts->client->dev);

//2019.12.06 longcheer taocheng add for charger mode
#if NVT_USB_PLUGIN
	g_touchscreen_usb_pulgin.event_callback = nvt_ts_usb_event_callback;
#endif

	//spi bus pm_runtime_get
//	spi_geni_master_dev = lct_get_spi_geni_master_dev(ts->client->master);
	if (spi_geni_master_dev) {
		if (pm_runtime_get(spi_geni_master_dev))
			NVT_ERR("pm_runtime_get fail!\n");
	}

	return 0;

#if defined(CONFIG_FB)
err_create_nvt_ts_workqueue_failed:
	if (ts->workqueue)
		destroy_workqueue(ts->workqueue);
	if (fb_unregister_client(&ts->fb_notif))
		NVT_ERR("Error occurred while unregistering fb_notifier.\n");
err_register_fb_notif_failed:
#elif defined(CONFIG_HAS_EARLYSUSPEND)
	unregister_early_suspend(&ts->early_suspend);
err_register_early_suspend_failed:
#endif
#if LCT_TP_WORK_EN
err_init_lct_tp_work_failed:
uninit_lct_tp_work();
#endif
#if LCT_TP_GRIP_AREA_EN
err_init_lct_tp_grip_area_failed:
uninit_lct_tp_grip_area();
#endif
#if WAKEUP_GESTURE
err_init_lct_tp_gesture_failed:
uninit_lct_tp_gesture();
#endif
err_init_lct_tp_info_failed:
uninit_lct_tp_info();
#ifdef CONFIG_TOUCHSCREEN_NT36XXX_HOSTDL_SPI_MP_CTRLRAM
nvt_mp_proc_deinit();
err_mp_proc_init_failed:
#endif
#if NVT_TOUCH_EXT_PROC
nvt_extra_proc_deinit();
err_extra_proc_init_failed:
#endif
#if NVT_TOUCH_PROC
nvt_flash_proc_deinit();
err_flash_proc_init_failed:
#endif
#if NVT_TOUCH_DIFF_CHECK
	if (nvt_dm_test_kobj) {
		sysfs_remove_group(nvt_dm_test_kobj, &nvt_dm_test_attr_group);
		kobject_put(nvt_dm_test_kobj);
		nvt_dm_test_kobj = NULL;
	}
	if (nvt_dm_params_kobj) {
		sysfs_remove_group(nvt_dm_params_kobj, &nvt_dm_attr_group);
		kobject_put(nvt_dm_params_kobj);
		nvt_dm_params_kobj = NULL;
	}
	if (nvt_dm_mod_kobj) {
		kobject_put(nvt_dm_mod_kobj);
		nvt_dm_mod_kobj = NULL;
	}
	if (nvt_diff_check_wq) {
		cancel_delayed_work_sync(&nvt_diff_check_work);
		destroy_workqueue(nvt_diff_check_wq);
		nvt_diff_check_wq = NULL;
	}
#endif
#if NVT_TOUCH_ESD_PROTECT
	if (nvt_esd_check_wq) {
		cancel_delayed_work_sync(&nvt_esd_check_work);
		destroy_workqueue(nvt_esd_check_wq);
		nvt_esd_check_wq = NULL;
	}
err_create_nvt_esd_check_wq_failed:
#endif
#if BOOT_UPDATE_FIRMWARE
	if (nvt_fwu_wq) {
		cancel_delayed_work_sync(&ts->nvt_fwu_work);
		destroy_workqueue(nvt_fwu_wq);
		nvt_fwu_wq = NULL;
	}
err_create_nvt_fwu_wq_failed:
#endif
#if NVT_TOUCH_WDT_RECOVERY
	if (nvt_wdt_recovery_wq) {
		cancel_work_sync(&nvt_wdt_recovery_work);
		atomic_set(&wdt_recovery_pending, 0);
		destroy_workqueue(nvt_wdt_recovery_wq);
		nvt_wdt_recovery_wq = NULL;
	}
#endif

#if WAKEUP_GESTURE
	device_init_wakeup(&ts->input_dev->dev, 0);
#endif
	free_irq(client->irq, ts);
err_int_request_failed:
	input_unregister_device(ts->input_dev);
	ts->input_dev = NULL;
err_input_register_device_failed:
	if (ts->input_dev) {
		input_free_device(ts->input_dev);
		ts->input_dev = NULL;
	}
err_input_dev_alloc_failed:
err_chipvertrim_failed:
	mutex_destroy(&ts->xbuf_lock);
	mutex_destroy(&ts->lock);
	nvt_gpio_deconfig(ts);
err_gpio_config_failed:
#if WAKEUP_GESTURE
	nvt_ts_enable_regulator(false);
err_enable_regulator:
	nvt_ts_get_regulator(false);
err_get_regulator:
#endif
err_spi_setup:
err_ckeck_full_duplex:
	spi_set_drvdata(client, NULL);
#ifdef CHECK_TOUCH_VENDOR
err_vendor_check:
#endif
	if (ts->xbuf) {
		kfree(ts->xbuf);
		ts->xbuf = NULL;
	}
	if (ts) {
		kfree(ts);
		ts = NULL;
	}
	return ret;
}

/*******************************************************
Description:
	Novatek touchscreen driver release function.

return:
	Executive outcomes. 0---succeed.
*******************************************************/
static int32_t nvt_ts_remove(struct spi_device *client)
{
	NVT_LOG("Removing driver...\n");

#if defined(CONFIG_FB)
	if (ts->workqueue)
		destroy_workqueue(ts->workqueue);
	if (fb_unregister_client(&ts->fb_notif))
		NVT_ERR("Error occurred while unregistering fb_notifier.\n");
#elif defined(CONFIG_HAS_EARLYSUSPEND)
	unregister_early_suspend(&ts->early_suspend);
#endif

	//remove longcheer procfs
#if LCT_TP_WORK_EN
	uninit_lct_tp_work();
#endif
#if LCT_TP_GRIP_AREA_EN
	uninit_lct_tp_grip_area();
#endif
#if WAKEUP_GESTURE
	uninit_lct_tp_gesture();
#endif
	uninit_lct_tp_info();

#ifdef CONFIG_TOUCHSCREEN_NT36XXX_HOSTDL_SPI_MP_CTRLRAM
	nvt_mp_proc_deinit();
#endif
#if NVT_TOUCH_EXT_PROC
	nvt_extra_proc_deinit();
#endif
#if NVT_TOUCH_PROC
	nvt_flash_proc_deinit();
#endif

#if NVT_TOUCH_DIFF_CHECK
	if (nvt_dm_test_kobj) {
		sysfs_remove_group(nvt_dm_test_kobj, &nvt_dm_test_attr_group);
		kobject_put(nvt_dm_test_kobj);
		nvt_dm_test_kobj = NULL;
	}
	if (nvt_dm_params_kobj) {
		sysfs_remove_group(nvt_dm_params_kobj, &nvt_dm_attr_group);
		kobject_put(nvt_dm_params_kobj);
		nvt_dm_params_kobj = NULL;
	}
	if (nvt_dm_mod_kobj) {
		kobject_put(nvt_dm_mod_kobj);
		nvt_dm_mod_kobj = NULL;
	}
	if (nvt_diff_check_wq) {
		cancel_delayed_work_sync(&nvt_diff_check_work);
		destroy_workqueue(nvt_diff_check_wq);
		nvt_diff_check_wq = NULL;
	}
#endif
#if NVT_TOUCH_ESD_PROTECT
	if (nvt_esd_check_wq) {
		cancel_delayed_work_sync(&nvt_esd_check_work);
		nvt_esd_check_enable(false);
		destroy_workqueue(nvt_esd_check_wq);
		nvt_esd_check_wq = NULL;
	}
#endif

#if BOOT_UPDATE_FIRMWARE
	if (nvt_fwu_wq) {
		cancel_delayed_work_sync(&ts->nvt_fwu_work);
		destroy_workqueue(nvt_fwu_wq);
		nvt_fwu_wq = NULL;
	}
#endif

#if WAKEUP_GESTURE
	device_init_wakeup(&ts->input_dev->dev, 0);
#endif

#if NVT_TOUCH_WDT_RECOVERY
	if (nvt_wdt_recovery_wq) {
		cancel_work_sync(&nvt_wdt_recovery_work);
		atomic_set(&wdt_recovery_pending, 0);
		destroy_workqueue(nvt_wdt_recovery_wq);
		nvt_wdt_recovery_wq = NULL;
	}
#endif

	nvt_irq_enable(false);
	free_irq(client->irq, ts);

	mutex_destroy(&ts->xbuf_lock);
	mutex_destroy(&ts->lock);

#if WAKEUP_GESTURE
	nvt_ts_enable_regulator(false);
	nvt_ts_get_regulator(false);
#endif

	nvt_gpio_deconfig(ts);

	if (ts->input_dev) {
		input_unregister_device(ts->input_dev);
		ts->input_dev = NULL;
	}

	spi_set_drvdata(client, NULL);

	if (ts->xbuf) {
		kfree(ts->xbuf);
		ts->xbuf = NULL;
	}

	if (ts) {
		kfree(ts);
		ts = NULL;
	}

	return 0;
}

static void nvt_ts_shutdown(struct spi_device *client)
{
	NVT_LOG("Shutdown driver...\n");

	nvt_irq_enable(false);

#if defined(CONFIG_FB)
	if (ts->workqueue)
		destroy_workqueue(ts->workqueue);
	if (fb_unregister_client(&ts->fb_notif))
		NVT_ERR("Error occurred while unregistering fb_notifier.\n");
#elif defined(CONFIG_HAS_EARLYSUSPEND)
	unregister_early_suspend(&ts->early_suspend);
#endif

	//remove longcheer procfs
#if LCT_TP_WORK_EN
	uninit_lct_tp_work();
#endif
#if WAKEUP_GESTURE
	uninit_lct_tp_gesture();
#endif
	uninit_lct_tp_info();

#ifdef CONFIG_TOUCHSCREEN_NT36XXX_HOSTDL_SPI_MP_CTRLRAM
	nvt_mp_proc_deinit();
#endif
#if NVT_TOUCH_EXT_PROC
	nvt_extra_proc_deinit();
#endif
#if NVT_TOUCH_PROC
	nvt_flash_proc_deinit();
#endif

#if NVT_TOUCH_DIFF_CHECK
	if (nvt_dm_test_kobj) {
		sysfs_remove_group(nvt_dm_test_kobj, &nvt_dm_test_attr_group);
		kobject_put(nvt_dm_test_kobj);
		nvt_dm_test_kobj = NULL;
	}
	if (nvt_dm_params_kobj) {
		sysfs_remove_group(nvt_dm_params_kobj, &nvt_dm_attr_group);
		kobject_put(nvt_dm_params_kobj);
		nvt_dm_params_kobj = NULL;
	}
	if (nvt_dm_mod_kobj) {
		kobject_put(nvt_dm_mod_kobj);
		nvt_dm_mod_kobj = NULL;
	}
	if (nvt_diff_check_wq) {
		cancel_delayed_work_sync(&nvt_diff_check_work);
		destroy_workqueue(nvt_diff_check_wq);
		nvt_diff_check_wq = NULL;
	}
#endif
#if NVT_TOUCH_ESD_PROTECT
	if (nvt_esd_check_wq) {
		cancel_delayed_work_sync(&nvt_esd_check_work);
		nvt_esd_check_enable(false);
		destroy_workqueue(nvt_esd_check_wq);
		nvt_esd_check_wq = NULL;
	}
#endif /* #if NVT_TOUCH_ESD_PROTECT */

#if BOOT_UPDATE_FIRMWARE
	if (nvt_fwu_wq) {
		cancel_delayed_work_sync(&ts->nvt_fwu_work);
		destroy_workqueue(nvt_fwu_wq);
		nvt_fwu_wq = NULL;
	}
#endif

#if NVT_TOUCH_WDT_RECOVERY
	if (nvt_wdt_recovery_wq) {
		cancel_work_sync(&nvt_wdt_recovery_work);
		atomic_set(&wdt_recovery_pending, 0);
		destroy_workqueue(nvt_wdt_recovery_wq);
		nvt_wdt_recovery_wq = NULL;
	}
#endif

#if WAKEUP_GESTURE
	device_init_wakeup(&ts->input_dev->dev, 0);
#endif
}

/*******************************************************
Description:
	Novatek touchscreen driver suspend function.

return:
	Executive outcomes. 0---succeed.
*******************************************************/
static int32_t nvt_ts_suspend(struct device *dev)
{
	uint8_t buf[4] = {0};

	if (!bTouchIsAwake) {
		NVT_LOG("Touch is already suspend\n");
		return 0;
	}
	/* For 1.8v no electricity */
/*
#if defined(CONFIG_TOUCHSCREEN_COMMON)
	if(!tpd_gesture_flag)
		tpd_spi_cs_gpio_output(0);
#endif
*/
#if WAKEUP_GESTURE
	if (!ts->is_gesture_mode) {
		nvt_irq_enable(false);
		//spi bus pm_runtime_get
		if (spi_geni_master_dev) {
			if (pm_runtime_put(spi_geni_master_dev))
				NVT_ERR("pm_runtime_put fail!\n");
		}
	}
#else
	nvt_irq_enable(false);
#endif

	mutex_lock(&ts->lock);
	bTouchIsAwake = 0;
#if NVT_USB_PLUGIN
	WRITE_ONCE(last_nvt_usb_state, -1);
#endif
	mutex_unlock(&ts->lock);

#if NVT_TOUCH_DIFF_CHECK
	if (nvt_diff_check_wq)
		cancel_delayed_work_sync(&nvt_diff_check_work);
#endif
#if NVT_TOUCH_ESD_PROTECT
	NVT_LOG("cancel delayed work sync\n");
	cancel_delayed_work_sync(&nvt_esd_check_work);
	nvt_esd_check_enable(false);
#endif /* #if NVT_TOUCH_ESD_PROTECT */

#if NVT_TOUCH_WDT_RECOVERY
	if (nvt_wdt_recovery_wq) {
		cancel_work_sync(&nvt_wdt_recovery_work);
		atomic_set(&wdt_recovery_pending, 0);
	}
#endif

	mutex_lock(&ts->lock);

	NVT_LOG("start\n");

#if WAKEUP_GESTURE
	if (ts->is_gesture_mode) {
		//---write command to enter "wakeup gesture mode"---
		buf[0] = EVENT_MAP_HOST_CMD;
		buf[1] = 0x13;
		CTP_SPI_WRITE(ts->client, buf, 2);
		enable_irq_wake(ts->client->irq);
		NVT_LOG("Enabled touch wakeup gesture\n");
	} else {
		//---write command to enter "deep sleep mode"---
		buf[0] = EVENT_MAP_HOST_CMD;
		buf[1] = 0x11;

		CTP_SPI_WRITE(ts->client, buf, 2);
	}
#else // WAKEUP_GESTURE
	//---write command to enter "deep sleep mode"---
	buf[0] = EVENT_MAP_HOST_CMD;
	buf[1] = 0x11;
	CTP_SPI_WRITE(ts->client, buf, 2);
#endif // WAKEUP_GESTURE

	mutex_unlock(&ts->lock);

	/* release all touches and reset active_fingers counter */
	nvt_release_all_fingers();

	msleep(50);

	NVT_LOG("end\n");

	return 0;
}

/*******************************************************
Description:
	Novatek touchscreen driver resume function.

return:
	Executive outcomes. 0---succeed.
*******************************************************/
static int32_t nvt_ts_resume(struct device *dev)
{
	int32_t ret = 0;

	if (bTouchIsAwake) {
		NVT_LOG("Touch is already resume\n");
		return 0;
	}

	mutex_lock(&ts->lock);

	NVT_LOG("start\n");

	/* For 1.8v no electricity */
/*
#if defined(CONFIG_TOUCHSCREEN_COMMON)
	if(!tpd_gesture_flag)
		tpd_spi_cs_gpio_output(1);
#endif
*/
	// please make sure display reset(RESX) sequence and mipi dsi cmds sent before this
#if NVT_TOUCH_SUPPORT_HW_RST
	gpio_set_value(ts->reset_gpio, 1);
#endif
	ret = nvt_update_firmware(ts->boot_update_firmware_name);
	if (ret) {
		NVT_ERR("download firmware failed (%d), abort resume\n", ret);
		mutex_unlock(&ts->lock);
		return ret;
	}
	if (nvt_check_fw_reset_state(RESET_STATE_REK))
		NVT_LOG("firmware reset state REK check timed out, continuing resume\n");

#if WAKEUP_GESTURE
	if (!ts->is_gesture_mode) {
		nvt_irq_enable(true);
		//spi bus pm_runtime_get
		if (spi_geni_master_dev) {
			if (pm_runtime_get(spi_geni_master_dev))
				NVT_ERR("pm_runtime_get fail!\n");
		}
	}
#else
	nvt_irq_enable(true);
#endif

#if NVT_TOUCH_DIFF_CHECK
	if (nvt_diff_check_wq && READ_ONCE(drift_monitor_enable))
		queue_delayed_work(nvt_diff_check_wq, &nvt_diff_check_work, msecs_to_jiffies(1000));
#endif
#if NVT_TOUCH_ESD_PROTECT
	nvt_esd_check_enable(true);
	queue_delayed_work(nvt_esd_check_wq, &nvt_esd_check_work,
			msecs_to_jiffies(NVT_TOUCH_ESD_CHECK_PERIOD));
#endif /* #if NVT_TOUCH_ESD_PROTECT */

	bTouchIsAwake = 1;

	mutex_unlock(&ts->lock);

#if WAKEUP_GESTURE
	if (ts->delay_gesture) {
		lct_nvt_tp_gesture_callback(!ts->is_gesture_mode);
		ts->delay_gesture = false;
	}
#endif

#if LCT_TP_WORK_EN
	if (!get_lct_tp_work_status())
		nvt_irq_enable(false);
#endif

//2019.12.06 longcheer taocheng add for charger mode
#if NVT_USB_PLUGIN
	if (g_touchscreen_usb_pulgin.valid && g_touchscreen_usb_pulgin.usb_plugged_in)
		g_touchscreen_usb_pulgin.event_callback();
#endif

	NVT_LOG("end\n");

	return 0;
}

#if WAKEUP_GESTURE
int lct_nvt_tp_gesture_callback(bool flag)
{
	if (!bTouchIsAwake) {
		ts->delay_gesture = true;
		NVT_LOG("The gesture mode will be %s the next time you wakes up.\n", flag?"enabled":"disbaled");
		return 0;
	}
	if (flag) {
		ts->is_gesture_mode = true;
		if(nvt_ts_enable_regulator(true) < 0)
			NVT_ERR("Failed to enable regulator\n");
#if defined(CONFIG_TOUCHSCREEN_COMMON)
			tpd_gesture_flag = true;
#endif
		NVT_LOG("enable gesture mode\n");
	} else {
		ts->is_gesture_mode = false;
		if(nvt_ts_enable_regulator(false) < 0)
			NVT_ERR("Failed to disable regulator\n");
#if defined(CONFIG_TOUCHSCREEN_COMMON)
			tpd_gesture_flag = false;
#endif
		NVT_LOG("disable gesture mode\n");
	}
	return 0;
}
#endif

#if defined(CONFIG_FB)
static void nvt_ts_resume_work(struct work_struct *work)
{
	nvt_ts_resume(&ts->client->dev);
}
void esd_resume(int flag)
{
	if(flag == 1)
		queue_work(ts->workqueue, &ts->resume_work);
	else
		nvt_ts_suspend(&ts->client->dev);
}
static int nvt_fb_notifier_callback(struct notifier_block *self, unsigned long event, void *data)
{
	struct fb_event *evdata = data;
	int *blank;
	struct nvt_ts_data *ts_data =
		container_of(self, struct nvt_ts_data, fb_notif);

	if (evdata && evdata->data && event == FB_EARLY_EVENT_BLANK) {
		blank = evdata->data;
		if (*blank == FB_BLANK_POWERDOWN) {
			NVT_LOG("event=%lu, *blank=%d\n", event, *blank);
			nvt_ts_suspend(&ts_data->client->dev);
		}
	} else if (evdata && evdata->data && event == FB_EVENT_BLANK) {
		blank = evdata->data;
		if (*blank == FB_BLANK_UNBLANK) {
			NVT_LOG("event=%lu, *blank=%d\n", event, *blank);
			nvt_ts_resume(&ts_data->client->dev);
			//queue_work(ts->workqueue, &ts->resume_work);
		}
	}

	return 0;
}
#elif defined(CONFIG_HAS_EARLYSUSPEND)
/*******************************************************
Description:
	Novatek touchscreen driver early suspend function.

return:
	n.a.
*******************************************************/
static void nvt_ts_early_suspend(struct early_suspend *h)
{
	nvt_ts_suspend(ts->client, PMSG_SUSPEND);
}

/*******************************************************
Description:
	Novatek touchscreen driver late resume function.

return:
	n.a.
*******************************************************/
static void nvt_ts_late_resume(struct early_suspend *h)
{
	nvt_ts_resume(ts->client);
}
#endif

#ifdef CONFIG_PM
static int nvt_pm_suspend(struct device *dev)
{
	struct nvt_ts_data *ts_data = dev_get_drvdata(dev);

	ts_data->dev_pm_suspend = true;
	reinit_completion(&ts_data->dev_pm_suspend_completion);
#if NVT_TOUCH_DIFF_CHECK
	if (READ_ONCE(debug_logs))
		NVT_LOG("pm suspend\n");
#endif

	return 0;
}

static int nvt_pm_resume(struct device *dev)
{
	struct nvt_ts_data *ts_data = dev_get_drvdata(dev);

	ts_data->dev_pm_suspend = false;
	complete(&ts_data->dev_pm_suspend_completion);
#if NVT_TOUCH_DIFF_CHECK
	if (READ_ONCE(debug_logs))
		NVT_LOG("pm resume\n");
#endif

	return 0;
}

static const struct dev_pm_ops nvt_dev_pm_ops = {
	.suspend = nvt_pm_suspend,
	.resume = nvt_pm_resume,
};
#endif

static const struct spi_device_id nvt_ts_id[] = {
	{ NVT_SPI_NAME, 0 },
	{ }
};

#ifdef CONFIG_OF
static struct of_device_id nvt_match_table[] = {
	{ .compatible = "novatek,NVT-ts-spi",},
	{ },
};
#endif

static struct spi_driver nvt_spi_driver = {
	.probe		= nvt_ts_probe,
	.remove		= nvt_ts_remove,
	.shutdown	= nvt_ts_shutdown,
	.id_table	= nvt_ts_id,
	.driver = {
		.name	= NVT_SPI_NAME,
#ifdef CONFIG_PM
		.pm = &nvt_dev_pm_ops,
#endif
#ifdef CONFIG_OF
		.of_match_table = nvt_match_table,
#endif
	},
};

/*******************************************************
Description:
	Driver Install function.

return:
	Executive Outcomes. 0---succeed. not 0---failed.
********************************************************/
static int32_t __init nvt_driver_init(void)
{
	int32_t ret = 0;

	NVT_LOG("start\n");

#ifdef CHECK_TOUCH_VENDOR
	//Check TP vendor
	if (IS_ERR_OR_NULL(mtkfb_lcm_name)){
		NVT_ERR("mtkfb_lcm_name ERROR!\n");
		ret = -ENOMEM;
		goto err_driver;
	} else {
		if (strcmp(mtkfb_lcm_name,"nt36525b_vdo_hdp_boe_dijing_drv") == 0) {
			touch_vendor_id = TP_VENDOR_DJN;
			NVT_LOG("TP info: [Vendor]DIJING [IC]nt36525b\n");
		} else if (strcmp(mtkfb_lcm_name,"nt36525b_vdo_hdp_boe_helitai_drv") == 0) {
			touch_vendor_id = TP_VENDOR_HLT;
			NVT_LOG("TP info: [Vendor]HELITAI [IC]nt36525b\n");
		} else if (strcmp(mtkfb_lcm_name,"nt36525b_vdo_hdp_panda_shengchao_drv") == 0) {
			touch_vendor_id = TP_VENDOR_EBBG;
			NVT_LOG("TP info: [Vendor]SHENCHAO [IC]nt36525b\n");
		} else if (strcmp(mtkfb_lcm_name,"nt36525b_vdo_hdp_boe_xinli_drv") == 0) {
			touch_vendor_id = TP_VENDOR_XNL;
			NVT_LOG("TP info: [Vendor]XINLI [IC]nt36525b\n");
		} else {
			touch_vendor_id = TP_VENDOR_UNKNOW;
			NVT_ERR("Unknow Touch\n");
			ret = -ENODEV;
			goto err_driver;
		}
	}

#endif
/*
	//Check android mode

	if (strstr(saved_command_line, "androidboot.mode=charger") != NULL) {
		NVT_LOG("androidboot.mode=charger, doesn't support touch in the charging mode!\n");
		ret = -ENODEV;
		goto err_driver;
	}
*/
	//---add spi driver---
	ret = spi_register_driver(&nvt_spi_driver);
	if (ret) {
		NVT_ERR("failed to add spi driver");
		goto err_driver;
	}

	NVT_LOG("finished\n");

err_driver:
	return ret;
}

/*******************************************************
Description:
	Driver uninstall function.

return:
	n.a.
********************************************************/
static void __exit nvt_driver_exit(void)
{
	NVT_LOG("exit tp driver ...\n");
	spi_unregister_driver(&nvt_spi_driver);
}

late_initcall(nvt_driver_init);
//module_init(nvt_driver_init);
module_exit(nvt_driver_exit);

MODULE_DESCRIPTION("Novatek Touchscreen Driver");
MODULE_LICENSE("GPL");
