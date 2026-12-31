// license:BSD-3-Clause
/***************************************************************************

    Furby Connect daughterboard

    Bit-banged SPI on GPIOC: clock IOC6, MOSI IOC7, MISO IOC8, /CS IOC10.
    Provides touch-pad state and a simple motor position model.

***************************************************************************/

#include "emu.h"
#include "furby_daughterboard.h"

#include <cmath>

DEFINE_DEVICE_TYPE(FURBY_DAUGHTERBOARD, furby_daughterboard_device, "furby_daughterboard", "Furby Connect daughterboard")

furby_daughterboard_device::furby_daughterboard_device(const machine_config &mconfig, const char *tag, device_t *owner, u32 clock) :
	device_t(mconfig, FURBY_DAUGHTERBOARD, tag, owner, clock),
	m_miso_cb(*this)
{
}

void furby_daughterboard_device::device_start()
{
	save_item(NAME(m_caps));
	save_item(NAME(m_selected));
	save_item(NAME(m_have_cmd));
	save_item(NAME(m_reading));
	save_item(NAME(m_has_data));
	save_item(NAME(m_miso));
	save_item(NAME(m_cmd));
	save_item(NAME(m_shift));
	save_item(NAME(m_data));
	save_item(NAME(m_out));
	save_item(NAME(m_speed));
	save_item(NAME(m_bits));
	save_item(NAME(m_out_bit));
	save_item(NAME(m_from));
	save_item(NAME(m_target));
	save_item(NAME(m_t0));
	save_item(NAME(m_t1));
}

void furby_daughterboard_device::device_reset()
{
	m_caps = 0;
	m_selected = false;
	m_have_cmd = false;
	m_reading = false;
	m_has_data = false;
	m_miso = false;
	m_cmd = 0;
	m_shift = 0;
	m_data = 0;
	m_out = 0;
	m_speed = 0;
	m_bits = 0;
	m_out_bit = 0;
	m_from = 10.0;
	m_target = 10.0;
	m_t0 = 0.0;
	m_t1 = 0.0;
	m_miso_cb(0);
}

double furby_daughterboard_device::now() const
{
	return machine().time().as_double();
}

bool furby_daughterboard_device::motor_moving() const
{
	return now() < m_t1;
}

double furby_daughterboard_device::motor_position() const
{
	const double t = now();
	if ((t >= m_t1) || (m_t1 <= m_t0))
		return m_target;
	if (t <= m_t0)
		return m_from;
	return m_from + (m_target - m_from) * (t - m_t0) / (m_t1 - m_t0);
}

void furby_daughterboard_device::drive_miso(bool level)
{
	m_miso = level;
	m_miso_cb(level ? 1 : 0);
}

void furby_daughterboard_device::begin_transaction()
{
	m_selected = true;
	m_have_cmd = false;
	m_reading = false;
	m_bits = 0;
	m_shift = 0;
	m_has_data = false;
	m_data = 0;
	m_out = 0;
	m_out_bit = 0;
	drive_miso(false);
}

void furby_daughterboard_device::end_transaction()
{
	m_selected = false;
	if (m_have_cmd && !m_reading && (m_cmd == 0x20) && m_has_data)
		start_move(m_data);
	drive_miso(false);
}

bool furby_daughterboard_device::is_read_command(u8 command) const
{
	switch (command)
	{
	case 0x60: case 0x61: case 0x70: case 0x80: case 0x81: case 0x88: case 0x90:
	case 0xa2: case 0xb1: case 0xc0: case 0xc1: case 0xd0: case 0xe2: case 0x13:
		return true;
	default:
		return false;
	}
}

u8 furby_daughterboard_device::read_reply(u8 command) const
{
	switch (command)
	{
	case 0xc0:
		return m_caps;
	case 0x70:
		return motor_moving() ? 0x01 : 0x00;
	default:
		return 0x00;
	}
}

void furby_daughterboard_device::start_move(u8 data)
{
	static constexpr double kStepSeconds[4] = { 0.100, 0.100, 0.060, 0.040 };
	const double here = motor_position();
	const double t = now();
	m_speed = (data >> 4) & 3;
	m_from = here;
	m_target = data & 15;
	m_t0 = t;
	m_t1 = t + std::fabs(m_target - m_from) * kStepSeconds[m_speed];
}

void furby_daughterboard_device::handle_clock_rise(u16 after)
{
	if (m_reading)
	{
		const bool level = (m_out_bit < 8) && ((m_out >> (7 - m_out_bit)) & 1);
		drive_miso(level);
		++m_out_bit;
		return;
	}

	m_shift = u8((m_shift << 1) | ((after >> 7) & 1));
	if (++m_bits < 8)
		return;

	m_bits = 0;
	handle_command_byte();
	m_shift = 0;
}

void furby_daughterboard_device::handle_command_byte()
{
	if (!m_have_cmd)
	{
		m_have_cmd = true;
		m_cmd = m_shift;
		if (is_read_command(m_cmd))
		{
			m_reading = true;
			m_out = read_reply(m_cmd);
		}
	}
	else if (!m_has_data)
	{
		m_has_data = true;
		m_data = m_shift;
	}
}

void furby_daughterboard_device::pin_change(unsigned port, u16 before, u16 after)
{
	if (port != 2)
		return;

	const bool cs_low = !((after >> 10) & 1);
	const bool was_low = !((before >> 10) & 1);
	if (cs_low && !was_low)
		begin_transaction();
	else if (!cs_low && was_low && m_selected)
	{
		end_transaction();
		return;
	}

	if (!m_selected)
		return;

	const bool clock_rise = !((before >> 6) & 1) && ((after >> 6) & 1);
	if (clock_rise)
		handle_clock_rise(after);
}
