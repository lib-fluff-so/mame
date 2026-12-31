// license:BSD-3-Clause
/*
    Hasbro Furby Connect (GPL162004A / GPL16250VA-class SoC)

    Boots the SPI NOR GameCode image from the internal boot ROM, with the
    TC58BVG0S3 NAND on the NAND controller and 16 MiB SDRAM on CS1.
*/

#include "emu.h"
#include "generalplus_gpl16250.h"
#include "machine/generic_spi_flash.h"
#include "machine/nandflash.h"

namespace {

class furby_connect_state : public gcm394_game_state
{
public:
	furby_connect_state(const machine_config &mconfig, device_type type, const char *tag) :
		gcm394_game_state(mconfig, type, tag),
		m_spi_flash(*this, "spiflash"),
		m_nand(*this, "nand"),
		m_sdram(0x800000),
		m_flash_cs(false)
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
	void update_flash_cs();
	void gpio_changed(unsigned port, u16 before, u16 after);
	void spi_out(u8 data);
	void spi_reset(u8 data);

	required_device<generic_spi_flash_device> m_spi_flash;
	required_device<toshiba_tc58bvg0s3_device> m_nand;
	std::vector<u16> m_sdram;
	bool m_flash_cs;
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

void furby_connect_state::update_flash_cs()
{
	const u16 pins_b = m_maincpu->gpio_pins(1);
	const u16 pins_e = m_maincpu->gpio_pins(4);
	const u16 dir_e = m_maincpu->gpio_dir(4);
	const bool cs_b4 = (pins_b & (1 << 4)) == 0; // boot ROM / SPI flash CS on IOB4
	const bool cs_e15 = ((pins_e & (1 << 15)) == 0) && ((dir_e & (1 << 15)) != 0); // firmware usage on IOE15
	const bool selected = cs_b4 || cs_e15;
	if (selected != m_flash_cs)
	{
		m_flash_cs = selected;
		m_spi_flash->cs_w(selected ? 0 : 1);
	}
}

void furby_connect_state::gpio_changed(unsigned port, u16 before, u16 after)
{
	update_flash_cs();
}

void furby_connect_state::spi_out(u8 data)
{
	if (!m_flash_cs)
	{
		m_maincpu->recieve_spi_fifo_data(0xff);
		return;
	}
	m_spi_flash->write(data);
	m_maincpu->recieve_spi_fifo_data(m_spi_flash->read());
}

void furby_connect_state::spi_reset(u8 data)
{
	m_spi_flash->set_ready();
}

void furby_connect_state::machine_start()
{
	gcm394_game_state::machine_start();
	m_spi_flash->set_rom_ptr(memregion("spi")->base());
	m_spi_flash->set_rom_size(memregion("spi")->bytes());
	m_flash_cs = false;
	update_flash_cs();
}

void furby_connect_state::machine_reset()
{
	gcm394_game_state::machine_reset();
	m_flash_cs = false;
	update_flash_cs();
}

u32 furby_connect_state::screen_update(screen_device &screen, bitmap_rgb32 &bitmap, const rectangle &cliprect)
{
	return m_maincpu->screen_update(screen, bitmap, cliprect);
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

	SCREEN(config, m_screen).set_lcd();
	m_screen->set_refresh_hz(60);
	m_screen->set_size(320, 262);
	m_screen->set_visarea(0, 320 - 1, 0, 240 - 1);
	m_screen->set_screen_update(FUNC(furby_connect_state::screen_update));
	m_screen->screen_vblank().set(m_maincpu, FUNC(generalplus_gpl16250va_device::vblank));

	SPEAKER(config, "speaker", 2).front();

	GENERIC_SPI_FLASH(config, m_spi_flash);
	m_spi_flash->set_jedec_manufacturer(0xc2);
	m_spi_flash->set_jedec_memtype(0x20);
	m_spi_flash->set_jedec_capacity(0x14);
	m_spi_flash->set_single_byte_status_read();

	TOSHIBA_TC58BVG0S3(config, m_nand);
}

static INPUT_PORTS_START( furby_connect )
	PORT_START("IN0")
	PORT_BIT( 0xffff, IP_ACTIVE_HIGH, IPT_UNUSED )
	PORT_START("IN1")
	PORT_BIT( 0xffff, IP_ACTIVE_HIGH, IPT_UNUSED )
	PORT_START("IN2")
	PORT_BIT( 0xffff, IP_ACTIVE_HIGH, IPT_UNUSED )
INPUT_PORTS_END

ROM_START( furby_connect )
	ROM_REGION( 0x100000, "spi", ROMREGION_ERASEFF )
	ROM_LOAD( "gamecode.bin", 0x000000, 0x0dfdee, CRC(5d549fa5) SHA1(4d5e9c102ee5eef5cf47371a50061e825a27860c) )

	ROM_REGION( 0x8400000, "nand", ROMREGION_ERASEFF )
	ROM_LOAD( "nand.bin", 0x000000, 0x8400000, CRC(a2363b06) SHA1(4a6143771d28894be46e3c1000b2b6194fe34733) )
ROM_END

} // anonymous namespace

CONS( 2016, furby_connect, 0, 0, furby_connect, furby_connect, furby_connect_state, empty_init, "Hasbro", "Furby Connect", MACHINE_NOT_WORKING | MACHINE_IMPERFECT_SOUND )
