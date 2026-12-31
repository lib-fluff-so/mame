// license:BSD-3-Clause
#ifndef MAME_TVGAMES_FURBY_NORDIC_SPI_LINK_H
#define MAME_TVGAMES_FURBY_NORDIC_SPI_LINK_H

#pragma once

#include <array>
#include <cstddef>
#include <vector>


class furby_nordic_spi_link_device : public device_t
{
public:
	furby_nordic_spi_link_device(const machine_config &mconfig, const char *tag, device_t *owner, u32 clock = 0);

	auto ready_cb() { return m_ready_cb.bind(); }

	// active-low SPI chip select and byte transfer
	void cs_w(int state);
	u8 transfer(u8 mosi);

	// drive the data-ready output again at its current level
	void resync_outputs() { m_ready_cb(m_data_ready ? 1 : 0); }

	void queue_records(std::vector<u8> const &records);
	void queue_app_write(std::vector<u8> const &app_bytes, u8 sub = 0);
	bool data_ready() const { return m_data_ready; }
	unsigned queued() const { return m_tx_count; }

protected:
	virtual void device_start() override ATTR_COLD;
	virtual void device_reset() override ATTR_COLD;

private:
	static constexpr unsigned kMaxPackets = 16;
	static constexpr unsigned kMaxPacketSize = 64;
	static constexpr unsigned kMaxSessionSize = 256;

	void queue_record(u8 const *record, size_t size);
	void process_session();
	void set_data_ready(bool ready);

	devcb_write_line m_ready_cb;

	std::array<std::array<u8, kMaxPacketSize>, kMaxPackets> m_packet_data{};
	std::array<u8, kMaxPackets> m_packet_size{};
	std::array<u8, kMaxSessionSize> m_session{};
	u16 m_session_size = 0;
	u8 m_tx_head = 0;
	u8 m_tx_count = 0;
	u32 m_pos = 0;
	bool m_selected = false;
	bool m_delivering = false;
	bool m_data_ready = false;

	// device configuration
	u8 m_idle_reply = 0x01;
	std::array<u8, 6> m_device_id{ 0xc0, 0xfb, 0x00, 0x00, 0x00, 0x01 };
};

DECLARE_DEVICE_TYPE(FURBY_NORDIC_SPI_LINK, furby_nordic_spi_link_device)

#endif // MAME_TVGAMES_FURBY_NORDIC_SPI_LINK_H
