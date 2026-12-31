// license:BSD-3-Clause
// copyright-holders:David Haywood

#include "emu.h"
#include "generalplus_gpl_dma.h"

#define LOG_GCM394_SYSDMA (1U << 1)

#define VERBOSE     (LOG_GCM394_SYSDMA)

#include "logmacro.h"

DEFINE_DEVICE_TYPE(GPL_DMA, gpl_dma_device, "gpl_dma", "Generalplus GPL162xx / GPL951xx System DMA")

gpl_dma_device::gpl_dma_device(const machine_config &mconfig, const char *tag, device_t *owner, uint32_t clock) :
	device_t(mconfig, GPL_DMA, tag, owner, clock),
	m_system_dma_memtype(0x3210),
	m_dma_status(0),
	m_ext_active(0),
	m_in_service(false),
	m_space_read_cb(*this, 0),
	m_space_write_cb(*this),
	m_dma_complete_cb(*this),
	m_dma_request_cb(*this, 0)
{
}

void gpl_dma_device::device_start()
{
	save_item(NAME(m_params));
	save_item(NAME(m_system_dma_memtype));
	save_item(NAME(m_dma_status));
	save_item(NAME(m_ext_active));
}

void gpl_dma_device::device_reset()
{
	for (int ch = 0; ch < 4; ch++)
	{
		for (int i = 0; i < 8; i++)
			m_params[ch][i] = 0;
		m_xfer[ch] = xfer_state();
	}
	m_system_dma_memtype = 0x3210;
	m_dma_status = 0;
	m_ext_active = 0;
	m_in_service = false;
}

u16 gpl_dma_device::read_dma_params(int channel, int offset)
{
	const u16 retdata = m_params[channel][offset];
	LOGMASKED(LOG_GCM394_SYSDMA, "%s:gpl_dma_device::read_dma_params (channel %01x) %01x returning %04x\n", machine().describe_context(), channel, offset, retdata);
	return retdata;
}

void gpl_dma_device::write_dma_params(int channel, int offset, u16 data)
{
	LOGMASKED(LOG_GCM394_SYSDMA, "%s:gpl_dma_device::write_dma_params (channel %01x) %01x %04x\n", machine().describe_context(), channel, offset, data);

	if (offset == 0) // P_DMA_Ctrl
	{
		if (data & 0x0200) // RS: reset channel
		{
			for (int i = 0; i < 8; i++)
				m_params[channel][i] = 0;
			m_ext_active &= ~(1u << channel);
			return;
		}
		m_params[channel][0] = u16((data & ~0x0202) | (m_params[channel][0] & 0x0002));
		if ((data & 1) && !(data & 4))
			run_channel(channel);
		if ((data & 1) && (data & 4))
		{
			start_channel(channel);
			m_ext_active |= 1u << channel;
			m_params[channel][0] |= 0x0002;
			m_dma_status |= u16(1u << (8 + channel));
			service();
		}
		return;
	}

	if (offset == 7) // P_DMA_MISC
	{
		m_params[channel][7] = data & 0x1fff;
		return;
	}

	m_params[channel][offset] = data;
}

u16 gpl_dma_device::system_dma_params_channel0_r(offs_t offset) { return read_dma_params(0, offset); }
void gpl_dma_device::system_dma_params_channel0_w(offs_t offset, u16 data) { write_dma_params(0, offset, data); }
u16 gpl_dma_device::system_dma_params_channel1_r(offs_t offset) { return read_dma_params(1, offset); }
void gpl_dma_device::system_dma_params_channel1_w(offs_t offset, u16 data) { write_dma_params(1, offset, data); }
u16 gpl_dma_device::system_dma_params_channel2_r(offs_t offset) { return read_dma_params(2, offset); }
void gpl_dma_device::system_dma_params_channel2_w(offs_t offset, u16 data) { write_dma_params(2, offset, data); }
u16 gpl_dma_device::system_dma_params_channel3_r(offs_t offset) { return read_dma_params(3, offset); }
void gpl_dma_device::system_dma_params_channel3_w(offs_t offset, u16 data) { write_dma_params(3, offset, data); }

u16 gpl_dma_device::system_dma_status_r()
{
	LOGMASKED(LOG_GCM394_SYSDMA, "%s:gpl_dma_device::system_dma_status_r (7abf)\n", machine().describe_context());
	return m_dma_status;
}

void gpl_dma_device::system_dma_status_w(u16 data)
{
	LOGMASKED(LOG_GCM394_SYSDMA, "%s:gpl_dma_device::system_dma_status_w %04x\n", machine().describe_context(), data);
	const u16 clr = data & 0x000f;
	m_dma_status &= ~(clr | (clr << 4));
}

void gpl_dma_device::start_channel(unsigned ch)
{
	xfer_state &x = m_xfer[ch];
	x = xfer_state();
	x.src = channel_addr(ch, 1, 4);
	x.tar = channel_addr(ch, 2, 5);
	x.count = (u32(m_params[ch][6] & 0x3ff) << 16) | m_params[ch][3];
}

void gpl_dma_device::transfer_unit(unsigned ch)
{
	xfer_state &x = m_xfer[ch];
	const u16 ctrl = m_params[ch][0];
	const unsigned td = (ctrl >> 10) & 3; // 00 mem->mem, 01 mem->IO, 10 IO->mem, 11 IO->IO
	const bool src_io = (td & 2) != 0, tar_io = (td & 1) != 0;
	auto phys = [](u32 a, bool io) { return io ? (0x7000u + (a & 0xfffu)) : a; };
	const int sstep = (ctrl & 0x0080) ? 0 : (ctrl & 0x0020) ? -1 : 1;
	const int tstep = (ctrl & 0x0040) ? 0 : (ctrl & 0x0010) ? -1 : 1;
	const bool sb = (ctrl & 0x1000) != 0, tb = (ctrl & 0x2000) != 0, writereq = (ctrl & 0x8000) != 0;
	auto adv = [](u32 a, int step) { return u32(s64(a) + step) & 0x3ffffffu; };
	auto read_word = [&]() {
		const u16 w = m_space_read_cb(phys(x.src, src_io));
		x.src = adv(x.src, sstep);
		return w;
	};
	auto read_byte = [&]() -> u8 {
		const u16 w = m_space_read_cb(phys(x.src, src_io));
		const u8 b = (sstep == 0 || x.src_half == 0) ? u8(w) : u8(w >> 8);
		if (sstep == 0 || ++x.src_half == 2)
		{
			x.src_half = 0;
			x.src = adv(x.src, sstep);
		}
		return b;
	};
	auto write_word = [&](u16 w) {
		m_space_write_cb(phys(x.tar, tar_io), w);
		x.tar = adv(x.tar, tstep);
	};
	auto write_byte = [&](u8 b) {
		m_space_write_cb(phys(x.tar, tar_io), b);
		if (++x.tar_half == 2 || tstep == 0)
		{
			x.tar_half = 0;
			x.tar = adv(x.tar, tstep);
		}
	};

	if (!sb && !tb)
	{
		write_word(read_word());
	}
	else if (sb && !tb)
	{
		const u8 b = read_byte();
		x.pack = x.pending ? u16(x.pack | (b << 8)) : b; // first byte -> low byte
		if (++x.pending == 2 || x.count == 1)
		{
			write_word(x.pack);
			x.pending = 0;
		}
	}
	else if (!sb && tb)
	{
		if (writereq) // TCount counts byte writes: one byte per step, low byte first
		{
			if (!x.have_word)
			{
				x.word = read_word();
				x.have_word = true;
				write_byte(u8(x.word));
			}
			else
			{
				x.have_word = false;
				write_byte(u8(x.word >> 8));
			}
		}
		else
		{
			const u16 w = read_word();
			write_byte(u8(w));
			write_byte(u8(w >> 8));
		}
	}
	else
	{
		write_byte(read_byte());
	}

	--x.count;
	set_channel_addr(ch, 1, 4, x.src);
	set_channel_addr(ch, 2, 5, x.tar);
	m_params[ch][3] = u16(x.count);
	m_params[ch][6] = u16((x.count >> 16) & 0x3ff);
}

void gpl_dma_device::finish_channel(unsigned ch)
{
	m_params[ch][0] &= ~0x0002;
	m_dma_status = u16((m_dma_status | (1u << ch)) & ~(1u << (8 + ch)));
	m_ext_active &= ~(1u << ch);
}

void gpl_dma_device::run_channel(unsigned ch)
{
	start_channel(ch);
	if (m_xfer[ch].count == 0)
		return;
	while (m_xfer[ch].count > 0)
		transfer_unit(ch);
	finish_channel(ch);
	m_dma_complete_cb(1);
}

void gpl_dma_device::service()
{
	if (!m_ext_active || m_in_service)
		return;
	m_in_service = true;
	bool progress = true;
	while (progress)
	{
		progress = false;
		for (unsigned ch = 0; ch < 4; ch++)
		{
			if (!(m_ext_active & (1u << ch)))
				continue;
			if (m_xfer[ch].count == 0)
			{
				finish_channel(ch);
				continue;
			}
			const unsigned source = (m_system_dma_memtype >> (4 * ch)) & 0xf;
			if (!m_dma_request_cb(source))
				continue;
			transfer_unit(ch);
			progress = true;
			if (m_xfer[ch].count == 0)
				finish_channel(ch);
		}
	}
	m_in_service = false;
}

u16 gpl_dma_device::system_dma_memtype_r()
{
	LOGMASKED(LOG_GCM394_SYSDMA, "%s:gpl_dma_device::system_dma_memtype_r\n", machine().describe_context());
	return m_system_dma_memtype;
}

void gpl_dma_device::system_dma_memtype_w(u16 data)
{
	m_system_dma_memtype = data;
	LOGMASKED(LOG_GCM394_SYSDMA, "%s:gpl_dma_device::system_dma_memtype_w %04x\n", machine().describe_context(), data);
	service();
}
