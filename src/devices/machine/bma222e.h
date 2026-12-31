// license:BSD-3-Clause
#ifndef MAME_MACHINE_BMA222E_H
#define MAME_MACHINE_BMA222E_H

#pragma once

#include <array>

class bma222e_device : public device_t
{
public:
	bma222e_device(const machine_config &mconfig, const char *tag, device_t *owner, u32 clock = 0);

	// active-low SPI chip select and byte transfer
	void cs_w(int state);
	u8 transfer(u8 mosi);

	void set_gravity(double x, double y, double z);

protected:
	virtual void device_start() override ATTR_COLD;
	virtual void device_reset() override ATTR_COLD;

private:
	static constexpr u8 REGISTER_COUNT = 0x80;

	void reset_registers();
	u8 read_register(u8 address);
	void write_register(u8 address, u8 data);
	s8 axis(unsigned index) const;

	std::array<u8, REGISTER_COUNT> m_registers{};
	std::array<double, 3> m_gravity{};
	bool m_selected = false;
	bool m_have_address = false;
	bool m_read = false;
	u8 m_address = 0;
};

DECLARE_DEVICE_TYPE(BMA222E, bma222e_device)

#endif // MAME_MACHINE_BMA222E_H
