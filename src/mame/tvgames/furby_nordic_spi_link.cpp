// license:BSD-3-Clause
/***************************************************************************

    Furby Connect nRF51822 SPI link

***************************************************************************/

#include "emu.h"
#include "furby_nordic_spi_link.h"

#include <algorithm>

DEFINE_DEVICE_TYPE(FURBY_NORDIC_SPI_LINK, furby_nordic_spi_link_device, "furby_nordic_spi_link", "Furby Connect nRF51822 SPI link")

furby_nordic_spi_link_device::furby_nordic_spi_link_device(const machine_config &mconfig, const char *tag, device_t *owner, u32 clock) :
	device_t(mconfig, FURBY_NORDIC_SPI_LINK, tag, owner, clock),
	m_ready_cb(*this)
{
}

void furby_nordic_spi_link_device::device_start()
{
	save_item(NAME(m_packet_data));
	save_item(NAME(m_packet_size));
	save_item(NAME(m_session));
	save_item(NAME(m_session_size));
	save_item(NAME(m_tx_head));
	save_item(NAME(m_tx_count));
	save_item(NAME(m_pos));
	save_item(NAME(m_selected));
	save_item(NAME(m_delivering));
	save_item(NAME(m_data_ready));
}

void furby_nordic_spi_link_device::device_reset()
{
	for (auto &packet : m_packet_data)
		packet.fill(0);
	m_packet_size.fill(0);
	m_session.fill(0);
	m_session_size = 0;
	m_tx_head = 0;
	m_tx_count = 0;
	m_pos = 0;
	m_selected = false;
	m_delivering = false;
	m_data_ready = false;
	m_ready_cb(0);
}

void furby_nordic_spi_link_device::set_data_ready(bool ready)
{
	if (ready == m_data_ready)
		return;

	m_data_ready = ready;
	m_ready_cb(ready ? 1 : 0);
}

void furby_nordic_spi_link_device::queue_record(u8 const *record, size_t size)
{
	if (!record || !size || (size + 1) > kMaxPacketSize || m_tx_count >= kMaxPackets)
		return;

	const unsigned tail = (m_tx_head + m_tx_count) % kMaxPackets;
	m_packet_data[tail][0] = u8(size + 1);
	std::copy_n(record, size, m_packet_data[tail].begin() + 1);
	m_packet_size[tail] = u8(size + 1);

	const bool was_ready = (m_tx_count != 0);
	++m_tx_count;
	if (!was_ready)
		set_data_ready(true);
}

void furby_nordic_spi_link_device::queue_records(std::vector<u8> const &records)
{
	queue_record(records.data(), records.size());
}

void furby_nordic_spi_link_device::queue_app_write(std::vector<u8> const &app_bytes, u8 sub)
{
	if (app_bytes.empty() || app_bytes.size() > 29)
		return;

	std::array<u8, 32> record{};
	record[0] = u8(app_bytes.size() + 3);
	record[1] = 0x00;
	record[2] = sub;
	std::copy(app_bytes.begin(), app_bytes.end(), record.begin() + 3);
	queue_record(record.data(), app_bytes.size() + 3);
}

void furby_nordic_spi_link_device::process_session()
{
	const unsigned length = m_session[0];
	if (!length || (m_session_size < length))
		return;

	if (length != 2)
		return;

	if (m_session[1] == 0x03)
	{
		std::array<u8, 8> record{
			0x08, 0x05,
			m_device_id[0], m_device_id[1], m_device_id[2],
			m_device_id[3], m_device_id[4], m_device_id[5]
		};
		queue_record(record.data(), record.size());
	}
	else if (m_session[1] == 0x17)
	{
		std::array<u8, 6> record{
			0x06, 0x07,
			u8(machine().rand()), u8(machine().rand()),
			u8(machine().rand()), u8(machine().rand())
		};
		queue_record(record.data(), record.size());
	}
}

void furby_nordic_spi_link_device::cs_w(int state)
{
	const bool selected = (state == 0);
	if (selected == m_selected)
		return;

	m_selected = selected;
	if (selected)
	{
		m_pos = 0;
		m_delivering = (m_tx_count != 0);
		m_session_size = 0;
	}
	else
	{
		if (m_delivering && (m_pos >= m_packet_size[m_tx_head]))
		{
			m_packet_size[m_tx_head] = 0;
			m_tx_head = (m_tx_head + 1) % kMaxPackets;
			--m_tx_count;
			if (!m_tx_count)
				set_data_ready(false);
		}
		m_delivering = false;
		process_session();
	}
}

u8 furby_nordic_spi_link_device::transfer(u8 mosi)
{
	if (!m_selected)
		return 0;

	if (m_session_size < kMaxSessionSize)
		m_session[m_session_size++] = mosi;

	const u32 pos = m_pos++;
	if (m_delivering)
	{
		const u8 size = m_packet_size[m_tx_head];
		return (pos < size) ? m_packet_data[m_tx_head][pos] : 0x00;
	}
	return pos ? 0x00 : m_idle_reply;
}
