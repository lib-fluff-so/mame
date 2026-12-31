// license:BSD-3-Clause
// copyright-holders:David Haywood

// known SoCs
//
// GPL95100UA
// GPL95101UA (101 model again has fewer features)
//
// 'B' models have different timer e/f behavior amongst other changes
// GPL95100UB / GPL95100UB1 (unclear what difference is between UB and UB1)
// GPL95101UB / GPL95101UB1 (101 models have fewer features than 100)
//


#include "emu.h"
#include "generalplus_gpl951xx_soc.h"

#define LOG_SPIFC     (1U << 1)
#define LOG_TFT       (1U << 2)
#define LOG_OTHER     (1U << 3)

#define VERBOSE     (LOG_SPIFC | LOG_OTHER)

#include "logmacro.h"


// SPIFC - the directly mapped SPI interface
// provides 'hardware accelerated' SPI features (composing and sending packets to the SPI device)
// including XIP (eXecute In Place) support for flat view of SPI ROM

void generalplus_gpl951xx_device::recieve_spi_fifo_data(u8 data)
{
	if (m_bytes_in_spifc_rx_fifo < (16 * 2))
	{
		m_spifc_rx_fifo[m_bytes_in_spifc_rx_fifo] = data;
		m_bytes_in_spifc_rx_fifo++;
	}
}

u8 generalplus_gpl951xx_device::get_byte_from_rx_fifo()
{
	if (m_bytes_in_spifc_rx_fifo == 0)
		return 0xff;
	u8 ret = m_spifc_rx_fifo[0];
	{

		for (int i = 1; i < (16 * 2); i++)
		{
			m_spifc_rx_fifo[i - 1] = m_spifc_rx_fifo[i];
		}
		m_spifc_rx_fifo[(16 * 2) - 1] = 0;
		m_bytes_in_spifc_rx_fifo--;
	}
	return ret;
}

// this provides hardware accelerated SPI support, handling much of the underlying SPI
// access, allowing 'easier' use of the device, as well as allowing it to run in XIP
// mode (eXecute In Place) so the CPU can see it as a flat space

// P_SPIFC_Ctrl1

// 15  tx_done
// 14  rx_empty
// 13
// 12
//
// 11
// 10
// 9   ig_clk
// 8   manual
//
// 7   cmio[1]
// 6   cmio[0]
// 5   amio[1]
// 4   amio[0]
//
// 3   mio[1]
// 2   mio[0]
// 1
// 0   back2idle

u16 generalplus_gpl951xx_device::spifc_ctrl_r()
{
	LOGMASKED(LOG_SPIFC, "%s: spifc_ctrl_r\n", machine().describe_context());
	u16 ret = m_spifc_ctrl & 0x1ffe;

	ret |= 0x0001; // back2idle
	ret |= 0x2000; // idle / ready
	if (m_bytes_in_spifc_rx_fifo == 0)
		ret |= 0x4000; // rx_empty
	if (m_spifc_tx_done)
		ret |= 0x8000; // tx_done

	return ret;
}

void generalplus_gpl951xx_device::spifc_ctrl_w(u16 data)
{
	LOGMASKED(LOG_SPIFC, "%s: spifc_ctrl_w %04x\n", machine().describe_context(), data);
	if (data & 0x8000)
		m_spifc_tx_done = false;
	m_spifc_ctrl = data & 0x1ffe;
}

// P_SPIFC_CMD
//
// 15
// 14
// 13  one_cmd
// 12
//
// 11
// 10
//  9  cmd_only
//  8  wo_cmd
//
//  7  wpif_cmd[7]
//  6  wpif_cmd[6]
//  5  wpif_cmd[5]
//  4  wpif_cmd[4]
//
//  3  wpif_cmd[3]
//  2  wpif_cmd[2]
//  1  wpif_cmd[1]
//  0  wpif_cmd[0]

u16 generalplus_gpl951xx_device::spifc_cmd_r()
{
	LOGMASKED(LOG_SPIFC, "%s: spifc_cmd_r\n", machine().describe_context());
	return m_spifc_cmd;
}

void generalplus_gpl951xx_device::spifc_cmd_w(u16 data)
{
	LOGMASKED(LOG_SPIFC, "%s: spifc_cmd_w %02x %02x with param %04x\n", machine().describe_context(), (data & 0xff00) >> 8, data & 0xff, m_spifc_para);

	m_spifc_cmd = data;

	// The command only executes when the manual/controller enable bit is set.
	if (!(m_spifc_ctrl & 0x0100))
		return;

	const u8 cmd = data & 0x00ff;
	u8 flash_cmd = cmd;

	// Keep the host-visible quad/fast read commands, but use the flash's
	// normal READ sequence (no dummy bytes) to match the SPIFC behaviour.
	switch (cmd)
	{
	case 0x0b:
	case 0x13:
	case 0x0c:
	case 0x3b:
	case 0xeb:
	case 0xec:
	case 0xbb:
	case 0xbc:
		flash_cmd = 0x03;
		break;
	case 0x12:
	case 0xad:
		flash_cmd = 0x02;
		break;
	default:
		break;
	}

	m_bytes_in_spifc_rx_fifo = 0;
	m_spifc_write_active = false;
	m_spifc_write_remaining = 0;

	m_spi_reset(1);
	m_spi_out_cmd(flash_cmd);

	bool has_address = false;
	switch (cmd)
	{
	case 0x03: case 0x0b: case 0x13: case 0x0c: case 0x3b: case 0xeb:
	case 0xec: case 0xbb: case 0xbc:
	case 0x02: case 0x12: case 0xad:
	case 0x20: case 0x21: case 0x52: case 0xd8: case 0x60: case 0xc7:
		has_address = true;
		break;
	default:
		break;
	}

	if (has_address)
	{
		auto clock_tx = [this](u8 b) {
			m_spi_out(b);
			if (m_bytes_in_spifc_rx_fifo)
				m_bytes_in_spifc_rx_fifo--;
		};
		clock_tx((m_spifc_addr >> 16) & 0xff);
		clock_tx((m_spifc_addr >> 8) & 0xff);
		clock_tx((m_spifc_addr >> 0) & 0xff);
	}

	if ((cmd == 0x01 || cmd == 0x31 || cmd == 0x02 || cmd == 0x12 || cmd == 0xad) && m_spifc_tx_bc)
	{
		m_spifc_write_active = true;
		m_spifc_write_remaining = m_spifc_tx_bc;
	}

	// clock out the requested number of read bytes
	for (int i = 0; i < m_spifc_rx_bc; i++)
		m_spi_out(0x00);
}

// P_SPIFC_PARA
//
// 15
// 14  wo_enha
// 13  to_addr
// 12  wo_addr
//
// 11  dummy_ck_cnt[3]
// 10  dummy_ck_cnt[2]
// 9   dummy_ck_cnt[1]
// 8   dummy_ck_cnt[0]
//
// 7   enhan_by[7]
// 6   enhan_by[6]
// 5   enhan_by[5]
// 4   enhan_by[4]
//
// 3   enhan_by[4]
// 2   enhan_by[3]
// 1   enhan_by[2]
// 0   enhan_by[1]


u16 generalplus_gpl951xx_device::spifc_para_r()
{
	LOGMASKED(LOG_SPIFC, "%s: spifc_para_r\n", machine().describe_context());
	return m_spifc_para;
}

void generalplus_gpl951xx_device::spifc_para_w(u16 data)
{
	LOGMASKED(LOG_SPIFC, "%s: spifc_para_w %04x\n", machine().describe_context(), data);
	m_spifc_para = data;
}

// P_SPIFC_ADDRL
// 15-0 low 16 bits of SPIF Address

u16 generalplus_gpl951xx_device::spifc_addrl_r()
{
	LOGMASKED(LOG_SPIFC, "%s: spifc_addrl_r\n", machine().describe_context());
	return m_spifc_addr & 0x0000ffff;
}

void generalplus_gpl951xx_device::spifc_addrl_w(u16 data)
{
	LOGMASKED(LOG_SPIFC, "%s: spifc_addrl_w %04x\n", machine().describe_context(), data);
	m_spifc_addr = (m_spifc_addr & 0xffff0000) | data;
}

// P_SPIFC_ADDRH
// 15-0  high 16 bits of SPIF Address

u16 generalplus_gpl951xx_device::spifc_addrh_r()
{
	LOGMASKED(LOG_SPIFC, "%s: spifc_addrh_r\n", machine().describe_context());
	return (m_spifc_addr & 0xffff0000) >> 16;
}

void generalplus_gpl951xx_device::spifc_addrh_w(u16 data)
{
	LOGMASKED(LOG_SPIFC, "%s: spifc_addrh_w %04x\n", machine().describe_context(), data);
	m_spifc_addr = (m_spifc_addr & 0x0000ffff) | (data << 16);
}

u16 generalplus_gpl951xx_device::spifc_txdat_r()
{
	LOGMASKED(LOG_SPIFC, "%s: spifc_txdat_r\n", machine().describe_context());
	return 0xffff;
}

void generalplus_gpl951xx_device::spifc_txdat_w(u16 data)
{
	LOGMASKED(LOG_SPIFC, "%s: spifc_txdat_w %04x\n", machine().describe_context(), data);
	m_spi_out(data & 0xff);
	if (m_bytes_in_spifc_rx_fifo)
		m_bytes_in_spifc_rx_fifo--;
	if (m_spifc_write_active)
	{
		m_spifc_tx_done = true;
		if (m_spifc_write_remaining && --m_spifc_write_remaining == 0)
			m_spifc_write_active = false;
	}
}

// P_SPIFC_RX_Data
//
// 15-0  2 bytes of RX_Data
//
// write the register once before reading the register once

u16 generalplus_gpl951xx_device::spifc_rxdat_r()
{
	LOGMASKED(LOG_SPIFC, "%s: spifc_rxdat_r\n", machine().describe_context());

	/*
	for bfpacman

	after auto command bite spifc_cmd_w is set to 9f (ident)

	at 672 R1 will be xx00 (results from device)
	R2 will be xxxx (results from device)

	continuing to 232 it restores these values and it checks if R1 is 0000 (it shouldn't be)

	at 237 it gets a value of C814 from 0d69 (RAM) and puts it in R1
	at 239 is compares R1 with R2
	*/

	return m_spifc_rx_read_latch;
}


void generalplus_gpl951xx_device::spifc_rxdat_w(u16 data)
{
	// write here to latch a word from the fifo into the read register
	u16 word = get_byte_from_rx_fifo();
	word = (get_byte_from_rx_fifo() << 8) | word;

	m_spifc_rx_read_latch = word;
}


// P_SPIFC_TX_BC - SPIFC TX byte count register
//
// 15-9 unused
// 8-0  9-bit byte count (TX_BC)

u16 generalplus_gpl951xx_device::spifc_tx_bc_r()
{
	LOGMASKED(LOG_SPIFC, "%s: spifc_tx_bc_r\n", machine().describe_context());
	return m_spifc_tx_bc;
}

void generalplus_gpl951xx_device::spifc_tx_bc_w(u16 data)
{
	LOGMASKED(LOG_SPIFC, "%s: spifc_tx_bc_w %04x\n", machine().describe_context(), data);
	m_spifc_tx_bc = data;
}

// P_SPIFC_RX_BC - SPIFC RX byte count register
//
// 15-9 unused
// 8-0  9-bit byte count (RX_BC)

u16 generalplus_gpl951xx_device::spifc_rx_bc_r()
{
	LOGMASKED(LOG_SPIFC, "%s: spifc_rx_bc_r\n", machine().describe_context());
	return m_spifc_rx_bc;
}

void generalplus_gpl951xx_device::spifc_rx_bc_w(u16 data)
{
	LOGMASKED(LOG_SPIFC, "%s: spifc_rx_bc_w %04x\n", machine().describe_context(), data);
	m_spifc_rx_bc = data;
}

u16 generalplus_gpl951xx_device::spifc_timing_r()
{
	LOGMASKED(LOG_SPIFC, "%s: spifc_timing_r\n", machine().describe_context());
	return m_spifc_timing;
}

void generalplus_gpl951xx_device::spifc_timing_w(u16 data)
{
	LOGMASKED(LOG_SPIFC, "%s: spifc_timing_w %04x\n", machine().describe_context(), data);
	m_spifc_timing = data;
}

// P_SPIFC_Ctrl2
//
// 15-8  Ear[7:0] - Extend address range from 24 bits to 32-bits
// 7-1
// 0     en - SPF flash controller enable

u16 generalplus_gpl951xx_device::spifc_ctrl2_r()
{
	LOGMASKED(LOG_SPIFC, "%s: spifc_ctrl2_r\n", machine().describe_context());
	return m_spifc_ctrl2;
}

void generalplus_gpl951xx_device::spifc_ctrl2_w(u16 data)
{
	LOGMASKED(LOG_SPIFC, "%s: spifc_ctrl2_w %04x\n", machine().describe_context(), data);
	m_spifc_ctrl2 = data;
}

u16 generalplus_gpl951xx_device::spi_improve_r()
{
	LOGMASKED(LOG_SPIFC, "%s: spi_improve_r\n", machine().describe_context());
	return 0x0000;
}

void generalplus_gpl951xx_device::spi_improve_w(u16 data)
{
	LOGMASKED(LOG_SPIFC, "%s: spi_improve_w %04x\n", machine().describe_context(), data);
}

// Other bits

void generalplus_gpl951xx_device::pm_ctrl_w(u16 data)
{
	LOGMASKED(LOG_SPIFC, "%s: pm_ctrl_w %04x\n", machine().describe_context(), data);
}

u16 generalplus_gpl951xx_device::pllsel_r()
{
	logerror("%s: pllsel_r\n", machine().describe_context());
	return m_pllchange;
}

void generalplus_gpl951xx_device::pllsel_w(u16 data)
{
	// very similar to pllchange on GPL162xx, but with extra SPI bits
	logerror("%s: generalplus_gpl951xx_device::pllsel_w %04x\n", machine().describe_context(), data);
	m_pllchange = data;
}

u16 generalplus_gpl951xx_device::byte_swap_r()
{
	return m_byteswap;
}

void generalplus_gpl951xx_device::byte_swap_w(u16 data)
{
	// words read from ROM are written here during the checksum routine in RAM, and must
	// be shifted for the checksum to pass.
	m_byteswap = data >> 8;
}

void generalplus_gpl951xx_device::device_start()
{
	unsp_20_device::device_start();

	save_item(NAME(m_byteswap));
	save_item(NAME(m_timer_ctrl));
	save_item(NAME(m_timer_preload));
	save_item(NAME(m_timer_reload));
	save_item(NAME(m_timer_src_hz));
	save_item(NAME(m_spifc_ctrl));
	save_item(NAME(m_spifc_ctrl2));
	save_item(NAME(m_spifc_addr));
	save_item(NAME(m_spifc_cmd));
	save_item(NAME(m_spifc_para));
	save_item(NAME(m_spifc_rx_bc));
	save_item(NAME(m_spifc_tx_bc));
	save_item(NAME(m_spifc_timing));
	save_item(NAME(m_bytes_in_spifc_rx_fifo));
	save_item(NAME(m_spi_bank));
	save_item(NAME(m_memmode_wcmd));
	save_item(NAME(m_spifc_rx_fifo));
	save_item(NAME(m_spifc_rx_read_latch));
	save_item(NAME(m_spifc_tx_done));
	save_item(NAME(m_spifc_write_active));
	save_item(NAME(m_spifc_write_remaining));
	save_item(NAME(m_io_dir));
	save_item(NAME(m_io_attrib));
	save_item(NAME(m_io_buf));
	save_item(NAME(m_io_data_latch));
	save_item(NAME(m_io_drv));
	save_item(NAME(m_io_mux));
	save_item(NAME(m_io_latch));
	save_item(NAME(m_io_keyen));
	save_item(NAME(m_kcien));
	save_item(NAME(m_kcifc));
	save_item(NAME(m_keychange_prev));
	save_item(NAME(m_halt_ctrl));
	save_item(NAME(m_halt_active));
	save_item(NAME(m_wdog_ctrl));
	save_item(NAME(m_wdog_flags));
	save_item(NAME(m_wdog_count));
	save_item(NAME(m_wdog_last_update));
	save_item(NAME(m_wdog_pending));
	save_item(NAME(m_wdog_reset_kind));
	save_item(NAME(m_sys_ctrl));
	save_item(NAME(m_clock_ctrl));
	save_item(NAME(m_782x));
	save_item(NAME(m_782d));
	save_item(NAME(m_7835));
	save_item(NAME(m_cache_ctrl));
	save_item(NAME(m_int_priority_1));
	save_item(NAME(m_int_priority_2));
	save_item(NAME(m_int_priority_3));
	save_item(NAME(m_misc_int_ctrl));
	save_item(NAME(m_pllchange));
	save_item(NAME(m_tft_rgb_ctrl));
	save_item(NAME(m_analog_regs));

	//set_vectorbase(0x8ff8); // uses vectors in the SPI space for IRQs
	set_bootvectorbase(0x8ff8); // uses vector in internal ROM for boot
}

void generalplus_gpl951xx_device::device_reset()
{
	if (m_halt_active)
	{
		m_halt_active = false;
		resume(SUSPEND_REASON_HALT);
	}
	unsp_20_device::device_reset();
	m_spg_video->reset();
	m_spg_video->set_disallow_resolution_control();

	m_byteswap = 0;

	for (int i = 0; i < 8; i++)
	{
		m_timer_ctrl[i] = 0;
		m_timer_preload[i] = 0;
		m_timer[i]->adjust(attotime::never);
	}
	for (int i = 0; i < 6; i++)
	{
		m_timer_reload[i] = 0;
		m_timer_src_hz[i] = 0;
	}

	m_spifc_ctrl = 0;
	m_spifc_ctrl2 = 0;
	m_spifc_addr = 0;
	m_spifc_cmd = 0;
	m_spifc_para = 0;
	m_spifc_rx_bc = 0;
	m_spifc_tx_bc = 0;
	m_spifc_timing = 0;
	m_bytes_in_spifc_rx_fifo = 0;
	m_spifc_rx_read_latch = 0xffff;
	m_spifc_tx_done = false;
	m_spifc_write_active = false;
	m_spifc_write_remaining = 0;
	m_memmode_wcmd = 0;
	m_spi_bank = 0;
	m_sys_ctrl = 0;
	m_clock_ctrl = 0;
	m_cache_ctrl = 0;
	for (int i = 0; i < 5; i++)
		m_782x[i] = 0;
	m_782d = 0;
	m_7835 = 0;
	m_int_priority_1 = 0;
	m_int_priority_2 = 0;
	m_int_priority_3 = 0;
	m_misc_int_ctrl = 0;
	m_pllchange = 0;
	m_tft_rgb_ctrl = 0;

	for (int i = 0; i < 6; i++)
	{
		m_io_dir[i] = 0;
		m_io_attrib[i] = 0;
		m_io_buf[i] = 0;
		m_io_data_latch[i] = 0;
		m_io_drv[i] = 0;
		m_io_mux[i] = 0;
		m_io_latch[i] = 0;
		m_io_keyen[i] = 0;
	}

	for (int i = 0; i < 4; i++)
	{
		m_kcien[i] = 0;
		m_kcifc[i] = 0;
		m_keychange_prev[i] = 0;
	}
	m_halt_ctrl = 0;
	m_halt_active = false;

	m_wdog_ctrl = 0;
	m_wdog_count = 0.0;
	m_wdog_last_update = attotime::never;
	m_wdog_pending = 0;
	m_wdog_reset_kind = 0;
	m_wdog_timer->adjust(attotime::never);
	m_wdog_reset_timer->adjust(attotime::never);

	m_analog_regs.fill(0);
	m_analog_regs[0x02] = 0x8700; // healthy battery sample
	m_analog_regs[0x04] = 0x8700;

	for (int i = 0; i < 16 * 2; i++)
		m_spifc_rx_fifo[i] = 0;
}

// Timers

void generalplus_gpl951xx_device::dac_0_w(uint16_t data)
{
	m_dac0->write(data);
}

void generalplus_gpl951xx_device::dac_1_w(uint16_t data)
{
	m_dac1->write(data);
}

// Other timers are more generic
// although timers e and f have different behavior depending on SoC

template<int Timer>
u16 generalplus_gpl951xx_device::timer_ctrl_r()
{
	logerror("%s: timer%c_ctrl_r\n", machine().describe_context(), 'a'+Timer);
	return m_timer_ctrl[Timer];
}

template<int Timer>
void generalplus_gpl951xx_device::timer_ctrl_w(u16 data)
{
	char const *const SRCB_NAME[8] =
	{
		"2048Hz",
		"1024Hz",
		"256Hz",
		"TimeBaseB",
		"TimeBaseA",
		"(logic low)",
		"(logic high)",
		"EXT1 with pre-scaler"
	};

	char const *const SRCA_NAME[16] =
	{
		"SYSCLK/2",
		"SYSCLK/256",
		"32768Hz",
		"8192Hz",
		"4096Hz",
		"(logic high)",
		"Timer Overflow",
		"EXT0 with pre-scaler",
		"(logic low)",
		"9: reserved",
		"a: reserved",
		"b: reserved",
		"c: reserved",
		"d: reserved",
		"e: reserved",
		"f: reserved"
	};

	u8 tmxif_clear = (data & 0x8000) >> 15;
	u8 tmxie = (data & 0x4000) >> 14;
	u8 tmxen = (data & 0x2000) >> 13;
	u8 ext0sel = (data & 0x0c00) >> 10;
	u8 ext1sel = (data & 0x0300) >> 8;
	u8 srcbsel = (data & 0x0070) >> 4;
	u8 srcasel = (data & 0x000f) >> 0;

	logerror("%s: timer%c_ctrl_w %04x (tmxif_clear %01x) (interrupt enabled %01x) (timer enabled %01x) (ext0sel %01x) (ext1sel %01x) (srcbsel %01x) (srcasel %01x)\n",
			machine().describe_context(), 'a'+Timer, data,
			tmxif_clear, tmxie, tmxen, ext0sel, ext1sel, SRCB_NAME[srcbsel], SRCA_NAME[srcasel]);

	if constexpr (Timer < 6)
	{
		const u16 old_ctrl = m_timer_ctrl[Timer];
		const bool was_en = (old_ctrl & 0x2000) != 0;
		u16 nc = (old_ctrl & 0x8000) | (data & 0x7f7f);
		if (data & 0x8000)
			nc &= ~0x8000;
		m_timer_ctrl[Timer] = nc;
		if (!was_en && (nc & 0x2000))
		{
			m_timer_reload[Timer] = m_timer_preload[Timer];
			timer_reschedule(Timer);
		}
		else if (!(nc & 0x2000))
		{
			m_timer[Timer]->adjust(attotime::never);
			m_timer_src_hz[Timer] = 0;
		}
		else if (((old_ctrl ^ nc) & 0x3fff) != 0)
		{
			// Source/enable configuration changed; IF/IE-only writes keep counting.
			timer_reschedule(Timer);
		}
	}
	else
	{
		if (data & 0x8000)
			m_timer_ctrl[Timer] &= 0x7fff;

		if ((data & 0x2000) != (m_timer_ctrl[Timer] & 0x2000))
		{
			if (data & 0x2000)
			{
				// Timer G/H drive the audio FIFO service.
				if (Timer == 6)
					m_timer[Timer]->adjust(attotime::zero, 0, attotime::from_hz(8000));
				else
					m_timer[Timer]->adjust(attotime::zero, 0, attotime::from_hz(1000));
			}
			else
			{
				m_timer[Timer]->adjust(attotime::never);
			}
		}
		m_timer_ctrl[Timer] = (m_timer_ctrl[Timer] & 0x8000) | (data & 0x7fff);
	}
	update_interrupts(1);
}

template<int Timer>
u16 generalplus_gpl951xx_device::timer_preload_r()
{
	logerror("%s: timer%c_preload_r\n", machine().describe_context(), 'a'+Timer);
	return m_timer_preload[Timer];
}

template<int Timer>
void generalplus_gpl951xx_device::timer_preload_w(u16 data)
{
	logerror("%s: timer%c_preload_w %04x\n", machine().describe_context(), 'a'+Timer, data);
	m_timer_preload[Timer] = data;
	if constexpr (Timer < 6)
	{
		if (m_timer_ctrl[Timer] & 0x2000)
		{
			m_timer_reload[Timer] = data;
			timer_reschedule(Timer);
		}
		else
		{
			m_timer_reload[Timer] = data;
		}
	}
}



// P_Timerx_CCPB_Ctrl
//
// 15  CCPBxEN[1]  - 00 = CCPB Mode Disabled, 01 = Capture Enabled, 10 = Comparison Enabled, 11 = PWM/BAM Enabled
// 14  CCPBxEN[0]
// 13
// 12
//
// 11
// 10
//  9  CAPxSEL[1]  - 00 = every falling, 01 = every rising, 10/11 = reserved
//  8  CAPxSEL[0]
//
//  7
//  6
//  5  CMPxSEL[1] - 00 = high pulse on CCPB, 01 = low pulse on CCPB, 10 = unaffected on CCPB, 11 = reserved
//  4  CMPxSEL[0]
//
//  3
//  2
//  1  PWMxSEL[1] - 00 = PWM mode/NRO output, 01 = PWM mode/NRZ output, 10 = BAM mode/NRO output, 11 = BAM mode/NRZ output
//  0  PWMxSEL[0]

template<int Timer>
void generalplus_gpl951xx_device::timer_ccpb_ctrl_w(u16 data)
{
	logerror("%s: timer%c_ccpb_ctrl_w %04x\n", machine().describe_context(), 'a'+Timer, data);
}

u32 generalplus_gpl951xx_device::timer_source_hz(int timer) const
{
	const u16 ctrl = m_timer_ctrl[timer];
	if (!(ctrl & 0x2000))
		return 0;
	// Timers E/F use the doubled system clock source (SYSdiv2 = 48MHz at the
	// 96MHz PLL setting); Timers A-D use the regular 48/12 MHz base.
	const bool high_clock = (m_clock_ctrl & 0x8000) != 0;
	const u32 sys = (timer >= 4)
		? (high_clock ? 96000000u : 24000000u)
		: (high_clock ? 48000000u : 12000000u);
	const unsigned a = ctrl & 0x000f;
	const unsigned b = (ctrl >> 4) & 7;
	if (b == 6) // group B = logic 1: source A
	{
		switch (a)
		{
		case 0x0: return sys / 2;
		case 0x1: return sys / 256;
		case 0x2: return 32768;
		case 0x3: return 8192;
		case 0x4: return 4096;
		default: return 0;
		}
	}
	if (a == 5) // group A = logic 1: source B
	{
		switch (b)
		{
		case 0: return 2048;
		case 1: return 1024;
		case 2: return 256;
		default: return 0;
		}
	}
	return 0;
}

void generalplus_gpl951xx_device::timer_reschedule(int timer)
{
	const u32 hz = timer_source_hz(timer);
	m_timer_src_hz[timer] = hz;
	if (!hz)
	{
		m_timer[timer]->adjust(attotime::never);
		return;
	}
	const u32 ticks = 0x10000u - m_timer_reload[timer];
	m_timer[timer]->adjust(attotime::from_double(double(ticks) / double(hz)));
}

void generalplus_gpl951xx_device::timer_tick(int timer)
{
	if (!(m_timer_ctrl[timer] & 0x2000))
		return;
	m_timer_ctrl[timer] |= 0x8000; // IF
	m_timer_reload[timer] = m_timer_preload[timer];
	update_interrupts(1);
	timer_reschedule(timer);
	if (timer > 0)
	{
		const u16 pc = m_timer_ctrl[timer - 1];
		if ((pc & 0x2000) && (pc & 0x000f) == 0x0006 && ((pc >> 4) & 7) == 6)
			timer_tick(timer - 1);
	}
}

template<int Timer>
u16 generalplus_gpl951xx_device::timer_upcount_r()
{
	logerror("%s: timer%c_upcount_r\n", machine().describe_context(), 'a'+Timer);
	if constexpr (Timer < 6)
	{
		if (!(m_timer_ctrl[Timer] & 0x2000) || !m_timer_src_hz[Timer])
			return m_timer_reload[Timer];
		const double elapsed = m_timer[Timer]->elapsed().as_double();
		const u64 ticks = u64(elapsed * double(m_timer_src_hz[Timer]));
		return u16(m_timer_reload[Timer] + ticks);
	}
	return machine().rand();
}



u16 generalplus_gpl951xx_device::i2c_ctrl_r()
{
	logerror("%s: i2c_ctrl_r\n", machine().describe_context());
	return machine().rand();
}

u16 generalplus_gpl951xx_device::i2c_status_r()
{
	logerror("%s: i2c_status_r\n", machine().describe_context());
	return machine().rand();
}

// TFT

// 15
// 14
// 13
// 12
//
// 11
// 10
//  9
//  8
//
//  7  MEM_STATE[3] or HSTS[1] - horizontal status register
//  6  MEM_STATE[2] or HSTS[0]
//  5  MEM_STATE[1] or VSTS[1] - vertical status register
//  4  MEM_STATE[0] or VSTS[0]
//
//  3
//  2
//  1  Frame Interrupt Occured
//  0

u16 generalplus_gpl951xx_device::tft_status_r()
{
	u16 ret = 0x0000;
	LOGMASKED(LOG_TFT, "%s: tft_status_r\n", machine().describe_context());
	return ret;
}

// 15  VSU
// 14  INLA
// 13  BEN
// 12  HCMP
//
// 11  DINV
// 10  CINV
//  9  HINV
//  8  VINV
//
//  7  MODE[3]
//  6  MODE[2]
//  5  MODE[1]
//  4  MODE[0]
//
//  3  CLK_SEL[2]
//  2  CLK_SEL[1]
//  1  CLK_SEL[0]
//  0  TFTEN

void generalplus_gpl951xx_device::tft_ctrl_w(u16 data)
{
	u8 vsu   = (data & 0x8000) >> 15;
	u8 inla  = (data & 0x4000) >> 14;
	u8 ben   = (data & 0x2000) >> 13;
	u8 hcmp  = (data & 0x1000) >> 12;
	u8 dinv  = (data & 0x0800) >> 11;
	u8 cinv  = (data & 0x0400) >> 10;
	u8 hinv  = (data & 0x0200) >> 9;
	u8 vinv  = (data & 0x0100) >> 8;
	u8 mode  = (data & 0x00f0) >> 4;
	u8 clk_s = (data & 0x000e) >> 1;
	u8 tften = (data & 0x0001) >> 0;

	static char const *const modenames[16] =
	{
		"0: UPS051 mode",
		"1: UPS052 mode",
		"2: CCIR656 mode",
		"3: PARALLEL mode",
		"4: TOCN mode",
		"5: reserved",
		"6: reserved",
		"7: reserved",
		"8: I80 CMD write",
		"9: I80 CMD read",
		"a: I80 DATA write",
		"b: I80 DATA read",
		"c: I80 Continuous mode",
		"d: I80 Single mode",
		"e: reserved",
		"f: reserved"
	};

	LOGMASKED(LOG_TFT, "%s: tft_ctrl_w %04x (vsa %1x inla %1x ben %1x hcmp %1x dinv %1x cinv %1x hinv %1x vinv %1x mode (%s) clck_s %1x tft_en %1x\n", machine().describe_context(), data,
		vsu, inla, ben, hcmp, dinv, cinv, hinv, vinv, modenames[mode], clk_s, tften);

	if (tften)
	{
		if (mode == 0x8)
			m_i80_cmd_out(m_memmode_wcmd);
		else if (mode == 0x0a)
			m_i80_data_out(m_memmode_wcmd);
	}
}

void generalplus_gpl951xx_device::tft_memmode_wcmd_w(u16 data)
{
	LOGMASKED(LOG_TFT, "%s: tft_memmode_wcmd_w %04x\n", machine().describe_context(), data);
	m_memmode_wcmd = data;
}


u16 generalplus_gpl951xx_device::tft_rgb_ctrl_r()
{
	LOGMASKED(LOG_TFT, "%s: tft_rgb_ctrl_r\n", machine().describe_context());
	return m_tft_rgb_ctrl;
}

void generalplus_gpl951xx_device::tft_rgb_ctrl_w(u16 data)
{
	LOGMASKED(LOG_TFT, "%s: tft_rgb_ctrl_w %04x\n", machine().describe_context(), data);
	m_tft_rgb_ctrl = data;
}

void generalplus_gpl951xx_device::tft_v_width_w(u16 data)
{
	LOGMASKED(LOG_TFT, "%s: tft_v_width_w %04x\n", machine().describe_context(), data);
}

void generalplus_gpl951xx_device::tft_vsync_setup_w(u16 data)
{
	LOGMASKED(LOG_TFT, "%s: tft_vsync_setup_w %04x\n", machine().describe_context(), data);
}

void generalplus_gpl951xx_device::tft_v_start_w(u16 data)
{
	LOGMASKED(LOG_TFT, "%s: tft_v_start_w %04x\n", machine().describe_context(), data);
}

void generalplus_gpl951xx_device::tft_v_end_w(u16 data)
{
	LOGMASKED(LOG_TFT, "%s: tft_v_end_w %04x\n", machine().describe_context(), data);
}

void generalplus_gpl951xx_device::tft_h_width_w(u16 data)
{
	LOGMASKED(LOG_TFT, "%s: tft_h_width_w %04x\n", machine().describe_context(), data);
}

void generalplus_gpl951xx_device::tft_hsync_setup_w(u16 data)
{
	LOGMASKED(LOG_TFT, "%s: tft_hsync_setup_w %04x\n", machine().describe_context(), data);
}

void generalplus_gpl951xx_device::tft_h_start_w(u16 data)
{
	LOGMASKED(LOG_TFT, "%s: tft_h_start_w %04x\n", machine().describe_context(), data);
}

void generalplus_gpl951xx_device::tft_h_end_w(u16 data)
{
	LOGMASKED(LOG_TFT, "%s: tft_h_end_w %04x\n", machine().describe_context(), data);
}

void generalplus_gpl951xx_device::tft_v_show_start_w(u16 data)
{
	LOGMASKED(LOG_TFT, "%s: tft_v_show_start_w %04x\n", machine().describe_context(), data);
}

void generalplus_gpl951xx_device::tft_v_show_end_w(u16 data)
{
	LOGMASKED(LOG_TFT, "%s: tft_v_show_end_w %04x\n", machine().describe_context(), data);
}

void generalplus_gpl951xx_device::tft_h_show_start_w(u16 data)
{
	LOGMASKED(LOG_TFT, "%s: tft_h_show_start_w %04x\n", machine().describe_context(), data);
}

void generalplus_gpl951xx_device::tft_h_show_end_w(u16 data)
{
	LOGMASKED(LOG_TFT, "%s: tft_h_show_end_w %04x\n", machine().describe_context(), data);
}

void generalplus_gpl951xx_device::free_height_w(u16 data)
{
	LOGMASKED(LOG_TFT, "%s: free_height_w %04x\n", machine().describe_context(), data);
}

void generalplus_gpl951xx_device::free_width_w(u16 data)
{
	LOGMASKED(LOG_TFT, "%s: free_width_w %04x\n", machine().describe_context(), data);
}

//

u16 generalplus_gpl951xx_device::spi_bank_r()
{
	LOGMASKED(LOG_SPIFC, "%s: spi_bank_r\n", machine().describe_context());
	return m_spi_bank;
}

void generalplus_gpl951xx_device::spi_bank_w(u16 data)
{
	LOGMASKED(LOG_SPIFC, "%s: spi_bank_w %04x\n", machine().describe_context(), data);
	m_spi_bank = data;
}

template<int Timer>
TIMER_DEVICE_CALLBACK_MEMBER(generalplus_gpl951xx_device::timer_cb)
{
	if constexpr (Timer < 6)
	{
		timer_tick(Timer);
	}
	else
	{
		m_timer_ctrl[Timer] |= 0x8000;
		update_interrupts(1);

		if (Timer == 6)
			m_gpl_chx->process_cha_fifo(); // is cha hardwired to timerg overflow?
		else if (Timer == 7)
			m_gpl_chx->process_chb_fifo(); // is chb hardwired to timerh overflow?
	}
}


u16 generalplus_gpl951xx_device::analog_r(offs_t offset)
{
	if (offset >= m_analog_regs.size())
		return 0x0000;
	u16 v = m_analog_regs[offset];
	switch (offset)
	{
	case 0x01: // P_MADC_Ctrl: conversion always completes, no errors
		return (v & ~0x0030) | 0x8080; // ReadyFlag + Ready
	case 0x02: // P_MADC_Data
	case 0x04: // P_ASADC_Data
		return v;
	case 0x11: // P_MICGAIN_Ctrl
		return v | 0x0080;
	default:
		return v;
	}
}

void generalplus_gpl951xx_device::analog_w(offs_t offset, u16 data)
{
	if (offset >= m_analog_regs.size())
		return;
	switch (offset)
	{
	case 0x00: // P_ADC_Setup
		m_analog_regs[offset] = data;
		break;
	case 0x01: // P_MADC_Ctrl
		m_analog_regs[offset] = data;
		if (data & 0x0040) // ManualStart: complete immediately with a healthy battery sample
		{
			m_analog_regs[0x02] = 0x8700;
			m_analog_regs[offset] |= 0x8080;
		}
		if (data & 0x8000) // write-1-clear ReadyFlag/INT style bit
			m_analog_regs[offset] &= ~0x8000;
		if (data & 0x0080)
			m_analog_regs[offset] &= ~0x0080;
		break;
	case 0x02: // P_MADC_Data is read-only
	case 0x04: // P_ASADC_Data is read-only
		break;
	default:
		m_analog_regs[offset] = data;
		break;
	}
}

u16 generalplus_gpl951xx_device::system_ctrl_7802_r()
{
	// P_PwrKey_State: C_PWR_High (power key held / unit powered on)
	LOGMASKED(LOG_OTHER, "%s: system_ctrl_7802_r\n", machine().describe_context());
	return 0x0001;
}

// P_HALT (0x780d): writing a halt command while a key change interrupt is
// enabled suspends the CPU until the key change controller latches a flag.
u16 generalplus_gpl951xx_device::halt_ctrl_r()
{
	LOGMASKED(LOG_OTHER, "%s: halt_ctrl_r\n", machine().describe_context());
	return m_halt_ctrl;
}

void generalplus_gpl951xx_device::halt_ctrl_w(u16 data)
{
	LOGMASKED(LOG_OTHER, "%s: halt_ctrl_w %04x\n", machine().describe_context(), data);
	m_halt_ctrl = data;
	if (((data & 0xff00) == 0x5000) && (m_kcien[0] | m_kcien[1] | m_kcien[2] | m_kcien[3]) && !m_halt_active)
	{
		m_halt_active = true;
		suspend(SUSPEND_REASON_HALT, true);
	}
}

u16 generalplus_gpl951xx_device::keychange_port_pins(unsigned port)
{
	if (m_key_matrix_mode)
	{
		switch (port)
		{
		case 0: // Port B key lines
			return m_port_in[1]() & 0x003e;
		case 1: // Port C key lines (punifrnd pet keys)
			return m_key_matrix_punifrnd ? (m_port_in[2]() & 0x1e00) : 0x0000;
		case 3: // Port F key lines
			return m_port_in[5]() & 0xe000;
		default:
			return 0x0000;
		}
	}

	// Key change ports are IOAB, IOC, IOE and IOF.
	switch (port)
	{
	case 0: return m_port_in[1]();
	case 1: return m_port_in[2]();
	case 2: return m_port_in[4]();
	case 3: return m_port_in[5]();
	default: return 0x0000;
	}
}

u16 generalplus_gpl951xx_device::keychange_enable_r(offs_t offset)
{
	if (offset >= 4)
		return 0x0000;
	return m_kcien[offset];
}

void generalplus_gpl951xx_device::keychange_enable_w(offs_t offset, u16 data)
{
	if (offset >= 4)
		return;
	m_kcien[offset] = data;
	m_keychange_prev[offset] = keychange_port_pins(offset);
}

u16 generalplus_gpl951xx_device::keychange_flag_r(offs_t offset)
{
	if (offset >= 4)
		return 0x0000;
	keychange_update();
	return m_kcifc[offset];
}

void generalplus_gpl951xx_device::keychange_flag_w(offs_t offset, u16 data)
{
	if (offset >= 4)
		return;
	// write 1 clears the latched key change flag
	m_kcifc[offset] &= ~data;
}

void generalplus_gpl951xx_device::keychange_update()
{
	for (unsigned p = 0; p < 4; ++p)
	{
		if (!m_kcien[p])
		{
			m_keychange_prev[p] = keychange_port_pins(p);
			continue;
		}
		const u16 pins = keychange_port_pins(p);
		u16 mask = m_kcien[p];
		if (p == 0)
			mask >>= 8; // P_IOAB_KCIEN bits 8..15 select Port B pins
		const u16 changed = (pins ^ m_keychange_prev[p]) & mask;
		if (changed)
		{
			m_kcifc[p] |= (p == 0) ? u16(changed << 8) : changed;
			m_keychange_prev[p] = pins;
		}
	}
	if (m_halt_active && (m_kcifc[0] | m_kcifc[1] | m_kcifc[2] | m_kcifc[3]))
	{
		m_halt_active = false;
		resume(SUSPEND_REASON_HALT);
	}
}

TIMER_DEVICE_CALLBACK_MEMBER(generalplus_gpl951xx_device::keychange_tick)
{
	if (m_kcien[0] | m_kcien[1] | m_kcien[2] | m_kcien[3])
		keychange_update();
}

template<int Port>
u16 generalplus_gpl951xx_device::io_data_r()
{
	LOGMASKED(LOG_OTHER, "%s: generalplus_gpl951xx_device::io_%c_data_r\n", machine().describe_context(), 'a' + Port);
	if constexpr (Port == 1)
	{
		if (m_key_matrix_mode)
			return (m_io_buf[1] & 0x0041) | (m_port_in[1]() & 0x003e);
	}
	else if constexpr (Port == 5)
	{
		if (m_key_matrix_mode)
			return (m_io_data_latch[5] & 0x1fff) | (m_port_in[5]() & 0xe000);
	}
	else if constexpr (Port == 2)
	{
		if (m_key_matrix_punifrnd)
			return (m_io_data_latch[2] & ~0x1e00) | (m_port_in[2]() & 0x1e00);
	}
	return m_port_in[Port]();
}

template<int Port>
void generalplus_gpl951xx_device::io_data_w(u16 data)
{
	LOGMASKED(LOG_OTHER, "%s: generalplus_gpl951xx_device::io_%c_data_w %04x\n", machine().describe_context(), 'a' + Port, data);
	if constexpr (Port == 1)
	{
		if (m_key_matrix_mode)
		{
			m_io_buf[1] = (m_io_buf[1] & ~0x0041) | (data & 0x0041);
			return;
		}
	}
	else if constexpr (Port == 5)
	{
		if (m_key_matrix_mode)
		{
			m_io_data_latch[5] = data & 0x1fff;
			return;
		}
	}
	else if constexpr (Port == 2)
	{
		if (m_key_matrix_punifrnd)
		{
			m_io_data_latch[2] = data;
			return;
		}
	}
	m_port_out[Port](data);
}

template<int Port>
u16 generalplus_gpl951xx_device::io_buffer_r()
{
	LOGMASKED(LOG_OTHER, "%s: generalplus_gpl951xx_device::io_%c_buffer_r\n", machine().describe_context(), 'a' + Port);
	if constexpr (Port == 1)
	{
		if (m_key_matrix_mode)
			return m_io_buf[1];
	}
	else if constexpr (Port == 5)
	{
		if (m_key_matrix_mode)
			return m_io_buf[5];
	}
	return m_port_in[Port]();
}

template<int Port>
void generalplus_gpl951xx_device::io_buffer_w(u16 data)
{
	LOGMASKED(LOG_OTHER, "%s: generalplus_gpl951xx_device::io_%c_buffer_w %04x\n", machine().describe_context(), 'a' + Port, data);
	if constexpr (Port == 1)
	{
		if (m_key_matrix_mode)
		{
			m_io_buf[1] = data;
			return;
		}
	}
	else if constexpr (Port == 5)
	{
		if (m_key_matrix_mode)
		{
			m_io_buf[5] = data;
			return;
		}
	}
	m_port_out[Port](data);
}

template<int Port>
u16 generalplus_gpl951xx_device::io_dir_r()
{
	LOGMASKED(LOG_OTHER, "%s: generalplus_gpl951xx_device::io_%c_dir_r\n", machine().describe_context(), 'a' + Port);
	return m_io_dir[Port];
}

template<int Port>
void generalplus_gpl951xx_device::io_dir_w(u16 data)
{
	LOGMASKED(LOG_OTHER, "%s: generalplus_gpl951xx_device::io_%c_dir_w %04x\n", machine().describe_context(), 'a' + Port, data);
	m_io_dir[Port] = data;
}

template<int Port>
u16 generalplus_gpl951xx_device::io_attrib_r()
{
	LOGMASKED(LOG_OTHER, "%s: generalplus_gpl951xx_device::io_%c_attrib_r\n", machine().describe_context(), 'a' + Port);
	return m_io_attrib[Port];
}

template<int Port>
void generalplus_gpl951xx_device::io_attrib_w(u16 data)
{
	LOGMASKED(LOG_OTHER, "%s: generalplus_gpl951xx_device::io_%c_attrib_w %04x\n", machine().describe_context(), 'a' + Port, data);
	m_io_attrib[Port] = data;
}

template<int Port>
u16 generalplus_gpl951xx_device::io_drv_r()
{
	LOGMASKED(LOG_OTHER, "%s: generalplus_gpl951xx_device::io_%c_drv_r\n", machine().describe_context(), 'a' + Port);
	return m_io_drv[Port];
}

template<int Port>
void generalplus_gpl951xx_device::io_drv_w(u16 data)
{
	LOGMASKED(LOG_OTHER, "%s: generalplus_gpl951xx_device::io_%c_drv_w %04x\n", machine().describe_context(), 'a' + Port, data);
	m_io_drv[Port] = data;
}

template<int Port>
u16 generalplus_gpl951xx_device::io_mux_r()
{
	LOGMASKED(LOG_OTHER, "%s: generalplus_gpl951xx_device::io_%c_mux_r\n", machine().describe_context(), 'a' + Port);
	return m_io_mux[Port];
}

template<int Port>
void generalplus_gpl951xx_device::io_mux_w(u16 data)
{
	LOGMASKED(LOG_OTHER, "%s: generalplus_gpl951xx_device::io_%c_mux_w %04x\n", machine().describe_context(), 'a' + Port, data);
	m_io_mux[Port] = data;
}

template<int Port>
u16 generalplus_gpl951xx_device::io_latch_r()
{
	LOGMASKED(LOG_OTHER, "%s: generalplus_gpl951xx_device::io_%c_latch_r\n", machine().describe_context(), 'a' + Port);
	if (m_key_matrix_mode && (Port == 1 || Port == 5))
		return io_data_r<Port>();
	return m_io_latch[Port];
}

template<int Port>
void generalplus_gpl951xx_device::io_latch_w(u16 data)
{
	LOGMASKED(LOG_OTHER, "%s: generalplus_gpl951xx_device::io_%c_latch_w %04x\n", machine().describe_context(), 'a' + Port, data);
	m_io_latch[Port] = data;
}

template<int Port>
u16 generalplus_gpl951xx_device::io_keyen_r()
{
	LOGMASKED(LOG_OTHER, "%s: generalplus_gpl951xx_device::io_%c_keyen_r\n", machine().describe_context(), 'a' + Port);
	return m_io_keyen[Port];
}

template<int Port>
void generalplus_gpl951xx_device::io_keyen_w(u16 data)
{
	LOGMASKED(LOG_OTHER, "%s: generalplus_gpl951xx_device::io_%c_keyen_w %04x\n", machine().describe_context(), 'a' + Port, data);
	m_io_keyen[Port] = data;
	if constexpr (Port == 1)
		m_keychange_prev[0] = keychange_port_pins(0);
	else if constexpr (Port == 5)
		m_keychange_prev[3] = keychange_port_pins(3);
}

// Misc

u16 generalplus_gpl951xx_device::sys_ctrl_r()
{
	LOGMASKED(LOG_OTHER, "%s: generalplus_gpl951xx_device::sys_ctrl_r\n", machine().describe_context());
	return m_sys_ctrl;
}

void generalplus_gpl951xx_device::sys_ctrl_w(u16 data)
{
	LOGMASKED(LOG_OTHER, "%s: generalplus_gpl951xx_device::sys_ctrl_w %04x\n", machine().describe_context(), data);
	m_sys_ctrl = data;
}

u16 generalplus_gpl951xx_device::clock_ctrl_r()
{
	LOGMASKED(LOG_OTHER, "%s: generalplus_gpl951xx_device::clock_ctrl_r\n", machine().describe_context());
	return m_clock_ctrl;
}

void generalplus_gpl951xx_device::clock_ctrl_w(u16 data)
{
	LOGMASKED(LOG_OTHER, "%s: generalplus_gpl951xx_device::clock_ctrl_w %04x\n", machine().describe_context(), data);
	m_clock_ctrl = data;
}

u16 generalplus_gpl951xx_device::cs_ctrl_r(offs_t offset)
{
	return m_782x[offset];
}

void generalplus_gpl951xx_device::cs_ctrl_w(offs_t offset, u16 data)
{
	m_782x[offset] = data;
}

u16 generalplus_gpl951xx_device::raw_war_r()
{
	return m_782d;
}

void generalplus_gpl951xx_device::raw_war_w(u16 data)
{
	m_782d = data;
}

void generalplus_gpl951xx_device::mcs0_page_w(u16 data)
{
	m_7835 = data;
}

u16 generalplus_gpl951xx_device::clk_ctrl0_r()
{
	LOGMASKED(LOG_OTHER, "%s: generalplus_gpl951xx_device::clk_ctrl0_r\n", machine().describe_context());
	return 0x0000;
}

void generalplus_gpl951xx_device::clk_ctrl0_w(u16 data)
{
	LOGMASKED(LOG_OTHER, "%s: generalplus_gpl951xx_device::clk_ctrl0 %04x\n", machine().describe_context(), data);
}

u16 generalplus_gpl951xx_device::watchdog_flags_r()
{
	return m_wdog_flags;
}

void generalplus_gpl951xx_device::watchdog_flags_w(u16 data)
{
	m_wdog_flags &= ~(data & 0x001d);
}

u16 generalplus_gpl951xx_device::watchdog_ctrl_r()
{
	return m_wdog_ctrl;
}

double generalplus_gpl951xx_device::watchdog_period() const
{
	switch (m_wdog_ctrl & 7)
	{
	case 0: return 2.0;
	case 1: return 1.0;
	case 2: return 0.5;
	case 3: return 0.25;
	case 4:
	case 6: return 0.125;
	default: return 62.5;
	}
}

void generalplus_gpl951xx_device::watchdog_sync()
{
	if (!(m_wdog_ctrl & 0x8000) || m_wdog_last_update.is_never())
		return;
	const attotime now = machine().time();
	if (now > m_wdog_last_update)
	{
		m_wdog_count += (now - m_wdog_last_update).as_double();
		m_wdog_last_update = now;
	}
}

void generalplus_gpl951xx_device::watchdog_schedule()
{
	if (!m_wdog_timer)
		return;
	if (!(m_wdog_ctrl & 0x8000))
	{
		m_wdog_timer->adjust(attotime::never);
		return;
	}
	double remaining = watchdog_period() - m_wdog_count;
	if (remaining < 0.000001)
		remaining = 0.000001;
	m_wdog_timer->adjust(attotime::from_double(remaining));
}

void generalplus_gpl951xx_device::schedule_watchdog_reset()
{
	if (!m_wdog_reset_timer || !m_wdog_pending)
		return;
	m_wdog_reset_kind = m_wdog_pending;
	m_wdog_pending = 0;
	m_wdog_reset_timer->adjust(attotime::zero);
}

void generalplus_gpl951xx_device::watchdog_ctrl_w(u16 data)
{
	LOGMASKED(LOG_OTHER, "%s: generalplus_gpl951xx_device::watchdog_ctrl_w %04x\n", machine().describe_context(), data);
	watchdog_sync();
	if (m_wdog_ctrl & 0x8000)
	{
		// Once enabled the watchdog cannot be disabled; only the timeout select changes.
		m_wdog_ctrl = (m_wdog_ctrl & 0xc000) | (data & 0x0007);
		watchdog_schedule();
	}
	else
	{
		m_wdog_ctrl = data & 0xc007;
		m_wdog_count = 0.0;
		m_wdog_last_update = (m_wdog_ctrl & 0x8000) ? machine().time() : attotime::never;
		watchdog_schedule();
	}
}

u16 generalplus_gpl951xx_device::watchdog_clear_r()
{
	return 0x0000;
}

void generalplus_gpl951xx_device::watchdog_clear_w(u16 data)
{
	watchdog_sync();
	if (!(m_wdog_ctrl & 0x8000))
		return;
	if ((data & 0xf00f) == 0xa005)
	{
		m_wdog_count = 0.0;
		m_wdog_last_update = machine().time();
		watchdog_schedule();
	}
	else
	{
		m_wdog_flags |= 0x0008;
		m_wdog_pending = 1;
		schedule_watchdog_reset();
	}
}

TIMER_DEVICE_CALLBACK_MEMBER(generalplus_gpl951xx_device::watchdog_timeout_tick)
{
	if (!(m_wdog_ctrl & 0x8000))
		return;
	m_wdog_count = 0.0;
	m_wdog_last_update = machine().time();
	m_wdog_flags |= 0x0010;
	m_wdog_pending = (m_wdog_ctrl & 0x4000) ? 1 : 2;
	schedule_watchdog_reset();
	watchdog_schedule();
}

TIMER_DEVICE_CALLBACK_MEMBER(generalplus_gpl951xx_device::watchdog_reset_tick)
{
	const int kind = m_wdog_reset_kind;
	m_wdog_reset_kind = 0;
	if (kind == 1)
	{
		// CPU-only reset: peripherals, GPIO registers and external drive state stay.
		unsp_20_device::device_reset();
		update_interrupts(1);
	}
	else if (kind == 2)
	{
		machine().schedule_soft_reset();
	}
}

u16 generalplus_gpl951xx_device::power_state_r()
{
	LOGMASKED(LOG_OTHER, "%s: generalplus_gpl951xx_device::power_state_r\n", machine().describe_context());
	return 0x0002;
}

u16 generalplus_gpl951xx_device::pllclkwait_r()
{
	LOGMASKED(LOG_OTHER, "%s: generalplus_gpl951xx_device::pllclkwait_r\n", machine().describe_context());
	return 0x0000;
}

void generalplus_gpl951xx_device::pllclkwait_w(u16 data)
{
	LOGMASKED(LOG_OTHER, "%s: generalplus_gpl951xx_device::pllclkwait_w %04x\n", machine().describe_context(), data);
}

// sets bit 0x0002 then expects it to have cleared
u16 generalplus_gpl951xx_device::cache_ctrl_r()
{
	LOGMASKED(LOG_OTHER, "%s: generalplus_gpl951xx_device::cache_ctrl_r\n", machine().describe_context());
	return m_cache_ctrl & ~ 0x0002;
}

void generalplus_gpl951xx_device::cache_ctrl_w(u16 data)
{
	LOGMASKED(LOG_OTHER, "%s: generalplus_gpl951xx_device::cache_ctrl_w %04x\n", machine().describe_context(), data);
	m_cache_ctrl = data;
}

// P_INT_Status1
//
// 15  KEYIF  - Key-change interrupt status (R/W)
// 14  ADCRIF - Line ADC Converstion Ready interrupt status
// 13  PwrONIF - Power on key change event status
// 12  OTIF    - Over temperature event status
//
// 11  UARTIF  - UART Interrupt status
// 10  SPI0    - Serial Peripheral Interface 0 interrupt status
//  9  FPIF    - FP Interrupt Status (LCD)
//  8
//
//  7  ASIF    - Line ADC Auto Sample Mode FIFO full interrupt status
//  6
//  5  AUDBIF  - Audio Channel B (CHB) FIFO Empty Interrupt status
//  4  AUDAIF  - Audio Channel A (CHA) FIFO Empty Interrupt status
//
//  3  USB     - USB interrupt status
//  2  DMA     - System DMA interrupt status
//  1  EXT1IF  - External interrupt 1 status (R/W)
//  0  EXT0IF  - External interrupt 0 status (R/W)

u16 generalplus_gpl951xx_device::int_status1_r()
{
	u16 ret = 0x0000;
	LOGMASKED(LOG_OTHER, "%s: generalplus_gpl951xx_device::int_status1_r\n", machine().describe_context());

	if (m_gpl_chx->is_cha_fifo_empty_irq())
		ret |= 0x0010;

	if (m_gpl_chx->is_chb_fifo_empty_irq())
		ret |= 0x0020;

	return ret;
}

void generalplus_gpl951xx_device::int_status1_w(u16 data)
{
	LOGMASKED(LOG_OTHER, "%s: generalplus_gpl951xx_device::int_status1_w %04x\n", machine().describe_context(), data);
	//m_int_status1 = data;
}

// P_INT_Status2
//
// 15
// 14
// 13
// 12
//
// 11  KSIF - Key-Scan Interrupt status
// 10  TMBCIF - TimebaseC interrupt status
//  9  TMBBIF - TimebaseB interrupt status
//  8  TMBAIF - TimebaseA interrupt status
//
//  7  CTSIF  - CTS Controller interrupt status
//  6
//  5  I2C - I2C Controller interrupt status
//  4  NAND - NAND Flash Controller interrupt status
//
//  3
//  2 SPI1    - Serial Peripheral Interface 1 interrupt status
//  1 RTC     - RTC Controller interrupt status
//  0 ADCFF   - MIC ADC Auto Sample Mode FIFO Full interrupt status

u16 generalplus_gpl951xx_device::int_status2_r()
{
	LOGMASKED(LOG_OTHER, "%s: generalplus_gpl951xx_device::int_status2_r\n", machine().describe_context());
	u16 ret = 0;

	if (m_gpl_timebase->timebase_irq_flag<0>())
		ret |= 0x0100;

	if (m_gpl_timebase->timebase_irq_flag<1>())
		ret |= 0x0200;

	if (m_gpl_timebase->timebase_irq_flag<2>())
		ret |= 0x0400;

	return ret;
}

void generalplus_gpl951xx_device::int_status2_w(u16 data)
{
	LOGMASKED(LOG_OTHER, "%s: generalplus_gpl951xx_device::int_status2_w %04x\n", machine().describe_context(), data);
	// none of this bits are listed as writeable for GPL95xx or GPL162xx
}

// P_INT_Status3
//
// 15  TMHIF - TimerH Interrupt status
// 14  TMGIF - TimerG Interrupt status
// 13  TMFIF - TimerF Interrupt status
// 12  TMEIF - TimerE Interrupt status
//
// 11  TMDIF - TimerD Interrupt status
// 10  TMCIF - TimerC Interrupt status
//  9  TMBIF - TimerB Interrupt status
//  8  TMAIF - TimerA Interrupt status
//
//  7  UNEXP - unexpected access Interrupt status
//  6
//  5
//  4
//
//  3
//  2 BEAT - SPU beat interrupt status (R/W)
//  1
//  0

u16 generalplus_gpl951xx_device::int_status3_r()
{
	u16 ret = 0;
	LOGMASKED(LOG_OTHER, "%s: generalplus_gpl951xx_device::int_status3_r\n", machine().describe_context());

	if (m_timer_ctrl[7] & 0x8000)
		ret |= 0x8000;

	if (m_timer_ctrl[6] & 0x8000)
		ret |= 0x4000;

	if (m_timer_ctrl[1] & 0x8000)
		ret |= 0x0200;

	if (m_timer_ctrl[0] & 0x8000)
		ret |= 0x0100;

	return ret;
}

void generalplus_gpl951xx_device::int_status3_w(u16 data)
{
	LOGMASKED(LOG_OTHER, "%s: generalplus_gpl951xx_device::int_status3_w %04x\n", machine().describe_context(), data);
	// bit 2 (SPU Beat Interrupt) is listed as R/W for GPL95, but not GPL162? (verify)
}

u16 generalplus_gpl951xx_device::int_priority_1_r()
{
	LOGMASKED(LOG_OTHER, "%s: generalplus_gpl951xx_device::int_priority_1_r\n", machine().describe_context());
	return m_int_priority_1;
}

void generalplus_gpl951xx_device::int_priority_1_w(u16 data)
{
	LOGMASKED(LOG_OTHER, "%s: generalplus_gpl951xx_device::int_priority_1_w %04x\n", machine().describe_context(), data);
	m_int_priority_1 = data;
}

u16 generalplus_gpl951xx_device::int_priority_2_r()
{
	LOGMASKED(LOG_OTHER, "%s: generalplus_gpl951xx_device::int_priority_2_r\n", machine().describe_context());
	return m_int_priority_2;
}

void generalplus_gpl951xx_device::int_priority_2_w(u16 data)
{
	LOGMASKED(LOG_OTHER, "%s: generalplus_gpl951xx_device::int_priority_2_w %04x\n", machine().describe_context(), data);
	m_int_priority_2 = data;
}

u16 generalplus_gpl951xx_device::int_priority_3_r()
{
	LOGMASKED(LOG_OTHER, "%s: generalplus_gpl951xx_device::int_priority_3_r\n", machine().describe_context());
	return m_int_priority_3;
}

void generalplus_gpl951xx_device::int_priority_3_w(u16 data)
{
	LOGMASKED(LOG_OTHER, "%s: generalplus_gpl951xx_device::int_priority_3_w %04x\n", machine().describe_context(), data);
	m_int_priority_3 = data;
}

void generalplus_gpl951xx_device::mint_ctrl_w(u16 data)
{
	LOGMASKED(LOG_OTHER, "%s: generalplus_gpl951xx_device::mint_ctrl_w %04x\n", machine().describe_context(), data);
	m_misc_int_ctrl = data;
}


u16 generalplus_gpl951xx_device::spi_direct_r(offs_t offset)
{
	// The GPL951xx chips can see a bank of SPI memory as a flat space
	// as they will automatically generate SPI signals for random memory
	// access on demand
	//
	// Emulating it this way is impractical for emulation (DASM wouldn't
	// work) so we just present it as a flat space directly.
	if (!m_spiregion)
		return 0x0000;

	u16 ret = (m_spiregion[((offset * 2) + 0) & (m_spisize-1)]) | (m_spiregion[((offset * 2) + 1) & (m_spisize-1)] << 8);
	return ret;
}

u16 generalplus_gpl951xx_device::spi_direct_bank_r(offs_t offset)
{
	if (!m_spiregion)
		return 0x0000;

	offset += 0x1f7000;
	// Direct XIP mapping is linear across the SPI flash window; the bank
	// register is not applied here (matches the GP_SPI_DIRECT mapping).

	u16 ret = (m_spiregion[((offset * 2) + 0) & (m_spisize-1)]) | (m_spiregion[((offset * 2) + 1) & (m_spisize-1)] << 8);
	return ret;

}

template<int Port>
void generalplus_gpl951xx_device::add_port(address_map &map, u32 base)
{
	map(base + 0x0, base + 0x0).rw(FUNC(generalplus_gpl951xx_device::io_data_r<Port>), FUNC(generalplus_gpl951xx_device::io_data_w<Port>));
	map(base + 0x1, base + 0x1).rw(FUNC(generalplus_gpl951xx_device::io_buffer_r<Port>), FUNC(generalplus_gpl951xx_device::io_buffer_w<Port>));
	map(base + 0x2, base + 0x2).rw(FUNC(generalplus_gpl951xx_device::io_dir_r<Port>), FUNC(generalplus_gpl951xx_device::io_dir_w<Port>));
	map(base + 0x3, base + 0x3).rw(FUNC(generalplus_gpl951xx_device::io_attrib_r<Port>), FUNC(generalplus_gpl951xx_device::io_attrib_w<Port>));
	map(base + 0x4, base + 0x4).rw(FUNC(generalplus_gpl951xx_device::io_drv_r<Port>), FUNC(generalplus_gpl951xx_device::io_drv_w<Port>));
	map(base + 0x5, base + 0x5).rw(FUNC(generalplus_gpl951xx_device::io_mux_r<Port>), FUNC(generalplus_gpl951xx_device::io_mux_w<Port>));
	map(base + 0x6, base + 0x6).rw(FUNC(generalplus_gpl951xx_device::io_latch_r<Port>), FUNC(generalplus_gpl951xx_device::io_latch_w<Port>));
	map(base + 0x7, base + 0x7).rw(FUNC(generalplus_gpl951xx_device::io_keyen_r<Port>), FUNC(generalplus_gpl951xx_device::io_keyen_w<Port>));
}

void generalplus_gpl951xx_device::gpspi_direct_internal_map(address_map &map)
{
	map(0x000000, 0x006fff).ram().share("mainram");

	map(0x007000, 0x007007).rw(m_spg_video, FUNC(gcm394_base_video_device::tmap2_regs_r), FUNC(gcm394_base_video_device::tmap2_regs_w)); // 7000 - Tx3_X_Position

	map(0x007010, 0x007015).rw(m_spg_video, FUNC(gcm394_base_video_device::tmap0_regs_r), FUNC(gcm394_base_video_device::tmap0_regs_w));
	map(0x007016, 0x00701b).rw(m_spg_video, FUNC(gcm394_base_video_device::tmap1_regs_r), FUNC(gcm394_base_video_device::tmap1_regs_w));
	map(0x00701c, 0x00701c).w(m_spg_video, FUNC(gcm394_base_video_device::vcomp_value_w)); // 701c - VComValue
	map(0x00701d, 0x00701d).w(m_spg_video, FUNC(gcm394_base_video_device::vcomp_offset_w)); // 701d - VComOffset
	map(0x00701e, 0x00701e).w(m_spg_video, FUNC(gcm394_base_video_device::vcomp_step_w)); // 701e - VComStep

	map(0x007020, 0x007020).rw(m_spg_video, FUNC(gcm394_base_video_device::tmap0_tilebase_lsb_r), FUNC(gcm394_base_video_device::tmap0_tilebase_lsb_w));           // 7020 - Segment_Tx1
	map(0x007021, 0x007021).rw(m_spg_video, FUNC(gcm394_base_video_device::tmap1_tilebase_lsb_r), FUNC(gcm394_base_video_device::tmap1_tilebase_lsb_w));           // 7021 - Segment_Tx2
	map(0x007022, 0x007022).rw(m_spg_video, FUNC(gcm394_base_video_device::sprite_7022_gfxbase_lsb_r), FUNC(gcm394_base_video_device::sprite_7022_gfxbase_lsb_w)); // 7022 - Segment_sp
	map(0x007023, 0x007023).rw(m_spg_video, FUNC(gcm394_base_video_device::tmap2_tilebase_lsb_r), FUNC(gcm394_base_video_device::tmap2_tilebase_lsb_w));           // 7023 - Segment_Tx3

	//
	//
	//
	//
	//
	map(0x00702a, 0x00702a).w(m_spg_video, FUNC(gcm394_base_video_device::blending_w)); // 702a - Blending
	map(0x00702b, 0x00702b).rw(m_spg_video, FUNC(gcm394_base_video_device::tmap0_tilebase_msb_r), FUNC(gcm394_base_video_device::tmap0_tilebase_msb_w));           // 702b - Segment_Tx1H
	map(0x00702c, 0x00702c).rw(m_spg_video, FUNC(gcm394_base_video_device::tmap1_tilebase_msb_r), FUNC(gcm394_base_video_device::tmap1_tilebase_msb_w));           // 702c - Segment_Tx2H
	map(0x00702d, 0x00702d).rw(m_spg_video, FUNC(gcm394_base_video_device::sprite_702d_gfxbase_msb_r), FUNC(gcm394_base_video_device::sprite_702d_gfxbase_msb_w)); // 702d - Segment_spH
	map(0x00702e, 0x00702e).rw(m_spg_video, FUNC(gcm394_base_video_device::tmap2_tilebase_msb_r), FUNC(gcm394_base_video_device::tmap2_tilebase_msb_w));           // 702e - Segment_Tx3H

	//
	map(0x007030, 0x007030).rw(m_spg_video, FUNC(gcm394_base_video_device::video_7030_brightness_r), FUNC(gcm394_base_video_device::video_7030_brightness_w)); // 7030 - Fade_Control
	//
	map(0x00703a, 0x00703a).rw(m_spg_video, FUNC(gcm394_base_video_device::video_703a_palettebank_r), FUNC(gcm394_base_video_device::video_703a_palettebank_w)); // 703a - Palette_Control
	//
	map(0x007042, 0x007042).rw(m_spg_video, FUNC(gcm394_base_video_device::sprite_7042_extra_r), FUNC(gcm394_base_video_device::sprite_7042_extra_w)); // 7042 - SControl
	//
	map(0x007050, 0x007050).w(FUNC(generalplus_gpl951xx_device::tft_ctrl_w)); // 7050 - TFT_Ctrl
	map(0x007051, 0x007051).w(FUNC(generalplus_gpl951xx_device::tft_v_width_w)); // 7051 - TFT_V_Width
	map(0x007052, 0x007052).w(FUNC(generalplus_gpl951xx_device::tft_vsync_setup_w)); // 7052 - TFT_VSync_Setup
	map(0x007053, 0x007053).w(FUNC(generalplus_gpl951xx_device::tft_v_start_w)); // 7053 - TFT_V_Start
	map(0x007054, 0x007054).w(FUNC(generalplus_gpl951xx_device::tft_v_end_w)); // 7054 - TFT_V_End
	map(0x007055, 0x007055).w(FUNC(generalplus_gpl951xx_device::tft_h_width_w)); // 7055 - TFT_H_Width
	map(0x007056, 0x007056).w(FUNC(generalplus_gpl951xx_device::tft_hsync_setup_w)); // 7056 - TFT_HSync_Setup
	map(0x007057, 0x007057).w(FUNC(generalplus_gpl951xx_device::tft_h_start_w)); // 7057 - TFT_H_Start
	map(0x007058, 0x007058).w(FUNC(generalplus_gpl951xx_device::tft_h_end_w));  // 7058 - TFT_H_End
	map(0x007059, 0x007059).rw(FUNC(generalplus_gpl951xx_device::tft_rgb_ctrl_r), FUNC(generalplus_gpl951xx_device::tft_rgb_ctrl_w)); // 7059 - TFT_RGB_Ctrl
	map(0x00705a, 0x00705a).r(FUNC(generalplus_gpl951xx_device::tft_status_r)); // 705a - TFT_Status
	map(0x00705b, 0x00705b).w(FUNC(generalplus_gpl951xx_device::tft_memmode_wcmd_w)); // 705b - TFT_MemMode_WCmd
	// 705c - TFT_MemMode_RCmd
	//
	// 705e - STN_PIC_SEG
	// 705f - STN_Ctrl1
	//
	map(0x007062, 0x007062).rw(m_spg_video, FUNC(gcm394_base_video_device::videoirq_source_enable_r), FUNC(gcm394_base_video_device::videoirq_source_enable_w));             // 7062 - TFT_INT_EN
	map(0x007063, 0x007063).rw(m_spg_video, FUNC(gcm394_base_video_device::video_7063_videoirq_source_r), FUNC(gcm394_base_video_device::video_7063_videoirq_source_ack_w)); // 7063 - TFT_INT_CLR
	// 7064 - US_Ctrl
	// 7065 - US_Hscaling
	// 7066 - US_Vscaling
	// 7067 - US_Width
	// 7068 - US_Height
	// 7069 - US_Hoffset
	// 706a - US_Voffset
	//
	map(0x00706c, 0x00706c).w(FUNC(generalplus_gpl951xx_device::tft_v_show_start_w)); // 706c - TFT_V_Show_Start
	map(0x00706d, 0x00706d).w(FUNC(generalplus_gpl951xx_device::tft_v_show_end_w)); // 706d - TFT_V_Show_End
	map(0x00706e, 0x00706e).w(FUNC(generalplus_gpl951xx_device::tft_h_show_start_w)); // 706e - TFT_H_Show_Start
	map(0x00706f, 0x00706f).w(FUNC(generalplus_gpl951xx_device::tft_h_show_end_w)); // 706f - TFT_H_Show_End
	//
	map(0x007070, 0x007070).w(m_spg_video, FUNC(gcm394_base_video_device::video_dma_source_w)); // 7070 - SPDMA_Source
	map(0x007071, 0x007071).w(m_spg_video, FUNC(gcm394_base_video_device::video_dma_dest_w));   // 7071 - SPDMA_Target
	map(0x007072, 0x007072).rw(m_spg_video, FUNC(gcm394_base_video_device::video_dma_size_busy_r), FUNC(gcm394_base_video_device::video_dma_size_trigger_w)); // 7072 - SPDMA_Number
	// 7073 - HB_Ctrl
	// 7074 - HB_GO
	//
	// 707d - BLD_Color
	//
	map(0x00707e, 0x00707e).w(m_spg_video, FUNC(gcm394_base_video_device::ppu_ram_bank_w));    // 707e - PPU_RAM_BANK
	map(0x00707f, 0x00707f).rw(m_spg_video, FUNC(gcm394_base_video_device::ppu_enable_r), FUNC(gcm394_base_video_device::ppu_enable_w));// 707f - PPU_Enable
	//
	// 7080 - STN_SEG
	// 7081 - STN_COM
	// 7082 - STN_PIC_COM
	// 7083 - STN_CPWait
	// 7084 - STN_Ctrl2
	// 7085 - STN_GTG_SEG
	// 7086 - STN_GTG_COM
	//
	// 70b4 - Tx1_N_PTRH
	// 70b5 - Tx1_A_PTRH
	// 70b6 - Tx2_N_PTRH
	// 70b7 - Tx2_A_PTRH
	// 70b8 - Tx3_N_PTRH
	// 70b9 - Tx3_A_PTRH
	//
	map(0x0070db, 0x0070db).w(FUNC(generalplus_gpl951xx_device::free_height_w)); // 70db - Free_Height
	map(0x0070dc, 0x0070dc).w(FUNC(generalplus_gpl951xx_device::free_width_w)); // 70dc - Free_Width
	//
	map(0x0070e0, 0x0070e0).r(m_spg_video, FUNC(gcm394_base_video_device::video_70e0_prng_r)); // 70e0 - Random0 (15-bit)
	// 70e1 - Random1 (15-bit)
	//
	map(0x007100, 0x0071ff).ram().share("rowscroll"); // 7100 to 71ff - Tx_Hvoffset
	map(0x007200, 0x0072ff).ram().share("rowzoom"); // 7200 to 72ff - HCMValue
	map(0x007300, 0x0073ff).rw(m_spg_video, FUNC(gcm394_base_video_device::palette_r), FUNC(gcm394_base_video_device::palette_w)); // 7300 to 73ff - Palette (banked)
	map(0x007400, 0x0077ff).rw(m_spg_video, FUNC(gcm394_base_video_device::spriteram_r), FUNC(gcm394_base_video_device::spriteram_w)); // 7400 to 74ff - Sprite Ram (banked)
	//
	// 7800 - BodyID
	// 7801 - unused
	map(0x007802, 0x007802).r(FUNC(generalplus_gpl951xx_device::system_ctrl_7802_r)); // 7802 - PwrKey_State
	map(0x007803, 0x007803).rw(FUNC(generalplus_gpl951xx_device::sys_ctrl_r), FUNC(generalplus_gpl951xx_device::sys_ctrl_w)); // 7803 - SYS_CTRL (seems quite different between SoCs)
	map(0x007804, 0x007804).rw(FUNC(generalplus_gpl951xx_device::clk_ctrl0_r), FUNC(generalplus_gpl951xx_device::clk_ctrl0_w)); // 7804 - CLK_Ctrl0
	// 7805 - CLK_Ctrl1
	map(0x007806, 0x007806).rw(FUNC(generalplus_gpl951xx_device::watchdog_flags_r), FUNC(generalplus_gpl951xx_device::watchdog_flags_w)); // 7806 - Reset_Flag
	map(0x007807, 0x007807).rw(FUNC(generalplus_gpl951xx_device::clock_ctrl_r), FUNC(generalplus_gpl951xx_device::clock_ctrl_w)); // 7807 - Clock_Ctrl
	map(0x007820, 0x007824).rw(FUNC(generalplus_gpl951xx_device::cs_ctrl_r), FUNC(generalplus_gpl951xx_device::cs_ctrl_w)); // 7820 - CS Memory Device Control
	map(0x00782d, 0x00782d).rw(FUNC(generalplus_gpl951xx_device::raw_war_r), FUNC(generalplus_gpl951xx_device::raw_war_w)); // 782d
	map(0x007835, 0x007835).w(FUNC(generalplus_gpl951xx_device::mcs0_page_w)); // 7835
	// 7808 - LVR_Ctrl
	map(0x007809, 0x007809).w(FUNC(generalplus_gpl951xx_device::pm_ctrl_w)); // 7809 - PM_Ctrl
	map(0x00780a, 0x00780a).rw(FUNC(generalplus_gpl951xx_device::watchdog_ctrl_r), FUNC(generalplus_gpl951xx_device::watchdog_ctrl_w)); // 780a - Watchdog_Ctrl
	map(0x00780b, 0x00780b).rw(FUNC(generalplus_gpl951xx_device::watchdog_clear_r), FUNC(generalplus_gpl951xx_device::watchdog_clear_w)); // 780b - Watchdog_Clear
	// 780c - WAIT
	map(0x00780d, 0x00780d).rw(FUNC(generalplus_gpl951xx_device::halt_ctrl_r), FUNC(generalplus_gpl951xx_device::halt_ctrl_w)); // 780d - HALT
	// 780e - unused
	map(0x00780f, 0x00780f).r(FUNC(generalplus_gpl951xx_device::power_state_r)); // 780f - Power_State
	map(0x007810, 0x007810).rw(FUNC(generalplus_gpl951xx_device::spi_bank_r), FUNC(generalplus_gpl951xx_device::spi_bank_w)); // 7810 - BankSwitch
	// 7811 - unused
	// 7812 - unused
	// 7813 - unused
	// 7814 - unused
	// 7815 - unused
	// 7816 - unused
	map(0x007817, 0x007817).rw(FUNC(generalplus_gpl951xx_device::pllsel_r), FUNC(generalplus_gpl951xx_device::pllsel_w)); // 7817 - PLL_Sel
	map(0x007818, 0x007818).rw(FUNC(generalplus_gpl951xx_device::pllclkwait_r), FUNC(generalplus_gpl951xx_device::pllclkwait_w)); // 7818 - PLLWaitCLK
	map(0x007819, 0x007819).rw(FUNC(generalplus_gpl951xx_device::cache_ctrl_r), FUNC(generalplus_gpl951xx_device::cache_ctrl_w)); // 7819 - Cache_Ctrl
	// 781a - Cache_HitRate
	// 781b - unused
	// 781c - unused
	// 781d - unused
	// 781e - unused
	// 781f - SYS_Misc

	// 7825 - Unexpect_Flag

	// 7830 - CHECKSUM0_LB
	// 7831 - CHECKSUM1_LB
	// 7832 - CHECKSUM0_HB
	// 7833 - CHECKSUM1_HB
	//
	map(0x007840, 0x007840).rw(FUNC(generalplus_gpl951xx_device::spi_improve_r), FUNC(generalplus_gpl951xx_device::spi_improve_w));// 7840 - P_SPI_Improve
	//
	// 7848 - ECC_LPRL_HB
	// 7849 - ECC_LPRH_HB
	// 784a - ECC_CPR_HB
	// 784b - ECC_LPR_CKL_HB
	// 784c - ECC_LPR_CKH_HB
	// 784d - ECC_CPCKR_HB
	// 784e - ECC_ERR0_HB
	// 784f - ECC_ERR1_HB

	// 7850 - NF_Ctrl
	// 7851 - NF_CMD
	// 7852 - NF_AddrL
	// 7853 - NF_AddrH
	// 7854 - NF_Data
	// 7855 - NF_INT_Ctrl
	// 7856 - unused            or BCH_Control
	// 7857 - ECC_Ctrl
	// 7858 - ECC_LPRL_LB     or BCH_Error
	// 7859 - ECC_LPRH_LB     or BCH_Parity0
	// 785a - ECC_CPR_LB      or BCH_Parity1
	// 785b - ECC_LPR_CKL_LB  or BCH_Parity2
	// 785c - ECC_LPR_CKH_LB  or BCH_Parity3
	// 785d - ECC_CPCKR_LB    or BCH_Parity4
	// 785e - ECC_ERR0_LB     or BCH_Parity5
	// 785f - ECC_ERR1_LB     or BCH_Parity6

	// Ports addresses on GPL951xx have more logical arrangement compared to GPL162xx
	// and there is an additional 'Port F'

	add_port<0>(map, 0x007860); // 0x7860 - 0x7867 - Port A
	add_port<1>(map, 0x007868); // 0x7868 - 0x786f - Port B
	add_port<2>(map, 0x007870); // 0x7870 - 0x7877 - Port C
	add_port<3>(map, 0x007878); // 0x7878 - 0x787f - Port D
	add_port<4>(map, 0x007880); // 0x7880 - 0x7887 - Port E
	add_port<5>(map, 0x007888); // 0x7888 - 0x788f - Port F

	map(0x0078a0, 0x0078a0).rw(FUNC(generalplus_gpl951xx_device::int_status1_r), FUNC(generalplus_gpl951xx_device::int_status1_w)); // 78a0 - INT_Status1
	map(0x0078a1, 0x0078a1).rw(FUNC(generalplus_gpl951xx_device::int_status2_r), FUNC(generalplus_gpl951xx_device::int_status2_w)); // 78a1 - INT_Status2
	map(0x0078a2, 0x0078a2).rw(FUNC(generalplus_gpl951xx_device::int_status3_r), FUNC(generalplus_gpl951xx_device::int_status3_w)); // 78a2 - INT_Status3
	map(0x0078a3, 0x0078a3).rw(FUNC(generalplus_gpl951xx_device::int_priority_1_r), FUNC(generalplus_gpl951xx_device::int_priority_1_w)); // 78a3 - INT_Priority1
	map(0x0078a4, 0x0078a4).rw(FUNC(generalplus_gpl951xx_device::int_priority_2_r), FUNC(generalplus_gpl951xx_device::int_priority_2_w)); // 78a4 - INT_Priority2
	map(0x0078a5, 0x0078a5).rw(FUNC(generalplus_gpl951xx_device::int_priority_3_r), FUNC(generalplus_gpl951xx_device::int_priority_3_w)); // 78a5 - INT_Priority3
	map(0x0078a6, 0x0078a6).w(FUNC(generalplus_gpl951xx_device::mint_ctrl_w)); // 78a6 - MINT_Ctrl
	map(0x0078a7, 0x0078aa).rw(FUNC(generalplus_gpl951xx_device::keychange_enable_r), FUNC(generalplus_gpl951xx_device::keychange_enable_w)); // 78a7..78aa - IOAB/C/E/F_KCIEN
	map(0x0078ab, 0x0078ae).rw(FUNC(generalplus_gpl951xx_device::keychange_flag_r), FUNC(generalplus_gpl951xx_device::keychange_flag_w)); // 78ab..78ae - IOAB/C/E/F_KCIFC

	map(0x0078b0, 0x0078b0).rw(m_gpl_timebase, FUNC(gpl_timebase_device::timebasea_ctrl_r), FUNC(gpl_timebase_device::timebasea_ctrl_w));  // 78b0 TimeBase A Control Register (P_TimeBaseA_Ctrl)
	map(0x0078b1, 0x0078b1).rw(m_gpl_timebase, FUNC(gpl_timebase_device::timebaseb_ctrl_r), FUNC(gpl_timebase_device::timebaseb_ctrl_w));  // 78b1 TimeBase B Control Register (P_TimeBaseB_Ctrl)
	map(0x0078b2, 0x0078b2).rw(m_gpl_timebase, FUNC(gpl_timebase_device::timebasec_ctrl_r), FUNC(gpl_timebase_device::timebasec_ctrl_w));  // 78b2 TimeBase C Control Register (P_TimeBaseC_Ctrl)

	map(0x0078b8, 0x0078b8).w(m_gpl_timebase, FUNC(gpl_timebase_device::timebase_reset_w)); // 78b8 - TimeBase_Reset

	map(0x0078c0, 0x0078c0).r(FUNC(generalplus_gpl951xx_device::i2c_ctrl_r)); // 78c0 - I2C_Ctrl
	map(0x0078c1, 0x0078c1).r(FUNC(generalplus_gpl951xx_device::i2c_status_r)); // 78c1 - I2C_Status
	// 78c2 - I2C_Address
	// 78c3 - I2C_Data
	// 78c4 - I2C_Debounce
	// 78c5 - I2C_Clk
	// 78c6 - I2C_MISC

	// Timer G
	map(0x0078e0, 0x0078e0).rw(FUNC(generalplus_gpl951xx_device::timer_ctrl_r<6>), FUNC(generalplus_gpl951xx_device::timer_ctrl_w<6>)); // 78e0 - timerg_Ctrl
	// 78e1
	map(0x0078e2, 0x0078e2).rw(FUNC(generalplus_gpl951xx_device::timer_preload_r<6>), FUNC(generalplus_gpl951xx_device::timer_preload_w<6>)); // 78e2 - timerg_Preload
	// 78e3
	map(0x0078e4, 0x0078e4).r(FUNC(generalplus_gpl951xx_device::timer_upcount_r<6>)); // 78e4 - TimerG_UpCount
	// 78e5
	// 78e6
	// 78e7

	// Timer H
	map(0x0078e8, 0x0078e8).rw(FUNC(generalplus_gpl951xx_device::timer_ctrl_r<7>), FUNC(generalplus_gpl951xx_device::timer_ctrl_w<7>)); // timerh_Ctrl
	// 78e9
	map(0x0078ea, 0x0078ea).rw(FUNC(generalplus_gpl951xx_device::timer_preload_r<7>), FUNC(generalplus_gpl951xx_device::timer_preload_w<7>)); // 78ea - timerh_Preload
	// 78eb
	map(0x0078ec, 0x0078ec).r(FUNC(generalplus_gpl951xx_device::timer_upcount_r<7>)); // 78ec - TimerH_UpCount
	// 78ed
	// 78ee
	// 78ef

	map(0x0078f0, 0x0078f0).rw(m_gpl_chx, FUNC(gpl_chx_device::cha_ctrl_r), FUNC(gpl_chx_device::cha_ctrl_w)); // 78f0 - CHA_Ctrl
	map(0x0078f1, 0x0078f1).rw(m_gpl_chx, FUNC(gpl_chx_device::cha_data_r), FUNC(gpl_chx_device::cha_data_w)); // 78f1 - CHA_Data
	map(0x0078f2, 0x0078f2).rw(m_gpl_chx, FUNC(gpl_chx_device::cha_fifo_r), FUNC(gpl_chx_device::cha_fifo_w)); // 78f2 - CHA_FIFO
	// 78f3
	// 78f4
	// 78f5
	// 78f6
	// 78f7
	map(0x0078f8, 0x0078f8).rw(m_gpl_chx, FUNC(gpl_chx_device::chb_ctrl_r), FUNC(gpl_chx_device::chb_ctrl_w)); // 78f8 - CHB_Ctrl
	map(0x0078f9, 0x0078f9).rw(m_gpl_chx, FUNC(gpl_chx_device::chb_data_r), FUNC(gpl_chx_device::chb_data_w)); // 78f9 - CHB_Data
	map(0x0078fa, 0x0078fa).rw(m_gpl_chx, FUNC(gpl_chx_device::chb_fifo_r), FUNC(gpl_chx_device::chb_fifo_w)); // 78fa - CHB_FIFO
	// 78fb
	// 78fc
	// 78fd
	// 78fe
	// 78ff

	// 7900 - UART_Data
	// 7901 - UART_RXStatus
	// 7902 - UAR_Ctrl
	// 7903 - UART_BaudRate
	// 7904 - UART_Status
	// 7905 - UART_FIFO
	// 7906 - UART_TXDelay

	// 7920 - SPI1_Ctrl
	// 7921 - SPI1_TXStatus
	// 7922 - SPI1_TXData
	// 7923 - SPI1_RXStatus
	// 7924 - SPI1_RXData
	// 7925 - SPI1_Misc

	// 7940 - SPI0_Ctrl
	// 7941 - SPI0_TXStatus
	// 7942 - SPI0_TXData
	// 7943 - SPI0_RXStatus
	// 7944 - SPI0_RXData
	// 7945 - SPI0_Misc

	map(0x0079a0, 0x0079bf).rw(FUNC(generalplus_gpl951xx_device::analog_r), FUNC(generalplus_gpl951xx_device::analog_w)); // 79a0..79bf - ADC / MICADC
	// 79a3 - ASADC_Ctrl
	// 79a4 - ASDAC_Data
	// 79a5
	// 79a6 - ADC_LineCH_En
	// 79a7 - ADC_SH_Wait

	// 79b0 - MICADC_Setup
	// 79b1 - MICGAIN_Ctrl
	// 79b2
	// 79b3 - ASMICADC_Ctrl
	// 79b4 - ASMICDAC_Data
	// 79b5 - MICAGC_UpThres
	// 79b6
	// 79b7 - MICADC_SH_WAIT
	// 79b8 - MICADC_DataMAX
	// 79b9 - MICADC_DataMIN
	// 79ba - MICADC_FLAG
	// 79bb - MICADC_GAIN
	// 79bc - MICAGC_Ctrl
	// 79bd - MICAGC_Time
	// 79be - MICAGC_Enable
	// 79bf - MICAGC_Status

	map(0x0079f0, 0x0079f0).w(m_rtc, FUNC(gpl951xx_rtc_device::rtc_ctrl_w)); // 79f0 - RTC_Ctrl
	map(0x0079f1, 0x0079f1).w(m_rtc, FUNC(gpl951xx_rtc_device::rtc_addr_w)); // 79f1 - RTC_Addr
	map(0x0079f2, 0x0079f2).w(m_rtc, FUNC(gpl951xx_rtc_device::rtc_writedata_w)); // 79f2 - RTC_WriteData
	map(0x0079f3, 0x0079f3).w(m_rtc, FUNC(gpl951xx_rtc_device::rtc_request_w)); // 79f3 - RTC_Request
	map(0x0079f4, 0x0079f4).r(m_rtc, FUNC(gpl951xx_rtc_device::rtc_ready_r)); // RTC_Ready
	map(0x0079f5, 0x0079f5).r(m_rtc, FUNC(gpl951xx_rtc_device::rtc_readdata_r)); // RTC_ReadData
	// 79f6
	// 79f7
	// 79f8
	// 79fa
	// 79fb - RTC_ClkDiv

	// Timer A
	map(0x007a00, 0x007a00).rw(FUNC(generalplus_gpl951xx_device::timer_ctrl_r<0>), FUNC(generalplus_gpl951xx_device::timer_ctrl_w<0>)); // 7a00 - TimerA_Ctrl
	map(0x007a01, 0x007a01).w(FUNC(generalplus_gpl951xx_device::timer_ccpb_ctrl_w<0>)); // 7a01 - TimerA_CCPB_Ctrl
	map(0x007a02, 0x007a02).rw(FUNC(generalplus_gpl951xx_device::timer_preload_r<0>), FUNC(generalplus_gpl951xx_device::timer_preload_w<0>)); // 7a02 - TimerA_Preload
	// 7a03 - TimerA_CCPB_Reg
	map(0x007a04, 0x007a04).r(FUNC(generalplus_gpl951xx_device::timer_upcount_r<0>)); // 7a04 - TimerA_UpCount

	// Timer B
	map(0x007a08, 0x007a08).rw(FUNC(generalplus_gpl951xx_device::timer_ctrl_r<1>), FUNC(generalplus_gpl951xx_device::timer_ctrl_w<1>)); // 7a08 - TimerB_Ctrl
	map(0x007a09, 0x007a09).w(FUNC(generalplus_gpl951xx_device::timer_ccpb_ctrl_w<1>)); // 7a09 - TimerB_CCPB_Ctrl
	map(0x007a0a, 0x007a0a).rw(FUNC(generalplus_gpl951xx_device::timer_preload_r<1>), FUNC(generalplus_gpl951xx_device::timer_preload_w<1>)); // 7a0a - TimerB_Preload
	// 7a0b - TimerB_CCPB_Reg
	map(0x007a0c, 0x007a0c).r(FUNC(generalplus_gpl951xx_device::timer_upcount_r<1>)); // 7a0c - TimerB_UpCount

	// Timer C
	map(0x007a10, 0x007a10).rw(FUNC(generalplus_gpl951xx_device::timer_ctrl_r<2>), FUNC(generalplus_gpl951xx_device::timer_ctrl_w<2>)); // 7a10 - TimerC_Ctrl
	map(0x007a11, 0x007a11).w(FUNC(generalplus_gpl951xx_device::timer_ccpb_ctrl_w<2>)); // 7a11 - TimerC_CCPB_Ctrl
	map(0x007a12, 0x007a12).rw(FUNC(generalplus_gpl951xx_device::timer_preload_r<2>), FUNC(generalplus_gpl951xx_device::timer_preload_w<2>)); // 7a12 - TimerC_Preload
	// 7a13 - TimerC_CCPB_Reg
	map(0x007a14, 0x007a14).r(FUNC(generalplus_gpl951xx_device::timer_upcount_r<2>)); // 7a14 - TimerC_UpCount

	// Timer D
	map(0x007a18, 0x007a18).rw(FUNC(generalplus_gpl951xx_device::timer_ctrl_r<3>), FUNC(generalplus_gpl951xx_device::timer_ctrl_w<3>)); // 7a18 - TimerD_Ctrl
	map(0x007a19, 0x007a19).w(FUNC(generalplus_gpl951xx_device::timer_ccpb_ctrl_w<3>)); // 7a19 - TimerD_CCPB_Ctrl
	map(0x007a1a, 0x007a1a).rw(FUNC(generalplus_gpl951xx_device::timer_preload_r<3>), FUNC(generalplus_gpl951xx_device::timer_preload_w<3>)); // 7a1a - TimerD_Preload
	// 7a1b - TimerD_CCPB_Reg
	map(0x007a1c, 0x007a1c).r(FUNC(generalplus_gpl951xx_device::timer_upcount_r<3>)); // 7a1c - TimerD_UpCount

	// Timers E & F
	map(0x007a20, 0x007a20).rw(FUNC(generalplus_gpl951xx_device::timer_ctrl_r<4>), FUNC(generalplus_gpl951xx_device::timer_ctrl_w<4>)); // 7a20 - TimerE_Ctrl
	map(0x007a21, 0x007a21).rw(FUNC(generalplus_gpl951xx_device::timer_ctrl_r<5>), FUNC(generalplus_gpl951xx_device::timer_ctrl_w<5>)); // 7a21 - TimerF_Ctrl
	map(0x007a22, 0x007a22).w(FUNC(generalplus_gpl951xx_device::timer_ccpb_ctrl_w<4>)); // 7a22 - TimerE_CCPB_Ctrl
	map(0x007a23, 0x007a23).w(FUNC(generalplus_gpl951xx_device::timer_ccpb_ctrl_w<5>)); // 7a23 - TimerF_CCPB_Ctrl
	map(0x007a24, 0x007a24).rw(FUNC(generalplus_gpl951xx_device::timer_preload_r<4>), FUNC(generalplus_gpl951xx_device::timer_preload_w<4>)); // 7a24 - TimerE_Preload
	map(0x007a25, 0x007a25).rw(FUNC(generalplus_gpl951xx_device::timer_preload_r<5>), FUNC(generalplus_gpl951xx_device::timer_preload_w<5>)); // 7a25 - TimerF_Preload
	// 7a26 - TimerEF_CCPB4_Reg (differs between GPL951xx models)
	// 7a27 - TimerEF_CCPB5_Reg (differs between GPL951xx models)
	// 7a28 - TimerEF_CCPB6_Reg (differs between GPL951xx models - doesn't exist on 'B')
	// 7a29 - TimerEF_CCPB7_Reg (differs between GPL951xx models - doesn't exist on 'B')
	map(0x007a2a, 0x007a2a).r(FUNC(generalplus_gpl951xx_device::timer_upcount_r<4>)); // 7a2a - TimerE_UpCount
	map(0x007a2b, 0x007a2b).r(FUNC(generalplus_gpl951xx_device::timer_upcount_r<5>)); // 7a2b - TimerF_UpCount
	// 7a2c - TimerEF_CCPB_Sel (differs between GPL951xx models - 2 bits on 'B', 4 bits on GPL95100UA/GPL95101UA)

	// 7a40 - USBD_Config
	// 7a41 - USBD_Function
	// 7a42 - USBD_PMR
	// 7a43 - USBD_EP0Data
	// 7a44 - USBD_BIData
	// 7a45 - USBD_BOData
	// 7a46 - USBD_INTINData
	// 7a47 - USBD_EPEvent
	// 7a48 - USBD_GLOINT
	// 7a49 - USBD_INTEN
	// 7a4a - USBD_INT
	// 7a4b - USBD_SCI NTEN
	// 7a4c - USBD_SCINT
	// 7a4d - USBD_EPAutoSet
	// 7a4e - USBD_EPSetStall
	// 7a4f - USBD_EPBufClear
	// 7a50 - USBD_EPEvntClear
	// 7a51 - USBD_EP0WrtCount
	// 7a52 - USBD_BOWrtCount
	// 7a53 - USBD_EP0BufPointer
	// 7a54 - USBD_BIBufPointer
	// 7a55 - USBD_BOBufPointer
	// 7a56 - USBD_EP0RTR
	// 7a57 - USBD_EP0RR
	// 7a58 - USBD_EP0VR
	// 7a59 - USBD_EP0IR
	// 7a5a - USBD_EP0LR
	//
	// 7a60 - USBD_DMAWrtCountL
	// 7a61 - USBD_DMAWrtCountH
	// 7a62 - USBD_DMAAckL
	// 7a63 - USBD_DMAAckH
	// 7a64 - USBD_EPStall
	//
	// 7a67 - USBD_Device
	// 7a68 - USBD_NullPkt
	// 7a69 - USBD_DMAINT
	//
	// 7a6c - USBD_INTF

	map(0x007a80, 0x007a87).rw(m_gpl_dma, FUNC(gpl_dma_device::system_dma_params_channel0_r), FUNC(gpl_dma_device::system_dma_params_channel0_w));
	map(0x007a88, 0x007a8f).rw(m_gpl_dma, FUNC(gpl_dma_device::system_dma_params_channel1_r), FUNC(gpl_dma_device::system_dma_params_channel1_w));
	//
	// 7ab0 - DMA_SPRISize0
	// 7ab1 - DMA_SPRISize1
	//
	// 7abd - DMA_LineLength
	map(0x007abe, 0x007abe).rw(m_gpl_dma, FUNC(gpl_dma_device::system_dma_memtype_r), FUNC(gpl_dma_device::system_dma_memtype_w)); // 7abe - DMA_SS
	map(0x007abf, 0x007abf).rw(m_gpl_dma, FUNC(gpl_dma_device::system_dma_status_r), FUNC(gpl_dma_device::system_dma_status_w)); // 7abf - DMA_INT
	//
	// 7ac0 - CTS_Ctrl1
	// 7ac1 - CTS_CH
	// 7ac2 - CTS_DIV
	// 7ac3 - CTS_CYCLE
	// 7ac4 - CTS_Ctrl2
	// 7ac5 - CTS_Status
	// 7ac6 - CTS_Ctrl3
	//
	// 7ac8 - CTS_FIFOLevel
	// 7ac9 - CTS_CNT

	map(0x007af0, 0x007af0).rw(FUNC(generalplus_gpl951xx_device::byte_swap_r), FUNC(generalplus_gpl951xx_device::byte_swap_w)); // Byte_Swap
	// 7af1 - Nibble_Swap
	// 7af2 - TwoBit_Swap
	// 7af3 - Bit_Reverse

	// 7b20 - KS_Ctrl1
	// 7b21 - KS_Ctrl2
	//
	// 7b28 - KS_Data0
	// 7b29 - KS_Data1
	// 7b2a - KS_Data2
	// 7b2b - KS_Data3
	// 7b2c - KS_Data4
	// 7b2d - KS_Data5
	// 7b2e - KS_Data6
	// 7b2f - KS_Data7
	// 7b30 - KS_Data8
	// 7b31 - KS_Data9
	// 7b32 - KS_Data10

	map(0x007b40, 0x007b40).rw(FUNC(generalplus_gpl951xx_device::spifc_ctrl_r), FUNC(generalplus_gpl951xx_device::spifc_ctrl_w)); // SPIFC_Ctrl1
	map(0x007b41, 0x007b41).rw(FUNC(generalplus_gpl951xx_device::spifc_cmd_r), FUNC(generalplus_gpl951xx_device::spifc_cmd_w)); // SPIFC_CMD
	map(0x007b42, 0x007b42).rw(FUNC(generalplus_gpl951xx_device::spifc_para_r), FUNC(generalplus_gpl951xx_device::spifc_para_w)); // SPIFC_PARA
	map(0x007b43, 0x007b43).rw(FUNC(generalplus_gpl951xx_device::spifc_addrl_r), FUNC(generalplus_gpl951xx_device::spifc_addrl_w)); // 7b43 - SPIFC_ADDRL
	map(0x007b44, 0x007b44).rw(FUNC(generalplus_gpl951xx_device::spifc_addrh_r), FUNC(generalplus_gpl951xx_device::spifc_addrh_w)); // 7b44 - SPIFC_ADDRH
	map(0x007b45, 0x007b45).rw(FUNC(generalplus_gpl951xx_device::spifc_txdat_r), FUNC(generalplus_gpl951xx_device::spifc_txdat_w)); // 7b45 - SPIFC_TX_Dat
	map(0x007b46, 0x007b46).rw(FUNC(generalplus_gpl951xx_device::spifc_rxdat_r), FUNC(generalplus_gpl951xx_device::spifc_rxdat_w)); // SPIFC_RX_Data - values must be written and read from here, but is there any transformation?
	map(0x007b47, 0x007b47).rw(FUNC(generalplus_gpl951xx_device::spifc_tx_bc_r), FUNC(generalplus_gpl951xx_device::spifc_tx_bc_w)); // SPIFC_TX_BC
	map(0x007b48, 0x007b48).rw(FUNC(generalplus_gpl951xx_device::spifc_rx_bc_r), FUNC(generalplus_gpl951xx_device::spifc_rx_bc_w)); // SPIFC_RX_BC
	map(0x007b49, 0x007b49).rw(FUNC(generalplus_gpl951xx_device::spifc_timing_r), FUNC(generalplus_gpl951xx_device::spifc_timing_w)); // SPIFC_TIMING
	// 7b4a
	map(0x007b4b, 0x007b4b).rw(FUNC(generalplus_gpl951xx_device::spifc_ctrl2_r), FUNC(generalplus_gpl951xx_device::spifc_ctrl2_w)); // 7b4b - SPIFC_Ctrl2


	map(0x007b80, 0x007bbf).rw(m_spg_audio, FUNC(sunplus_gcm394_audio_device::control_r), FUNC(sunplus_gcm394_audio_device::control_w));
	map(0x007c00, 0x007dff).rw(m_spg_audio, FUNC(sunplus_gcm394_audio_device::audio_r), FUNC(sunplus_gcm394_audio_device::audio_w));
	map(0x007e00, 0x007fff).rw(m_spg_audio, FUNC(sunplus_gcm394_audio_device::audio_phase_r), FUNC(sunplus_gcm394_audio_device::audio_phase_w));

	map(0x008000, 0x008fff).rom().region("internal", 0);

	map(0x009000, 0x1fffff).r(FUNC(generalplus_gpl951xx_device::spi_direct_r));
	map(0x200000, 0x3fffff).r(FUNC(generalplus_gpl951xx_device::spi_direct_bank_r));
}

void generalplus_gpl951xx_device::update_interrupts(int state)
{
	if (m_gpl_timebase->timebase_irq_flag<0>() || m_gpl_timebase->timebase_irq_flag<1>())
	{
		set_state_unsynced(UNSP_IRQ7_LINE, ASSERT_LINE);
	}
	else
	{
		set_state_unsynced(UNSP_IRQ7_LINE, CLEAR_LINE);
	}

	if (m_gpl_timebase->timebase_irq_flag<2>())
	{
		set_state_unsynced(UNSP_IRQ6_LINE, ASSERT_LINE);
	}
	else
	{
		set_state_unsynced(UNSP_IRQ6_LINE, CLEAR_LINE);
	}

	if (((m_timer_ctrl[7] & 0x8000) && (m_timer_ctrl[7] & 0x4000)) ||
		((m_timer_ctrl[6] & 0x8000) && (m_timer_ctrl[6] & 0x4000)) ||
		((m_timer_ctrl[5] & 0x8000) && (m_timer_ctrl[5] & 0x4000)) ||
		((m_timer_ctrl[4] & 0x8000) && (m_timer_ctrl[4] & 0x4000)) ||
		((m_timer_ctrl[3] & 0x8000) && (m_timer_ctrl[3] & 0x4000)) ||
		((m_timer_ctrl[2] & 0x8000) && (m_timer_ctrl[2] & 0x4000)) ||
		((m_timer_ctrl[1] & 0x8000) && (m_timer_ctrl[1] & 0x4000)) ||
		((m_timer_ctrl[0] & 0x8000) && (m_timer_ctrl[0] & 0x4000))
		)
	{
		set_state_unsynced(UNSP_IRQ4_LINE, ASSERT_LINE);
	}
	else
	{
		set_state_unsynced(UNSP_IRQ4_LINE, CLEAR_LINE);
	}

	if ((m_gpl_chx->is_cha_fifo_empty_irq()) || (m_gpl_chx->is_chb_fifo_empty_irq()))
	{
		set_state_unsynced(UNSP_IRQ1_LINE, ASSERT_LINE);
	}
	else
	{
		set_state_unsynced(UNSP_IRQ1_LINE, CLEAR_LINE);
	}

}

u16 generalplus_gpl951xx_device::read_space(offs_t offset)
{
	address_space &space = this->space(AS_PROGRAM);
	u16 val = space.read_word(offset);
	return val;
}

void generalplus_gpl951xx_device::write_space(offs_t offset, u16 data)
{
	address_space &space = this->space(AS_PROGRAM);
	space.write_word(offset, data);
}

IRQ_CALLBACK_MEMBER(generalplus_gpl951xx_device::irq_vector_cb)
{
	if (irqline == UNSP_IRQ4_LINE)
		set_state_unsynced(UNSP_IRQ4_LINE, CLEAR_LINE);

	return 0;
}

void generalplus_gpl951xx_device::audioirq_w(int state)
{
	//set_state_unsynced(UNSP_IRQ5_LINE, state);
}

void generalplus_gpl951xx_device::videoirq_w(int state)
{
	set_state_unsynced(UNSP_IRQ5_LINE, state);
}

void generalplus_gpl951xx_device::device_add_mconfig(machine_config &config)
{
	SUNPLUS_GCM394_AUDIO(config, m_spg_audio, DERIVED_CLOCK(1, 1));
	m_spg_audio->write_irq_callback().set(FUNC(generalplus_gpl951xx_device::audioirq_w));
	m_spg_audio->space_read_callback().set(FUNC(generalplus_gpl951xx_device::read_space));
	m_spg_audio->add_route(0, *this, 1.0, 0);
	m_spg_audio->add_route(1, *this, 1.0, 1);

	// technically I think this gets mixed down to the same 'DAC' as the regular audio output
	DAC_16BIT_R2R_TWOS_COMPLEMENT(config, m_dac0, 0).add_route(0, *this, 1.0, 0);
	DAC_16BIT_R2R_TWOS_COMPLEMENT(config, m_dac1, 0).add_route(0, *this, 1.0, 1);

	GPL_DMA(config, m_gpl_dma);
	m_gpl_dma->space_read_callback().set(FUNC(generalplus_gpl951xx_device::read_space));
	m_gpl_dma->space_write_callback().set(FUNC(generalplus_gpl951xx_device::write_space));

	GPL_CHX(config, m_gpl_chx);
	m_gpl_chx->cha_write_callback().set(FUNC(generalplus_gpl951xx_device::dac_0_w));
	m_gpl_chx->chb_write_callback().set(FUNC(generalplus_gpl951xx_device::dac_1_w));

	GPL_TIMEBASE(config, m_gpl_timebase);
	m_gpl_timebase->updateirqs_callback().set(FUNC(generalplus_gpl951xx_device::update_interrupts));

	GCM394_VIDEO(config, m_spg_video, DERIVED_CLOCK(1, 1), DEVICE_SELF, m_screen);
	m_spg_video->write_video_irq_callback().set(FUNC(generalplus_gpl951xx_device::videoirq_w));
	m_spg_video->space_read_callback().set(FUNC(generalplus_gpl951xx_device::read_space));
	m_spg_video->set_video_space(DEVICE_SELF, AS_PROGRAM);

	TIMER(config, m_timer[0]).configure_generic(FUNC(generalplus_gpl951xx_device::timer_cb<0>));
	TIMER(config, m_timer[1]).configure_generic(FUNC(generalplus_gpl951xx_device::timer_cb<1>));
	TIMER(config, m_timer[2]).configure_generic(FUNC(generalplus_gpl951xx_device::timer_cb<2>));
	TIMER(config, m_timer[3]).configure_generic(FUNC(generalplus_gpl951xx_device::timer_cb<3>));
	// timers e and f are a little different
	TIMER(config, m_timer[4]).configure_generic(FUNC(generalplus_gpl951xx_device::timer_cb<4>));
	TIMER(config, m_timer[5]).configure_generic(FUNC(generalplus_gpl951xx_device::timer_cb<5>));

	// timers g and h are for the cha/chb DAC (and can overflow trigger each other, not the above)
	TIMER(config, m_timer[6]).configure_generic(FUNC(generalplus_gpl951xx_device::timer_cb<6>));
	TIMER(config, m_timer[7]).configure_generic(FUNC(generalplus_gpl951xx_device::timer_cb<7>));

	TIMER(config, m_keychange_timer).configure_periodic(FUNC(generalplus_gpl951xx_device::keychange_tick), attotime::from_hz(1000));
	TIMER(config, m_wdog_timer).configure_generic(FUNC(generalplus_gpl951xx_device::watchdog_timeout_tick));
	TIMER(config, m_wdog_reset_timer).configure_generic(FUNC(generalplus_gpl951xx_device::watchdog_reset_tick));

	GPL951XX_RTC(config, m_rtc);
}

// it is not currently confirmed that this is the same for all GPL951xx chips, but it has been verified across multiple devices
ROM_START( gpl951xx )
	ROM_REGION16_BE( 0x2000, "internal", 0 )
	ROM_LOAD16_WORD_SWAP( "gpl951.bin", 0x00000, 0x2000, CRC(2872d489) SHA1(01752267b404d1bd3a61efa928223eb9e147faa3) )
ROM_END

const tiny_rom_entry *generalplus_gpl951xx_device::device_rom_region() const
{
	return ROM_NAME( gpl951xx );
}

DEFINE_DEVICE_TYPE(GPL951XX, generalplus_gpl951xx_device, "gpl951xx", "GeneralPlus GPL951xx")

generalplus_gpl951xx_device::generalplus_gpl951xx_device(const machine_config &mconfig, device_type type, const char *tag, device_t *owner, u32 clock, address_map_constructor internal) :
	unsp_20_device(mconfig, type, tag, owner, clock, internal),
	device_mixer_interface(mconfig, *this),
	m_key_matrix_mode(false),
	m_key_matrix_punifrnd(false),
	m_spi_out(*this),
	m_spi_out_cmd(*this),
	m_spi_reset(*this),
	m_i80_cmd_out(*this),
	m_i80_data_out(*this),
	m_port_in(*this, 0),
	m_port_out(*this),
	m_adc_in(*this, 0),
	m_timer(*this, { "timer_a", "timer_b", "timer_c", "timer_d", "timer_e", "timer_f", "timer_g", "timer_h" }),
	m_keychange_timer(*this, "keychange_timer"),
	m_wdog_timer(*this, "wdog_timer"),
	m_wdog_reset_timer(*this, "wdog_reset_timer"),
	m_rtc(*this, "rtc"),
	m_gpl_chx(*this, "gpl_chx"),
	m_dac0(*this, "dac0"),
	m_dac1(*this, "dac1"),
	m_gpl_dma(*this, "gpl_dma"),
	m_gpl_timebase(*this, "gpl_timebase"),
	m_screen(*this, finder_base::DUMMY_TAG),
	m_spg_video(*this, "spgvideo"),
	m_spg_audio(*this, "spgaudio"),
	m_mainram(*this, "mainram")
{
}

generalplus_gpl951xx_device::generalplus_gpl951xx_device(const machine_config &mconfig, const char *tag, device_t *owner, u32 clock) :
	generalplus_gpl951xx_device(mconfig, GPL951XX, tag, owner, clock, address_map_constructor(FUNC(generalplus_gpl951xx_device::gpspi_direct_internal_map), this))
{
}

