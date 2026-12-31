// license:BSD-3-Clause
// copyright-holders:David Haywood

#ifndef MAME_MACHINE_GENERALPLUS_GPL162XX_SOC_H
#define MAME_MACHINE_GENERALPLUS_GPL162XX_SOC_H

#pragma once

#include "generalplus_gpl_dma.h"
#include "generalplus_gpl_timebase.h"
#include "generalplus_gpl162xx_soc_video.h"
#include "spg2xx_audio.h"

#include "cpu/unsp/unsp.h"
#include "machine/timer.h"

#include "emupal.h"
#include "screen.h"

#include <deque>


class generalplus_gpl162xx_base_device : public unsp_20_device, public device_mixer_interface
{
public:
	auto porta_in() { return m_porta_in.bind(); }
	auto portb_in() { return m_portb_in.bind(); }
	auto portc_in() { return m_portc_in.bind(); }
	auto portd_in() { return m_portd_in.bind(); }

	auto porta_out() { return m_porta_out.bind(); }
	auto portb_out() { return m_portb_out.bind(); }
	auto portc_out() { return m_portc_out.bind(); }
	auto portd_out() { return m_portd_out.bind(); }

	auto space_read_callback() { return m_space_read_cb.bind(); }
	auto space_write_callback() { return m_space_write_cb.bind(); }
	auto dma_complete_callback() { return m_dma_complete_cb.bind(); }

	// currently used by GPL16250VA, but GPL16230 adds NAND support too
	auto nand_command_out() { return m_nand_command_out.bind(); }
	auto nand_address_out() { return m_nand_address_out.bind(); }
	auto nand_data_out() { return m_nand_data_out.bind(); }

	auto nand_data_in() { return m_nand_data_in.bind(); }

	void set_gpio_pin_model(bool enable = true) { m_gpio_pin_model = enable; }
	void set_periodic_irq6(bool enable = true) { m_periodic_irq6 = enable; }
	void set_alt_periodic_irq(bool enable = true) { m_alt_periodic_irq = enable; }
	void set_timer_interrupts(bool enable = true) { m_timer_interrupts = enable; }
	template <typename... T> void set_gpio_change_callback(T &&... args) { m_gpio_change_cb.set(std::forward<T>(args)...); }
	u16 gpio_pins(unsigned port) const;
	u16 gpio_dir(unsigned port) const { return port < 5 ? m_gpio_dir[port] : 0; }
	void gpio_drive_input(unsigned port, u16 mask, u16 level);
	void gpio_release_input(unsigned port, u16 mask);

	auto spi_out() { return m_spi_out.bind(); }
	auto spi_reset() { return m_spi_reset.bind(); }

	void recieve_spi_fifo_data(u8 data);


	// hack for beijuehh / bornkidh
	void disable_timebase_interrupts() { m_disable_timebase_interrupts = true; }

	template <typename... T> void set_cs_config_callback(T &&... args) { m_cs_callback.set(std::forward<T>(args)...); }
	template <typename T> void set_cs_space(T &&tag, int no)
	{
		m_cs_space.set_tag(tag, no);
		m_spg_video.lookup()->set_cs_video_space(tag, no, m_csbase);
	}

	u32 screen_update(screen_device &screen, bitmap_rgb32 &bitmap, const rectangle &cliprect) { return m_spg_video->screen_update(screen, bitmap, cliprect); }

	void set_tft_panel_mode(bool enable = true) { m_tft_panel_mode_cfg = enable; }
	void set_fixed_screen_area(bool fixed = true) { m_fixed_screen_area_cfg = fixed; }
	template <typename... T> void set_tft_panel_write_callback(T &&... args) { m_tft_panel_write_cb.set(std::forward<T>(args)...); }
	u16 tft_show_x() { return m_spg_video->tft_show_x_r(); }
	u16 tft_show_y() { return m_spg_video->tft_show_y_r(); }
	bool tft_highres() const { return m_spg_video->tft_highres(); }

	void vblank(int state) { m_spg_video->vblank(state); }

	void set_bootmode(int mode) { m_boot_mode = mode; }

	IRQ_CALLBACK_MEMBER(irq_vector_cb);
	void default_cs_callback(u16 cs0, u16 cs1, u16 cs2, u16 cs3, u16 cs4 );

	void set_legacy_video_mode() { m_spg_video->set_legacy_video_mode(); }
	void set_disallow_resolution_control() { m_spg_video->set_disallow_resolution_control(); }

	u16 get_ram_addr(u32 addr) { return m_mainram[addr]; }

protected:
	using cs_callback_delegate = device_delegate<void (u16, u16, u16, u16, u16)>;
	using gpio_change_delegate = device_delegate<void (unsigned, u16, u16)>;
	using tft_panel_write_delegate = device_delegate<void (u16)>;

	void tft_panel_write(u16 data) { m_tft_panel_write_cb(data); }

	generalplus_gpl162xx_base_device(const machine_config &mconfig, device_type type, const char *tag, device_t *owner, u32 clock, address_map_constructor internal);

	virtual void device_add_mconfig(machine_config &config) override ATTR_COLD;
	virtual void device_start() override ATTR_COLD;
	virtual void device_reset() override ATTR_COLD;
	virtual void device_post_load() override ATTR_COLD;
	virtual void sound_stream_update(sound_stream &stream) override;

	void base_internal_map(address_map &map) ATTR_COLD;
	void internal_rom_64kword(address_map &map) ATTR_COLD;
	void internal_rom_4kword(address_map &map) ATTR_COLD;
	void no_internal_rom(address_map &map) ATTR_COLD;
	void cs_main_view_area(address_map &map) ATTR_COLD;
	void nand_peripheral_map(address_map &map) ATTR_COLD;
	void spi_peripheral_map(address_map &map) ATTR_COLD;

	required_device<screen_device> m_screen;
	required_device<gcm394_video_device> m_spg_video;
	required_device<sunplus_gcm394_audio_device> m_spg_audio;
	optional_memory_region m_internalrom;
	required_shared_ptr<u16> m_mainram;

private:

	devcb_read16 m_porta_in;
	devcb_read16 m_portb_in;
	devcb_read16 m_portc_in;
	devcb_read16 m_portd_in;

	devcb_write16 m_porta_out;
	devcb_write16 m_portb_out;
	devcb_write16 m_portc_out;
	devcb_write16 m_portd_out;

	devcb_write8 m_nand_command_out;
	devcb_write8 m_nand_address_out;
	devcb_write8 m_nand_data_out;

	devcb_read8 m_nand_data_in;

	devcb_write8 m_spi_out;
	devcb_write8 m_spi_reset;

	devcb_read16 m_space_read_cb;
	devcb_write16 m_space_write_cb;
	devcb_write_line m_dma_complete_cb;

	optional_address_space m_cs_space;

	u16 internalrom_lower32_r(offs_t offset);
	u16 cs_space_boot_mirror_r(offs_t offset);

	u16 cs_space_r(offs_t offset);
	void cs_space_w(offs_t offset, u16 data);
	u16 cs_bank_space_r(offs_t offset);
	void cs_bank_space_w(offs_t offset, u16 data);

	template<int Timer> TIMER_DEVICE_CALLBACK_MEMBER(timer_cb);
	TIMER_DEVICE_CALLBACK_MEMBER(scheduler_cb);
	TIMER_DEVICE_CALLBACK_MEMBER(irq6_tick_cb);

	u16 unk_r(offs_t offset);
	void unk_w(offs_t offset, u16 data);

	u16 power_state_r();
	u16 dac_pga_r();

	u16 sys_ctrl_r();
	void sys_ctrl_w(u16 data);

	u16 clock_ctrl_r();
	void clock_ctrl_w(u16 data);

	u16 clk_ctrl0_r();
	void clk_ctrl0_w(u16 data);

	void waitmode_enter_780c_w(u16 data);

	u16 membankswitch_7810_r();
	void membankswitch_7810_w(u16 data);

	void unkarea_7816_w(u16 data);
	u16 pllchange_r();
	void pllchange_w(u16 data);

	u16 pllclkwait_r();
	void pllclkwait_w(u16 data);

	// Watchdog / reset flags (0x7806, 0x780a, 0x780b)
	u16 watchdog_flags_r();
	void watchdog_flags_w(u16 data);
	u16 watchdog_ctrl_r();
	void watchdog_ctrl_w(u16 data);
	u16 watchdog_clear_r();
	void watchdog_clear_w(u16 data);
	double watchdog_period() const;
	void watchdog_sync();
	void watchdog_schedule();
	void schedule_watchdog_reset();
	TIMER_DEVICE_CALLBACK_MEMBER(watchdog_timeout_tick);
	TIMER_DEVICE_CALLBACK_MEMBER(watchdog_reset_tick);

	u16 cache_ctrl_r();
	void cache_ctrl_w(u16 data);

	u16 chipselect_csx_memory_device_control_r(offs_t offset);
	void chipselect_csx_memory_device_control_w(offs_t offset, u16 data);

	void mcs0_page_w(u16 data);

	u16 raw_war_r();
	void raw_war_w(u16 data);

	// Port A
	u16 ioa_data_r();
	void ioa_data_w(u16 data);
	u16 ioa_buffer_r();
	void ioa_buffer_w(u16 data);
	u16 ioa_dir_r();
	void ioa_dir_w(u16 data);
	u16 ioa_attrib_r();
	void ioa_attrib_w(u16 data);

	// Port B
	u16 iob_data_r();
	void iob_data_w(u16 data);
	u16 iob_buffer_r();
	void iob_buffer_w(u16 data);
	u16 iob_dir_r();
	void iob_dir_w(u16 data);
	u16 iob_attrib_r();
	void iob_attrib_w(u16 data);

	// Port C
	u16 ioc_data_r();
	void ioc_data_w(u16 data);
	u16 ioc_buffer_r();
	void ioc_buffer_w(u16 data);
	u16 ioc_dir_r();
	void ioc_dir_w(u16 data);
	u16 ioc_attrib_r();
	void ioc_attrib_w(u16 data);

	// Port D
	u16 iod_data_r();
	void iod_data_w(u16 data);
	u16 iod_buffer_r();
	void iod_buffer_w(u16 data);
	u16 iod_dir_r();
	void iod_dir_w(u16 data);
	u16 iod_attib_r();
	void iod_attib_w(u16 data);
	u16 iod_drv_r();
	void iod_drv_w(u16 data);
	u16 iod_mux_r();
	void iod_mux_w(u16 data);

	u16 ioe_data_r();
	void ioe_data_w(u16 data);
	u16 ioe_buffer_r();
	void ioe_buffer_w(u16 data);
	u16 ioe_dir_r();
	void ioe_dir_w(u16 data);
	u16 ioe_attrib_r();
	void ioe_attrib_w(u16 data);
	void gpio_changed(unsigned port, u16 before, u16 dir_before);

	void int_status1_w(u16 data);
	void int_status2_w(u16 data);
	void int_status3_w(u16 data);

	u16 int_status1_r();
	u16 int_status2_r();
	u16 int_status3_r();

	void int_priority_1_w(u16 data);
	void int_priority_2_w(u16 data);
	void int_priority_3_w(u16 data);

	void mint_ctrl_w(u16 data);

	virtual void update_interrupts(int state);

	template<int Timer> u16 timer_ctrl_r();
	template<int Timer> void timer_ctrl_w(u16 data);
	template<int Timer> u16 timer_preload_r();
	template<int Timer> void timer_preload_w(u16 data);
	template<int Timer> u16 timer_ccp_ctrl_r();
	template<int Timer> void timer_ccp_ctrl_w(u16 data);
	template<int Timer> u16 timer_cc_reg_r();
	template<int Timer> void timer_cc_reg_w(u16 data);
	template<int Timer> u16 timer_upcount_r();
	u32 timer_source_hz(int timer) const;
	void timer_reschedule(int timer);
	void timer_tick(int timer);

	u16 cha_ctrl_r();
	void cha_ctrl_w(u16 data);

	u16 dac_r(offs_t offset);
	void dac_w(offs_t offset, u16 data);
	double dac_service_hz() const;
	u16 dac_status1_bits() const;
	u16 dac_irq_bits() const;
	void dac_update_flags();
	void dac_reschedule();
	void dac_tick();
	TIMER_DEVICE_CALLBACK_MEMBER(dac_tick_cb);
	void dac_push_sample(int16_t l, int16_t r);

	u16 uart_status_r();

	u16 rtc_ctrl_r();
	void rtc_ctrl_w(u16 data);

	u16 rtc_int_status_r();
	void rtc_int_status_w(u16 data);

	u16 rtc_int_ctrl_r();
	void rtc_int_ctrl_w(u16 data);

	u16 spi_7940_ctrl_r();
	void spi_7940_ctrl_w(u16 data);
	u16 spi_7941_txstatus_r();
	void spi_7941_txstatus_w(u16 data);
	void spi_7942_txdata_w(u16 data);
	u16 spi_7943_rxstatus_r();
	void spi_7943_rxstatus_w(u16 data);
	u16 spi_7944_rxdata_r();
	u16 spi_7945_misc_control_reg_r();
	void spi_7945_misc_control_w(u16 data);
	void spi_update_rx_flag();

	void adc_setup_w(u16 data);
	u16 madc_ctrl_r();
	void madc_ctrl_w(u16 data);
	u16 madc_data_r();

	void videoirq_w(int state);
	void audioirq_w(int state);

	u16 usb_7a35_r();
	u16 usb_7a37_r();
	u16 usb_7a39_r();
	u16 usb_7a3a_r();
	u16 usb_7a46_r();
	u16 usb_7a54_r();

	inline u16 read_space(offs_t offset);
	inline void write_space(offs_t offset, u16 data);

	void dma_complete(int state);
	u8 dma_request(offs_t source);

	u16 nand_7850_status_r();
	u16 nand_data_r();
	void nand_data_w(u16 data);
	u16 nand_dma_ctrl_r();
	void nand_dma_ctrl_w(u16 data);
	void nand_7850_w(u16 data);
	void nand_command_w(u16 data);
	void nand_addr_low_w(u16 data);
	void nand_addr_high_w(u16 data);
	void nand_send_address();
	u16 nand_ecc_err1_lb_r();
	void nand_bch_ctrl_w(u16 data);
	void nand_ecc_ctrl_w(u16 data);
	void nand_ecc_lpr_ckl_lb_w(u16 data);
	void nand_ecc_lpr_ckh_lb_w(u16 data);
	void nand_ecc_cpckr_lb_w(u16 data);
	u16 nand_ecc_err0_lb_r();
	u16 nand_ecc_err0_hb_r();
	u16 nand_ecc_err1_hb_r();


	u16 efuse2_r();

	u32 m_csbase;
	u16 m_sys_ctrl;
	u16 m_clock_ctrl;
	u16 m_membankswitch_7810;
	u16 m_7816;
	u16 m_pllchange;
	u16 m_cache_ctrl;
	u16 m_782x[5];

	// size fields that were last handed to the CS callback (0xffff = not installed yet)
	u16 m_782x_size[5];

	u16 m_782d;
	u16 m_7835;

	u16 m_7862_porta_direction;
	u16 m_7863_porta_attribute;
	u16 m_786a_portb_direction;
	u16 m_786b_portb_attribute;
	u16 m_7872_portc_direction;
	u16 m_7873_portc_attribute;
	u16 m_787a_portd_direction;
	u16 m_787b_portd_attribute;

	u16 m_ioc_data;

	u16 m_ioe_dir;
	u16 m_ioe_attrib;

	u16 m_int_status1;

	u16 m_int_priority_1;
	u16 m_int_priority_2;
	u16 m_int_priority_3;

	u16 m_misc_int_ctrl;

	u16 m_cha_ctrl;

	struct dac_chan
	{
		u16 ctrl = 0x8000, feilv = 8;
		u16 fifo[16] = {};
		unsigned head = 0, count = 0;
		bool underrun = false;
		u16 last = 0;
	};
	dac_chan m_dac_a, m_dac_b;
	bool m_dac_next_to_b = false;
	u16 m_dac_ctrl = 0x000c, m_dac_hpamp = 0x0013, m_dac_iis = 0;
	int16_t m_dac_last_l = 0, m_dac_last_r = 0;
	int16_t m_dac_cur[2] = {};
	int16_t m_dac_ring[2][4096] = {};
	unsigned m_dac_ring_w[2] = {};
	unsigned m_dac_ring_rd[2] = {};
	unsigned m_dac_ring_count[2] = {};
	double m_dac_audio_phase[2] = {};

	sound_stream *m_dac_stream = nullptr;

	u16 m_dac_pga;

	u16 m_rtc_ctrl;
	u16 m_rtc_int_status;
	u16 m_rtc_int_ctrl;

	u16 m_adc_setup;
	u16 m_madc_ctrl;

	u16 m_wdog_ctrl = 0;
	u16 m_wdog_flags = 0;
	double m_wdog_count = 0.0;
	attotime m_wdog_last_update = attotime::never;
	int m_wdog_pending = 0;
	int m_wdog_reset_kind = 0;

	u16 m_timer_ctrl[6];
	u16 m_timer_preload[6];
	u16 m_timer_ccp_ctrl[3];
	u16 m_timer_cc_reg[3];
	u16 m_timer_reload[6];
	u32 m_timer_src_hz[6];

	u16 m_nand_addr_low;
	u16 m_nand_addr_high;
	bool m_nand_addr_pending;

	u16 m_nand_dma_ctrl;
	u16 m_nand_ecc_err[4];
	u16 m_nand_ctrl;
	u16 m_nand_ecc_cpckr_lb;
	u16 m_nand_ecc_lpr_ckh_lb;
	u16 m_nand_ecc_lpr_ckl_lb;
	u16 m_nand_bch_ctrl;
	u16 m_nand_ecc_ctrl;

	u16 m_spi_ctrl;
	u16 m_spi_tx_status;
	u16 m_spi_rx_status;
	u16 m_spi_misc;
	std::deque<u8> m_spi_rx_fifo;

	cs_callback_delegate m_cs_callback;
	gpio_change_delegate m_gpio_change_cb;
	bool m_gpio_pin_model;
	bool m_periodic_irq6;
	bool m_alt_periodic_irq;
	bool m_timer_interrupts;
	bool m_legacy_irq6_pending;
	u16 m_gpio_buf[5] = {};
	u16 m_gpio_dir[5] = {};
	u16 m_gpio_attr[5] = {};
	u16 m_gpio_ext_mask[5] = {};
	u16 m_gpio_ext_level[5] = {};

	required_device_array<timer_device, 6> m_timer;
	required_device<timer_device> m_scheduler;
	required_device<timer_device> m_wdog_timer;
	required_device<timer_device> m_wdog_reset_timer;
	required_device<timer_device> m_irq6_timer;
	required_device<timer_device> m_dac_timer;

	required_device<gpl_dma_device> m_gpl_dma;
	required_device<gpl_timebase_device> m_gpl_timebase;

	// config/hacks
	bool m_disable_timebase_interrupts;
	bool m_tft_panel_mode_cfg;
	bool m_fixed_screen_area_cfg;
	tft_panel_write_delegate m_tft_panel_write_cb;
	// config registers (external pins)
	int m_boot_mode; // 2 pins determine boot mode, likely only read at power-on
};


class generalplus_gpl16220a_device : public generalplus_gpl162xx_base_device
{
public:
	template <typename T>
	generalplus_gpl16220a_device(const machine_config &mconfig, const char *tag, device_t *owner, u32 clock, T &&screen_tag) :
		generalplus_gpl16220a_device(mconfig, tag, owner, clock)
	{
		m_screen.set_tag(std::forward<T>(screen_tag));
	}

	generalplus_gpl16220a_device(const machine_config &mconfig, const char *tag, device_t *owner, u32 clock);

protected:
	// virtual const tiny_rom_entry *device_rom_region() const override ATTR_COLD; // no standard OTP?
	generalplus_gpl16220a_device(const machine_config &mconfig, device_type type, const char *tag, device_t *owner, u32 clock, address_map_constructor internal);

private:
	void gpl16220a_map(address_map &map) ATTR_COLD;
};

class generalplus_gpl16230a_device : public generalplus_gpl16220a_device
{
public:
	template <typename T>
	generalplus_gpl16230a_device(const machine_config &mconfig, const char *tag, device_t *owner, u32 clock, T &&screen_tag) :
		generalplus_gpl16230a_device(mconfig, tag, owner, clock)
	{
		m_screen.set_tag(std::forward<T>(screen_tag));
	}

	generalplus_gpl16230a_device(const machine_config &mconfig, const char *tag, device_t *owner, u32 clock);

protected:
	virtual const tiny_rom_entry *device_rom_region() const override ATTR_COLD;

	generalplus_gpl16230a_device(const machine_config &mconfig, device_type type, const char *tag, device_t *owner, u32 clock, address_map_constructor internal);

private:
	void gpl16230a_map(address_map &map) ATTR_COLD;
};


class generalplus_gpl16240va_device : public generalplus_gpl16230a_device
{
public:
	template <typename T>
	generalplus_gpl16240va_device(const machine_config &mconfig, const char *tag, device_t *owner, u32 clock, T &&screen_tag) :
		generalplus_gpl16240va_device(mconfig, tag, owner, clock)
	{
		m_screen.set_tag(std::forward<T>(screen_tag));
	}

	generalplus_gpl16240va_device(const machine_config &mconfig, const char *tag, device_t *owner, u32 clock);

protected:
	virtual const tiny_rom_entry *device_rom_region() const override ATTR_COLD;

	generalplus_gpl16240va_device(const machine_config &mconfig, device_type type, const char *tag, device_t *owner, u32 clock, address_map_constructor internal);

	virtual void device_add_mconfig(machine_config &config) override ATTR_COLD;

private:
	void gpl16240va_map(address_map &map) ATTR_COLD;
};



class generalplus_gpl16250va_device : public generalplus_gpl16240va_device
{
public:
	template <typename T>
	generalplus_gpl16250va_device(const machine_config &mconfig, const char *tag, device_t *owner, u32 clock, T &&screen_tag) :
		generalplus_gpl16250va_device(mconfig, tag, owner, clock)
	{
		m_screen.set_tag(std::forward<T>(screen_tag));
	}

	generalplus_gpl16250va_device(const machine_config &mconfig, const char *tag, device_t *owner, u32 clock);

protected:
	virtual const tiny_rom_entry *device_rom_region() const override ATTR_COLD;

	virtual void device_add_mconfig(machine_config &config) override ATTR_COLD;

private:
	void gpl16250va_map(address_map &map) ATTR_COLD;
};

DECLARE_DEVICE_TYPE(GPL16220A, generalplus_gpl16220a_device)
DECLARE_DEVICE_TYPE(GPL16230A, generalplus_gpl16230a_device)
DECLARE_DEVICE_TYPE(GPL16240VA, generalplus_gpl16240va_device)
DECLARE_DEVICE_TYPE(GPL16250VA, generalplus_gpl16250va_device)

#endif // MAME_MACHINE_GENERALPLUS_GPL162XX_SOC_H
