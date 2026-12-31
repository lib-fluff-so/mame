// license:BSD-3-Clause
/***************************************************************************

    Bosch BMA222E triaxial accelerometer (SPI interface)

***************************************************************************/

#include "emu.h"
#include "bma222e.h"

#include <algorithm>
#include <cmath>

DEFINE_DEVICE_TYPE(BMA222E, bma222e_device, "bma222e", "Bosch BMA222E 3-axis accelerometer")

bma222e_device::bma222e_device(const machine_config &mconfig, const char *tag, device_t *owner, u32 clock) :
	device_t(mconfig, BMA222E, tag, owner, clock)
{
	reset_registers();
}

void bma222e_device::device_start()
{
	save_item(NAME(m_registers));
	save_item(NAME(m_gravity));
	save_item(NAME(m_selected));
	save_item(NAME(m_have_address));
	save_item(NAME(m_read));
	save_item(NAME(m_address));
}

void bma222e_device::device_reset()
{
	reset_registers();
	m_selected = false;
	m_have_address = false;
	m_read = false;
	m_address = 0;
}

void bma222e_device::reset_registers()
{
	m_registers.fill(0);
	m_registers[0x00] = 0xf8; // CHIP_ID
	m_registers[0x0f] = 0x03; // PMU_RANGE: +/-2 g
}

void bma222e_device::set_gravity(double x, double y, double z)
{
	m_gravity = { x, y, z };
}

void bma222e_device::cs_w(int state)
{
	const bool selected = (state == 0);
	if (selected == m_selected)
		return;

	m_selected = selected;
	m_have_address = false;
}

u8 bma222e_device::transfer(u8 mosi)
{
	if (!m_selected)
		return 0xff;

	if (!m_have_address)
	{
		m_have_address = true;
		m_read = (mosi & 0x80) != 0;
		m_address = mosi & 0x7f;
		return 0x00;
	}

	if (m_read)
		return read_register(m_address++);

	write_register(m_address++, mosi);
	return 0x00;
}

s8 bma222e_device::axis(unsigned index) const
{
	double lsb_per_g = 64.0;
	switch (m_registers[0x0f] & 0x0f)
	{
	case 0x05: lsb_per_g = 32.0; break;
	case 0x08: lsb_per_g = 16.0; break;
	case 0x0c: lsb_per_g = 8.0;  break;
	default: break;
	}

	const double value = std::round(m_gravity[index] * lsb_per_g);
	return s8(std::clamp(value, -128.0, 127.0));
}

u8 bma222e_device::read_register(u8 address)
{
	address &= 0x7f;
	switch (address)
	{
	case 0x02:
	case 0x04:
	case 0x06:
		return 0x01;
	case 0x03:
		return u8(axis(0));
	case 0x05:
		return u8(axis(1));
	case 0x07:
		return u8(axis(2));
	case 0x08:
	case 0x14:
		return 0x00;
	default:
		return m_registers[address];
	}
}

void bma222e_device::write_register(u8 address, u8 data)
{
	address &= 0x7f;
	if (address == 0x14)
	{
		if (data == 0xb6)
			reset_registers();
		return;
	}
	if ((address == 0x00) || ((address >= 0x02) && (address <= 0x0e)))
		return;
	m_registers[address] = data;
}
