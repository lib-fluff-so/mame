// license:BSD-3-Clause
// copyright-holders:David Haywood
#ifndef MAME_TVGAMES_GENERALPLUS_GPL16250_ROMRAM_H
#define MAME_TVGAMES_GENERALPLUS_GPL16250_ROMRAM_H

#pragma once

#include "generalplus_gpl16250.h"

#include "bus/generic/carts.h"
#include "bus/generic/slot.h"
#include "machine/generalplus_gpl162xx_soc.h"
#include "machine/i2cmem.h"

#include "screen.h"
#include "speaker.h"


class wrlshunt_game_state : public gcm394_game_state
{
public:
	wrlshunt_game_state(const machine_config &mconfig, device_type type, const char *tag) :
		gcm394_game_state(mconfig, type, tag)
	{
	}

	void gpl16250va_romram(machine_config &config) ATTR_COLD;
	void gpl16220a_romram(machine_config &config) ATTR_COLD;
	void gpl16258vb_romram(machine_config &config) ATTR_COLD;

	void init_wrlshunt() ATTR_COLD;
	void init_ths() ATTR_COLD;

protected:
	virtual void machine_start() override ATTR_COLD;
	virtual void machine_reset() override ATTR_COLD;

	virtual u16 porta_r() override;
	virtual void porta_w(u16 data) override;

	std::vector<u16> m_sdram;

private:
	virtual u16 cs0_r(offs_t offset) override;
	virtual void cs0_w(offs_t offset, u16 data) override;
	virtual u16 cs1_r(offs_t offset) override;
	virtual void cs1_w(offs_t offset, u16 data) override;

	void common_config(machine_config &config) ATTR_COLD;

	int m_romwords_mask = 0;
};

class jak_s500_game_state : public wrlshunt_game_state
{
public:
	jak_s500_game_state(const machine_config &mconfig, device_type type, const char *tag) :
		wrlshunt_game_state(mconfig, type, tag)
	{
	}

protected:
	virtual void machine_reset() override ATTR_COLD;

	virtual u16 porta_r() override;
	virtual u16 portb_r() override;
};

class lazertag_game_state : public jak_s500_game_state
{
public:
	lazertag_game_state(const machine_config &mconfig, device_type type, const char *tag) :
		jak_s500_game_state(mconfig, type, tag)
	{
	}

protected:
	virtual void machine_reset() override ATTR_COLD;
};


class paccon_game_state : public jak_s500_game_state
{
public:
	paccon_game_state(const machine_config &mconfig, device_type type, const char *tag) :
		jak_s500_game_state(mconfig, type, tag),
		m_i2cmem(*this, "i2cmem")
	{
	}

	void paccon(machine_config &config) ATTR_COLD;

protected:
	virtual void machine_start() override ATTR_COLD;
	virtual void machine_reset() override ATTR_COLD;

private:
	required_device<i2c_24c16_device> m_i2cmem;

	memory_passthrough_handler m_portb_read_tap;
	memory_passthrough_handler m_portb_write_tap;

	uint16_t m_paccon_portb_buf = 0;
	uint16_t m_paccon_portb_dir = 0;
	uint16_t m_paccon_portb_attr = 0;
	int m_paccon_i2c_sda = -1;
	int m_paccon_i2c_scl = -1;

	bool paccon_host_sda_low() const { return (m_paccon_portb_dir & 0x0010) && (((m_paccon_portb_buf ^ m_paccon_portb_attr) & 0x0010) != 0); }
	bool paccon_host_scl_low() const { return (m_paccon_portb_dir & 0x0020) && (((m_paccon_portb_buf ^ m_paccon_portb_attr) & 0x0020) != 0); }
	uint16_t paccon_portb_sda() const { return paccon_host_sda_low() ? 0 : (m_i2cmem->read_sda() ? 1 : 0); }
	void paccon_i2c_update();

	u16 paccon_speedup_hack_r();
};

class jak_pf_game_state : public jak_s500_game_state
{
public:
	jak_pf_game_state(const machine_config &mconfig, device_type type, const char *tag) :
		jak_s500_game_state(mconfig, type, tag)
	{
	}

protected:
	virtual void machine_reset() override ATTR_COLD;

private:
	u16 jak_pf_speedup_hack_r();
	u16 jak_pf_speedup_hack2_r();
};


class jak_prft_game_state : public jak_s500_game_state
{
public:
	jak_prft_game_state(const machine_config &mconfig, device_type type, const char *tag) :
		jak_s500_game_state(mconfig, type, tag)
	{
	}

protected:
	virtual void machine_reset() override ATTR_COLD;
};


#endif // MAME_TVGAMES_GENERALPLUS_GPL16250_ROMRAM_H
