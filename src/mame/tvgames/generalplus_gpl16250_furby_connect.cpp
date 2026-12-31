// license:BSD-3-Clause
/*
    Hasbro Furby Connect (GPL162004A / GPL16250VA-class SoC)

    Boots the SPI NOR GameCode image from the internal boot ROM, with the
    TC58BVG0S3 NAND on the NAND controller and 16 MiB SDRAM on CS1.
*/

#include "emu.h"
#include "furby_daughterboard.h"
#include "furby_nordic_spi_link.h"
#include "generalplus_gpl16250.h"
#include "machine/bma222e.h"
#include "machine/generic_spi_flash.h"
#include "machine/nandflash.h"

#include <array>

namespace {

class furby_connect_state : public gcm394_game_state
{
public:
	furby_connect_state(const machine_config &mconfig, device_type type, const char *tag) :
		gcm394_game_state(mconfig, type, tag),
		m_spi_flash(*this, "spiflash"),
		m_accel(*this, "accel"),
		m_nrf(*this, "nrf"),
		m_daughterboard(*this, "daughterboard"),
		m_nand(*this, "nand"),
		m_sdram(0x800000),
		m_flash_cs(false),
		m_accel_cs(false),
		m_nrf_cs(false)
	{
	}

	void furby_connect(machine_config &config) ATTR_COLD;

protected:
	virtual void machine_start() override ATTR_COLD;
	virtual void machine_reset() override ATTR_COLD;
	u32 screen_update(screen_device &screen, bitmap_rgb32 &bitmap, const rectangle &cliprect);

	virtual u16 cs0_r(offs_t offset) override;
	virtual void cs0_w(offs_t offset, u16 data) override;
	virtual u16 cs1_r(offs_t offset) override;
	virtual void cs1_w(offs_t offset, u16 data) override;
	virtual u16 cs2_r(offs_t offset) override;
	virtual void cs2_w(offs_t offset, u16 data) override;
	virtual u16 cs3_r(offs_t offset) override;
	virtual void cs3_w(offs_t offset, u16 data) override;
	virtual u16 cs4_r(offs_t offset) override;
	virtual void cs4_w(offs_t offset, u16 data) override;

private:
	static constexpr unsigned kEyeSize = 128;
	static constexpr unsigned kEyeGap = 8;
	static constexpr unsigned kEyeVBlank = 22;

	void update_spi_cs();
	void update_controls();
	void gpio_changed(unsigned port, u16 before, u16 after);
	void nrf_ready_w(int state);
	void daughterboard_miso_w(int state);
	void spi_out(u8 data);
	void spi_reset(u8 data);
	void tft_panel_write(u16 data);
	void capture_eye(unsigned panel);

	required_device<generic_spi_flash_device> m_spi_flash;
	required_device<bma222e_device> m_accel;
	required_device<furby_nordic_spi_link_device> m_nrf;
	required_device<furby_daughterboard_device> m_daughterboard;
	required_device<toshiba_tc58bvg0s3_device> m_nand;
	std::vector<u16> m_sdram;
	std::array<std::array<uint32_t, kEyeSize * kEyeSize>, 2> m_eye{};
	bool m_flash_cs;
	bool m_accel_cs;
	bool m_nrf_cs;
};

u16 furby_connect_state::cs0_r(offs_t offset) { return 0x0000; }
void furby_connect_state::cs0_w(offs_t offset, u16 data) { }

u16 furby_connect_state::cs1_r(offs_t offset)
{
	return (offset < m_sdram.size()) ? m_sdram[offset] : 0x0000;
}

void furby_connect_state::cs1_w(offs_t offset, u16 data)
{
	if (offset < m_sdram.size())
		m_sdram[offset] = data;
}

u16 furby_connect_state::cs2_r(offs_t offset) { return 0x0000; }
void furby_connect_state::cs2_w(offs_t offset, u16 data) { }
u16 furby_connect_state::cs3_r(offs_t offset) { return 0x0000; }
void furby_connect_state::cs3_w(offs_t offset, u16 data) { }
u16 furby_connect_state::cs4_r(offs_t offset) { return 0x0000; }
void furby_connect_state::cs4_w(offs_t offset, u16 data) { }

void furby_connect_state::update_spi_cs()
{
	const u16 pins_b = m_maincpu->gpio_pins(1);
	const u16 dir_b = m_maincpu->gpio_dir(1);
	const u16 pins_e = m_maincpu->gpio_pins(4);
	const u16 dir_e = m_maincpu->gpio_dir(4);
	const bool cs_b4 = (pins_b & (1 << 4)) == 0; // boot ROM / SPI flash CS on IOB4
	const bool cs_e15 = ((pins_e & (1 << 15)) == 0) && ((dir_e & (1 << 15)) != 0); // firmware usage on IOE15
	const bool flash = cs_b4 || cs_e15;
	const bool accel = ((pins_b & (1 << 10)) == 0) && ((dir_b & (1 << 10)) != 0); // BMA222E CS on IOB10
	const bool nrf = ((pins_b & (1 << 11)) == 0) && ((dir_b & (1 << 11)) != 0); // nRF51822 CS on IOB11
	if (flash != m_flash_cs)
	{
		m_flash_cs = flash;
		m_spi_flash->cs_w(flash ? 0 : 1);
	}
	if (accel != m_accel_cs)
	{
		m_accel_cs = accel;
		m_accel->cs_w(accel ? 0 : 1);
	}
	if (nrf != m_nrf_cs)
	{
		m_nrf_cs = nrf;
		m_nrf->cs_w(nrf ? 0 : 1);
	}
}

void furby_connect_state::update_controls()
{
	// Active-low antenna/tongue/tail switches on IOA8..IOA13.
	const u16 in0 = m_io[0]->read();
	static constexpr u16 kPortAMasks[] = { 0x0100, 0x0200, 0x0400, 0x0800, 0x1000, 0x2000 };
	for (u16 mask : kPortAMasks)
	{
		if ((in0 & mask) == 0)
			m_maincpu->gpio_drive_input(0, mask, 0);
		else
			m_maincpu->gpio_release_input(0, mask);
	}

	// Active-high production test contact on IOB14.
	if (m_io[1]->read() & 0x4000)
		m_maincpu->gpio_drive_input(1, 0x4000, 0x4000);
	else
		m_maincpu->gpio_release_input(1, 0x4000);

	// Capacitive touch pads on the daughterboard (command C0).
	const u16 in2 = m_io[2]->read();
	u8 caps = 0;
	if (in2 & 0x0001) caps |= 0x01; // head
	if (in2 & 0x0002) caps |= 0x02; // tummy
	if (in2 & 0x0004) caps |= 0x04; // left side
	if (in2 & 0x0008) caps |= 0x08; // right side
	m_daughterboard->set_caps(caps);
}

void furby_connect_state::gpio_changed(unsigned port, u16 before, u16 after)
{
	update_spi_cs();
	m_daughterboard->pin_change(port, before, after);
}

void furby_connect_state::nrf_ready_w(int state)
{
	m_maincpu->gpio_drive_input(2, 0x0800, state ? 0x0800 : 0);
}

void furby_connect_state::daughterboard_miso_w(int state)
{
	m_maincpu->gpio_drive_input(2, 0x0100, state ? 0x0100 : 0);
}

void furby_connect_state::spi_out(u8 data)
{
	u8 miso = 0xff;
	if (m_nrf_cs)
		miso = m_nrf->transfer(data);
	if (m_flash_cs)
	{
		m_spi_flash->write(data);
		miso = m_spi_flash->read();
	}
	if (m_accel_cs)
		miso = m_accel->transfer(data);
	m_maincpu->recieve_spi_fifo_data(miso);
}

void furby_connect_state::spi_reset(u8 data)
{
	m_spi_flash->set_ready();
}

void furby_connect_state::tft_panel_write(u16 data)
{
	if ((data & 0x00ff) != 0x2c)
		return;

	const u16 c = m_maincpu->gpio_pins(2);
	const bool sel5 = !(c & (1u << 5));
	const bool sel9 = !(c & (1u << 9));
	if (sel5 != sel9)
		capture_eye(sel5 ? 0 : 1);
}

void furby_connect_state::capture_eye(unsigned panel)
{
	const bool highres = m_maincpu->tft_highres();
	const unsigned w = highres ? 640 : 320;
	const unsigned h = highres ? 480 : 240;

	bitmap_rgb32 frame(w, h);
	frame.fill(0);
	m_maincpu->screen_update(*m_screen, frame, frame.cliprect());

	unsigned x0 = m_maincpu->tft_show_x();
	unsigned y0 = m_maincpu->tft_show_y();
	if (x0 + kEyeSize > w)
		x0 = 0;
	if (y0 + kEyeSize > h)
		y0 = 0;

	for (unsigned y = 0; y < kEyeSize; ++y)
		for (unsigned x = 0; x < kEyeSize; ++x)
			m_eye[panel][y * kEyeSize + x] = frame.pix(y0 + y, x0 + x);
}

void furby_connect_state::machine_start()
{
	gcm394_game_state::machine_start();
	save_item(NAME(m_eye));
	m_spi_flash->set_rom_ptr(memregion("spi")->base());
	m_spi_flash->set_rom_size(memregion("spi")->bytes());
	m_flash_cs = false;
	m_accel_cs = false;
	m_nrf_cs = false;
	update_spi_cs();
}

void furby_connect_state::machine_reset()
{
	gcm394_game_state::machine_reset();
	m_flash_cs = false;
	m_accel_cs = false;
	m_nrf_cs = false;
	update_spi_cs();
	m_nrf->resync_outputs();
	m_daughterboard->resync_outputs();
	update_controls();
}

u32 furby_connect_state::screen_update(screen_device &screen, bitmap_rgb32 &bitmap, const rectangle &cliprect)
{
	update_controls();
	bitmap.fill(0x000000, cliprect);

	// Eye backlight is IOB13: the firmware drives it high to light the
	// panels. Unlit panels stay faintly visible on an LCD.
	const bool backlight = (m_maincpu->gpio_dir(1) & 0x2000) && (m_maincpu->gpio_pins(1) & 0x2000);
	const unsigned pct = backlight ? 100 : 8;

	const rectangle &vis = screen.visible_area();
	const int total_w = kEyeSize * 2 + kEyeGap;
	const int xbase = vis.left() + (vis.width() - total_w) / 2;
	const int ybase = vis.top() + (vis.height() - kEyeSize) / 2;

	for (unsigned panel = 0; panel < 2; ++panel)
	{
		const int xoff = xbase + panel * (kEyeSize + kEyeGap);
		for (unsigned y = 0; y < kEyeSize; ++y)
		{
			const int dy = ybase + y;
			if (dy < cliprect.top() || dy > cliprect.bottom())
				continue;
			for (unsigned x = 0; x < kEyeSize; ++x)
			{
				const int dx = xoff + x;
				if (dx >= cliprect.left() && dx <= cliprect.right())
				{
					uint32_t col = m_eye[panel][y * kEyeSize + x];
					if (pct != 100)
					{
						const uint32_t r = ((col >> 16) & 0xff) * pct / 100;
						const uint32_t g = ((col >> 8) & 0xff) * pct / 100;
						const uint32_t b = (col & 0xff) * pct / 100;
						col = (r << 16) | (g << 8) | b;
					}
					bitmap.pix(dy, dx) = col;
				}
			}
		}
	}
	return 0;
}

void furby_connect_state::furby_connect(machine_config &config)
{
	set_addrmap(0, &gcm394_game_state::cs_map_base);

	GPL16250VA(config, m_maincpu, 96000000, m_screen);
	m_maincpu->set_default_bios_tag("unk");
	m_maincpu->porta_in().set_ioport("IN0");
	m_maincpu->portb_in().set_ioport("IN1");
	m_maincpu->portc_in().set_ioport("IN2");
	m_maincpu->set_irq_acknowledge_callback(m_maincpu, FUNC(generalplus_gpl162xx_base_device::irq_vector_cb));
	m_maincpu->add_route(ALL_OUTPUTS, "speaker", 0.5, 0);
	m_maincpu->add_route(ALL_OUTPUTS, "speaker", 0.5, 1);
	m_maincpu->set_bootmode(0);
	m_maincpu->set_cs_config_callback(FUNC(gcm394_game_state::cs_callback));
	m_maincpu->set_cs_space(DEVICE_SELF, 0);
	m_maincpu->set_gpio_pin_model(true);
	m_maincpu->set_periodic_irq6(false);
	m_maincpu->set_timer_interrupts(true);
	m_maincpu->set_gpio_change_callback(FUNC(furby_connect_state::gpio_changed));
	m_maincpu->nand_command_out().set(m_nand, FUNC(nand_device::command_w));
	m_maincpu->nand_address_out().set(m_nand, FUNC(nand_device::address_w));
	m_maincpu->nand_data_out().set(m_nand, FUNC(nand_device::data_w));
	m_maincpu->nand_data_in().set(m_nand, FUNC(nand_device::data_r));
	m_maincpu->spi_out().set(FUNC(furby_connect_state::spi_out));
	m_maincpu->spi_reset().set(FUNC(furby_connect_state::spi_reset));
	m_maincpu->set_tft_panel_mode(true);
	m_maincpu->set_fixed_screen_area();
	m_maincpu->set_tft_panel_write_callback(FUNC(furby_connect_state::tft_panel_write));

	SCREEN(config, m_screen).set_lcd();
	m_screen->set_refresh_hz(60);
	m_screen->set_size(kEyeSize * 2 + kEyeGap, kEyeSize + kEyeVBlank);
	m_screen->set_visarea(0, (kEyeSize * 2 + kEyeGap) - 1, 0, kEyeSize - 1);
	m_screen->set_screen_update(FUNC(furby_connect_state::screen_update));
	m_screen->screen_vblank().set(m_maincpu, FUNC(generalplus_gpl16250va_device::vblank));

	SPEAKER(config, "speaker", 2).front();

	GENERIC_SPI_FLASH(config, m_spi_flash);
	m_spi_flash->set_jedec_manufacturer(0xc2);
	m_spi_flash->set_jedec_memtype(0x20);
	m_spi_flash->set_jedec_capacity(0x14);
	m_spi_flash->set_single_byte_status_read();

	BMA222E(config, m_accel);
	m_accel->set_gravity(0.0, -1.0, 0.0);

	FURBY_NORDIC_SPI_LINK(config, m_nrf);
	m_nrf->ready_cb().set(FUNC(furby_connect_state::nrf_ready_w));

	FURBY_DAUGHTERBOARD(config, m_daughterboard);
	m_daughterboard->miso_cb().set(FUNC(furby_connect_state::daughterboard_miso_w));

	TOSHIBA_TC58BVG0S3(config, m_nand);
}

static INPUT_PORTS_START( furby_connect )
	PORT_START("IN0")
	PORT_BIT( 0x0100, IP_ACTIVE_LOW, IPT_JOYSTICK_UP )    PORT_CODE(KEYCODE_UP)    PORT_NAME("Antenna Up")
	PORT_BIT( 0x0200, IP_ACTIVE_LOW, IPT_JOYSTICK_DOWN )  PORT_CODE(KEYCODE_DOWN)  PORT_NAME("Antenna Down")
	PORT_BIT( 0x0400, IP_ACTIVE_LOW, IPT_JOYSTICK_LEFT )  PORT_CODE(KEYCODE_LEFT)  PORT_NAME("Antenna Left")
	PORT_BIT( 0x0800, IP_ACTIVE_LOW, IPT_JOYSTICK_RIGHT ) PORT_CODE(KEYCODE_RIGHT) PORT_NAME("Antenna Right")
	PORT_BIT( 0x1000, IP_ACTIVE_LOW, IPT_BUTTON1 )        PORT_CODE(KEYCODE_Z)     PORT_NAME("Tongue")
	PORT_BIT( 0x2000, IP_ACTIVE_LOW, IPT_BUTTON2 )        PORT_CODE(KEYCODE_X)     PORT_NAME("Tail")
	PORT_BIT( 0x00ff, IP_ACTIVE_LOW, IPT_UNUSED )
	PORT_BIT( 0xc000, IP_ACTIVE_LOW, IPT_UNUSED )

	PORT_START("IN1")
	PORT_BIT( 0x4000, IP_ACTIVE_HIGH, IPT_BUTTON3 ) PORT_CODE(KEYCODE_7) PORT_NAME("Test Contact")
	PORT_BIT( 0x3fff, IP_ACTIVE_HIGH, IPT_UNUSED )
	PORT_BIT( 0x8000, IP_ACTIVE_HIGH, IPT_UNUSED )

	PORT_START("IN2")
	PORT_BIT( 0x0001, IP_ACTIVE_HIGH, IPT_BUTTON4 ) PORT_CODE(KEYCODE_8)     PORT_NAME("Touch Head")
	PORT_BIT( 0x0002, IP_ACTIVE_HIGH, IPT_BUTTON5 ) PORT_CODE(KEYCODE_9)     PORT_NAME("Touch Tummy")
	PORT_BIT( 0x0004, IP_ACTIVE_HIGH, IPT_BUTTON6 ) PORT_CODE(KEYCODE_0)     PORT_NAME("Touch Left Side")
	PORT_BIT( 0x0008, IP_ACTIVE_HIGH, IPT_BUTTON7 ) PORT_CODE(KEYCODE_MINUS) PORT_NAME("Touch Right Side")
	PORT_BIT( 0xfff0, IP_ACTIVE_HIGH, IPT_UNUSED )
INPUT_PORTS_END

ROM_START( furby_connect )
	ROM_REGION( 0x100000, "spi", ROMREGION_ERASEFF )
	ROM_LOAD( "gamecode.bin", 0x000000, 0x0dfdee, CRC(5d549fa5) SHA1(4d5e9c102ee5eef5cf47371a50061e825a27860c) )

	ROM_REGION( 0x8400000, "nand", ROMREGION_ERASEFF )
	ROM_LOAD( "nand.bin", 0x000000, 0x8400000, CRC(a2363b06) SHA1(4a6143771d28894be46e3c1000b2b6194fe34733) )
ROM_END

} // anonymous namespace

CONS( 2016, furby_connect, 0, 0, furby_connect, furby_connect, furby_connect_state, empty_init, "Hasbro", "Furby Connect", MACHINE_NOT_WORKING | MACHINE_IMPERFECT_SOUND )
