// license:BSD-3-Clause
#ifndef MAME_TVGAMES_FURBY_DAUGHTERBOARD_H
#define MAME_TVGAMES_FURBY_DAUGHTERBOARD_H

#pragma once


class furby_daughterboard_device : public device_t
{
public:
	furby_daughterboard_device(const machine_config &mconfig, const char *tag, device_t *owner, u32 clock = 0);

	auto miso_cb() { return m_miso_cb.bind(); }

	void pin_change(unsigned port, u16 before, u16 after);
	void set_caps(u8 caps) { m_caps = caps; }

	// drive the MISO output again at its current level
	void resync_outputs() { m_miso_cb(m_miso ? 1 : 0); }

	bool motor_moving() const;
	double motor_position() const;

protected:
	virtual void device_start() override ATTR_COLD;
	virtual void device_reset() override ATTR_COLD;

private:
	void begin_transaction();
	void end_transaction();
	void start_move(u8 data);
	void drive_miso(bool level);
	void handle_clock_rise(u16 after);
	void handle_command_byte();
	bool is_read_command(u8 command) const;
	u8 read_reply(u8 command) const;
	double now() const;

	devcb_write_line m_miso_cb;

	u8 m_caps = 0;
	bool m_selected = false;
	bool m_have_cmd = false;
	bool m_reading = false;
	bool m_has_data = false;
	bool m_miso = false;
	u8 m_cmd = 0;
	u8 m_shift = 0;
	u8 m_data = 0;
	u8 m_out = 0;
	u8 m_speed = 0;
	unsigned m_bits = 0;
	unsigned m_out_bit = 0;
	double m_from = 10.0;
	double m_target = 10.0;
	double m_t0 = 0.0;
	double m_t1 = 0.0;
};

DECLARE_DEVICE_TYPE(FURBY_DAUGHTERBOARD, furby_daughterboard_device)

#endif // MAME_TVGAMES_FURBY_DAUGHTERBOARD_H
