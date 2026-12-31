// license:BSD-3-Clause
/***************************************************************************

    Bosch BMA150 triaxial accelerometer (SPI interface)

***************************************************************************/

#include "emu.h"
#include "bma150.h"

#include <algorithm>
#include <cmath>

DEFINE_DEVICE_TYPE(BMA150, bma150_device, "bma150", "Bosch BMA150 3-axis accelerometer")

bma150_device::bma150_device(const machine_config &mconfig, const char *tag, device_t *owner, u32 clock) :
	device_t(mconfig, BMA150, tag, owner, clock)
{
	reset_registers();
}

void bma150_device::device_start()
{
	save_item(NAME(m_registers));
	save_item(NAME(m_gravity));
	save_item(NAME(m_selected));
	save_item(NAME(m_have_address));
	save_item(NAME(m_read));
	save_item(NAME(m_address));
}

void bma150_device::device_reset()
{
	reset_registers();
	m_selected = false;
	m_have_address = false;
	m_read = false;
	m_address = 0;
}

void bma150_device::reset_registers()
{
	m_registers.fill(0);
	m_registers[0x00] = 0x02; // CHIP_ID
	m_registers[0x01] = 0x00; // VERSION
	m_registers[0x0a] = 0x00; // CONTROL
	m_registers[0x14] = 0x00; // RANGE/BANDWIDTH
	m_registers[0x15] = 0x80; // CONTROL: four-wire SPI
}

void bma150_device::set_gravity(double x, double y, double z)
{
	m_gravity = { x, y, z };
}

void bma150_device::cs_w(int state)
{
	const bool selected = (state == 0);
	if (selected == m_selected)
		return;

	m_selected = selected;
	m_have_address = false;
	m_read = false;
	m_address = 0;
}

u8 bma150_device::transfer(u8 mosi)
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
	{
		const u8 data = read_register(m_address);
		m_address = (m_address + 1) & 0x7f;
		return data;
	}

	write_register(m_address, mosi);
	m_address = (m_address + 1) & 0x7f;
	return 0x00;
}

double bma150_device::lsb_per_g() const
{
	switch ((m_registers[0x14] >> 3) & 3)
	{
	case 0: return 256.0; // +/-2 g
	case 1: return 128.0; // +/-4 g
	case 2: return 64.0;  // +/-8 g
	default: return 64.0;
	}
}

u16 bma150_device::axis10(unsigned index) const
{
	const double value = std::round(m_gravity[index] * lsb_per_g());
	const long clamped = std::clamp<long>(std::lround(value), -512, 511);
	return u16(clamped) & 0x03ff;
}

u8 bma150_device::data_lsb(unsigned index) const
{
	return u8(((axis10(index) & 3) << 6) | 0x01); // bit 0 = new data
}

u8 bma150_device::data_msb(unsigned index) const
{
	return u8((axis10(index) >> 2) & 0xff);
}

u8 bma150_device::read_register(u8 address)
{
	address &= 0x7f;
	switch (address)
	{
	case 0x00:
		return 0x02;
	case 0x01:
		return 0x00;
	case 0x02:
		return data_lsb(0);
	case 0x03:
		return data_msb(0);
	case 0x04:
		return data_lsb(1);
	case 0x05:
		return data_msb(1);
	case 0x06:
		return data_lsb(2);
	case 0x07:
		return data_msb(2);
	default:
		return m_registers[address];
	}
}

void bma150_device::write_register(u8 address, u8 data)
{
	address &= 0x7f;
	if ((address == 0x00) || ((address >= 0x02) && (address <= 0x0e)))
		return; // read-only

	switch (address)
	{
	case 0x0a:
		m_registers[address] = data & 0x7f;
		break;
	case 0x14:
		m_registers[address] = (m_registers[address] & 0xe0) | (data & 0x1f) | (data & 0xe0);
		break;
	case 0x15:
		m_registers[address] = data | 0x80; // keep four-wire SPI selected
		break;
	default:
		m_registers[address] = data;
		break;
	}
}
