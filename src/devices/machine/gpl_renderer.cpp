// license:BSD-3-Clause
// copyright-holders:David Haywood, Ryan Holtz

// GPL162xx (and related) chips have a rendering engine that is similar in some ways to SPG2xx
// but different enough to keep as a separate implementation

#include "emu.h"
#include "gpl_renderer.h"

DEFINE_DEVICE_TYPE(GPL_RENDERER, gpl_renderer_device, "gpl_renderer", "GeneralPlus video rendering")

gpl_renderer_device::gpl_renderer_device(const machine_config &mconfig, device_type type, const char *tag, device_t *owner, uint32_t clock) :
	device_t(mconfig, type, tag, owner, clock),
	m_space_read_cb(*this, 0),
	m_cpuspace(*this, finder_base::DUMMY_TAG, -1),
	m_cs_space(*this, finder_base::DUMMY_TAG, -1),
	m_csbase(0),
	m_has_transformation_modes(false),
	m_has_3d_sprites(false)
{
}

gpl_renderer_device::gpl_renderer_device(const machine_config &mconfig, const char *tag, device_t *owner, uint32_t clock) :
	gpl_renderer_device(mconfig, GPL_RENDERER, tag, owner, clock)
{
}

void gpl_renderer_device::device_start()
{
	m_rgb555_to_rgb888 = std::make_unique<uint32_t []>(0x8000);
	m_rgb555_to_rgb888_current = std::make_unique<uint32_t []>(0x8000);

	for (uint8_t i = 0; i < 32; i++)
	{
		m_rgb5_to_rgb8[i] = (i << 3) | (i >> 2);
	}
	for (uint16_t i = 0; i < 0x8000; i++)
	{
		m_rgb555_to_rgb888[i] = (m_rgb5_to_rgb8[(i >> 10) & 0x1f] << 16) |
								(m_rgb5_to_rgb8[(i >>  5) & 0x1f] <<  8) |
								(m_rgb5_to_rgb8[(i >>  0) & 0x1f] <<  0);

		m_rgb555_to_rgb888_current[i] = 0x0000;
	}

	save_item(NAME(m_video_regs_1c));
	save_item(NAME(m_video_regs_1d));
	save_item(NAME(m_video_regs_1e));

	save_item(NAME(m_video_regs_2a));

	save_item(NAME(m_video_regs_28));
	save_item(NAME(m_video_regs_29));

	save_item(NAME(m_video_regs_30));
	save_item(NAME(m_video_regs_3c));

	save_item(NAME(m_video_regs_42));

	save_item(NAME(m_ycmp_table));

	save_pointer(NAME(m_rgb555_to_rgb888_current), 0x8000);
	save_item(NAME(m_brightness_or_saturation_dirty));

	// new GPL features
	save_item(NAME(m_video_regs_7f));
}

void gpl_renderer_device::device_reset()
{
	m_video_regs_1c = 0x0000;
	m_video_regs_1d = 0x0000;
	m_video_regs_1e = 0x0000;

	m_video_regs_2a = 0x0000;

	m_video_regs_28 = 0x0400;
	m_video_regs_29 = 0x0000;

	m_video_regs_30 = 0x0000;
	m_video_regs_3c = 0x0020;

	m_video_regs_42 = 0x0001;

	for (int i = 0; i < 480; i++)
	{
		m_ycmp_table[i] = 0xffffffff;
	}

	m_brightness_or_saturation_dirty = true;

	// new GPL features
	m_video_regs_7f = 0x0000;
}


// this builds up a line table for the vcmp effect, this is not correct when step is used
// untested on GPL renderer, rarely used even on SPG
void gpl_renderer_device::update_vcmp_table()
{
	int currentline = 0;

	int step = m_video_regs_1e & 0xff;
	if (step & 0x80)
		step = step - 0x100;

	int current_inc_value = (m_video_regs_1c<<4);

	int counter = 0;

	for (int i = 0; i < 480; i++)
	{
		if (i < m_video_regs_1d)
		{
			m_ycmp_table[i] = 0xffffffff;
		}
		else
		{
			if ((currentline >= 0) && (currentline < 256))
			{
				m_ycmp_table[i] = currentline;
			}

			counter += current_inc_value;

			while (counter >= (0x20<<4))
			{
				currentline++;
				current_inc_value += step;

				counter -= (0x20<<4);
			}
		}
	}
}

// Perform a lerp between a and b
inline uint8_t gpl_renderer_device::mix_channel(uint8_t bottom, uint8_t top, uint8_t alpha)
{
	return ((0x20 - alpha) * bottom + alpha * top) >> 5;
}

template<bool Blend, bool FlipX>
void gpl_renderer_device::draw_tilestrip(bool read_from_csspace, uint32_t screenwidth, uint32_t drawwidthmask, const rectangle &cliprect, uint32_t tile_h, uint32_t tile_w, uint32_t tilegfxdata_addr, uint32_t tile, uint32_t tile_scanline, int drawx, bool flip_y, uint32_t palette_offset, const uint32_t nc_bpp, const uint32_t bits_per_row, const uint32_t words_per_tile, address_space &spc, uint16_t *paletteram, uint8_t blendlevel)
{
	const uint32_t yflipmask = flip_y ? tile_h - 1 : 0;
	uint32_t m = tilegfxdata_addr + words_per_tile * tile + bits_per_row * (tile_scanline ^ yflipmask);
	uint32_t bits = 0;
	uint32_t nbits = 0;

	for (int32_t x = FlipX ? (tile_w - 1) : 0; FlipX ? x >= 0 : x < tile_w; FlipX ? x-- : x++)
	{
		int realdrawpos = (drawx + x) & drawwidthmask;

		bits <<= nc_bpp;

		if (nbits < nc_bpp)
		{
			if (!read_from_csspace)
			{
				uint16_t b = spc.read_word(m++ & 0x3fffff);
				b = (b << 8) | (b >> 8);
				bits |= b << (nc_bpp - nbits);
				nbits += 16;
			}
			else
			{
				uint16_t b;
				const int addr = m & 0x7ffffff;
				if (addr < m_csbase)
				{
					b = m_cpuspace->read_word(addr);
				}
				else
				{
					b = m_cs_space->read_word(addr - m_csbase);
				}
				m++;
				b = (b << 8) | (b >> 8);
				bits |= b << (nc_bpp - nbits);
				nbits += 16;
			}
		}
		nbits -= nc_bpp;

		uint32_t pal = palette_offset + (bits >> 16);
		bits &= 0xffff;


		if (realdrawpos >= 0 && realdrawpos < screenwidth)
		{
			uint16_t rgb = paletteram[pal];

			if (!(rgb & 0x8000))
			{
				if (Blend && !(m_linebuf[realdrawpos] & 0x8000))
				{

					m_linebuf[realdrawpos] = (mix_channel((uint8_t)(m_linebuf[realdrawpos] >> 10) & 0x1f,  (rgb >> 10) & 0x1f, blendlevel) << 10) |
											 (mix_channel((uint8_t)(m_linebuf[realdrawpos] >> 5)  & 0x1f,  (rgb >> 5)  & 0x1f, blendlevel) << 5) |
											 (mix_channel((uint8_t)(m_linebuf[realdrawpos] >> 0)  & 0x1f,  (rgb >> 0)  & 0x1f, blendlevel) << 0);
				}
				else
				{
					m_linebuf[realdrawpos]  = rgb;
				}
			}
		}
	}
}

void gpl_renderer_device::draw_tilestrip(bool read_from_csspace, uint32_t screenwidth, uint32_t drawwidthmask, bool blend, bool flip_x, const rectangle &cliprect, uint32_t tile_h, uint32_t tile_w, uint32_t tilegfxdata_addr, uint32_t tile, uint32_t tile_scanline, int drawx, bool flip_y, uint32_t palette_offset, const uint32_t nc_bpp, const uint32_t bits_per_row, const uint32_t words_per_tile, address_space &spc, uint16_t *paletteram, uint8_t blendlevel)
{
	if (blend)
	{
		if (flip_x)
		{
			draw_tilestrip<true, true>(read_from_csspace, screenwidth, drawwidthmask, cliprect, tile_h, tile_w, tilegfxdata_addr, tile, tile_scanline, drawx, flip_y, palette_offset, nc_bpp, bits_per_row, words_per_tile, spc, paletteram, blendlevel);
		}
		else
		{
			draw_tilestrip<true, false>(read_from_csspace, screenwidth, drawwidthmask, cliprect, tile_h, tile_w, tilegfxdata_addr, tile, tile_scanline, drawx, flip_y, palette_offset, nc_bpp, bits_per_row, words_per_tile, spc, paletteram, blendlevel);
		}
	}
	else
	{
		if (flip_x)
		{
			draw_tilestrip<false, true>(read_from_csspace, screenwidth, drawwidthmask, cliprect, tile_h, tile_w, tilegfxdata_addr, tile, tile_scanline, drawx, flip_y, palette_offset, nc_bpp, bits_per_row, words_per_tile, spc, paletteram, blendlevel);
		}
		else
		{
			draw_tilestrip<false, false>(read_from_csspace, screenwidth, drawwidthmask, cliprect, tile_h, tile_w, tilegfxdata_addr, tile, tile_scanline, drawx, flip_y, palette_offset, nc_bpp, bits_per_row, words_per_tile, spc, paletteram, blendlevel);
		}
	}
}


void gpl_renderer_device::draw_linemap(bool read_from_csspace, const rectangle &cliprect, uint32_t scanline, int priority, uint32_t tilegfxdata_addr, uint16_t *scrollregs, uint16_t *tilemapregs, address_space &spc, uint16_t *paletteram)
{
	// TODO, correct for segapet1 etc. but points at the wrong data for jak_s500
	// (is the data on jak_s500 in the correct place?)

	if ((scanline < cliprect.min_y) || (scanline >= cliprect.max_y))
		return;

	uint32_t tilemap = tilemapregs[2];
	uint32_t palette_map = tilemapregs[3];

	//uint32_t xscroll = scrollregs[0];
	uint32_t yscroll = scrollregs[1];

	int realline = (scanline + yscroll) & 0xff;


	uint32_t tile = spc.read_word(tilemap + realline);
	uint16_t palette = 0;

	palette = spc.read_word(palette_map + realline / 2);
	if (scanline & 1)
		palette >>= 8;
	else
		palette &= 0x00ff;

	int sourcebase = tile | (palette << 16);
	sourcebase += tilegfxdata_addr;

	uint32_t ctrl = tilemapregs[1];

	if (ctrl & 0x80) // HiColor mode (rad_digi)
	{
		for (int i = 0; i < 320; i++)
		{
			const uint16_t data = spc.read_word(sourcebase + i);

			if (!(data & 0x8000))
			{
				m_linebuf[i] = data & 0x7fff;
			}
		}
	}
	else
	{
		const uint32_t attr = tilemapregs[0];
		const uint8_t bpp = attr & 0x0003;
		const uint32_t nc_bpp = ((bpp)+1) << 1;
		uint32_t palette_offset = (attr & 0x0f00) >> 4;
		palette_offset >>= nc_bpp;
		palette_offset <<= nc_bpp;

		uint32_t bits = 0;
		uint32_t nbits = 0;

		for (int i = cliprect.min_x; i <= cliprect.max_x; i++)
		{
			bits <<= nc_bpp;
			if (nbits < nc_bpp)
			{
				uint16_t b;

				if (!read_from_csspace)
				{
					b = spc.read_word(sourcebase++ & 0x3fffff);
				}
				else
				{
					const int addr = sourcebase & 0x7ffffff;
					if (sourcebase < m_csbase)
					{
						b = m_cpuspace->read_word(addr & 0x3fffff);
					}
					else
					{
						b = m_cs_space->read_word(addr - m_csbase);
					}
				}
				b = (b << 8) | (b >> 8);
				bits |= b << (nc_bpp - nbits);
				nbits += 16;

			}
			nbits -= nc_bpp;

			uint32_t pal = palette_offset + (bits >> 16);
			bits &= 0xffff;

			uint16_t rgb = paletteram[pal];

			if (!(rgb & 0x8000))
			{
				m_linebuf[i] = rgb;
			}
		}
	}
}


void gpl_renderer_device::draw_sprite(bool read_from_csspace, int extended_sprites_mode, uint32_t palbank, bool highres, const rectangle &cliprect, uint32_t scanline, int priority, uint32_t spritegfxdata_addr, uint32_t base_addr, address_space &spc, uint16_t *paletteram, uint16_t *spriteram)
{
	uint32_t tilegfxdata_addr = spritegfxdata_addr;
	uint32_t tile = spriteram[base_addr + 0];
	uint32_t const raw_tile = tile;
	int16_t x = spriteram[base_addr + 1];
	int16_t y = spriteram[base_addr + 2];
	uint16_t attr = spriteram[base_addr + 3];

	if (!tile)
	{
		return;
	}

	if (((attr & 0x3000) >> 12) != priority)
	{
		return;
	}

	uint32_t screenwidth;
	uint32_t screenheight;
	uint32_t xmask;
	uint32_t ymask;

	screenwidth = 320;
	screenheight = 256;
	xmask = 0x1ff;
	ymask = 0x1ff;

	// TODO: higher mask values might apply all the time on GPL
	if (highres)
	{
		screenwidth = 640;
		screenheight = 512;
		xmask = 0x3ff;
		ymask = 0x3ff;
	}

	const uint32_t tile_h = 8 << ((attr & 0x00c0) >> 6);
	const uint32_t tile_w = 8 << ((attr & 0x0030) >> 4);

	// TODO: only applies in QVGA mode, not VGA mode
	if (!(m_video_regs_42 & 0x0002))
	{
		x = ((screenwidth/2) + x) - tile_w / 2;
		y = ((screenheight/2) - y) - (tile_h / 2);
	}

	x &= xmask;
	y &= ymask;

	int firstline = y;
	int lastline = y + (tile_h - 1);
	lastline &= ymask;

	const bool blend = (attr & 0x4000) ? true : false;
	bool flip_x = (attr & 0x0004) ? true : false;
	bool flip_y = (attr & 0x0008) ? true : false;
	const uint8_t bpp = attr & 0x0003;
	const uint32_t nc_bpp = ((bpp)+1) << 1;
	const uint32_t bits_per_row = nc_bpp * tile_w / 16;

	// Max blend level (3) should result in 100% opacity on the sprite, per docs
	// Min blend level (0) should result in 25% opacity on the sprite, per docs
	static const uint8_t s_blend_levels[4] = { 0x08, 0x10, 0x18, 0x20 };
	uint8_t blendlevel = s_blend_levels[m_video_regs_2a & 3];

	uint32_t words_per_tile = bits_per_row * tile_h;

	// 7400 format on GPL162xx is
	//
	// 7400 - NNNN NNNN NNNN NNNN (N = sprite tile number/address)
	// 7401 - AAAA AAXX XXXX XXXX (A = Angle or Y1[5:0], X = Xpos/X0[9:0])
	// 7402 - ZZZZ ZZYY YYYY YYYY (Z = Zoom, or Y2[5:0], Y = Ypos/Y0[9:0])
	// 7403 - pbDD PPPP VVHH FFCC (p = Palette Bank, b = blend, D = depth, P = palette, V = vertical size, H = horizontal size, F = flip, C = colour)
	uint16_t attr1word = 0;
	if (m_video_regs_7f & 0x0200) // 'virtual 3D' sprite mode (GPAC800 / GPL16250 only) has 4 extra entries per sprite
	{
		// 2nd sprite bank is...
		//
		// 7400 - MMBB BBBB NNNN NNNN - M = Mosaic, B = blend level, N = sprite/tile number/adddress)    Attribute 1 of sprite 0
		// 7401 - YYYY YYXX XXXX XXXX - Y = Y3[5:0]             X = X1[9:0]                              X1 of sprite 0
		// 7402 - YYyy yyXX XXXX XXXX - Y = Y3[7:6] y = Y1[9:6] X = X2[9:0]                              X2 of sprite 0
		// 7403 - YYyy yyXX XXXX XXXX - Y = Y3[9:8] y = Y2[9:6] X = X3[9:0]                              X3 of sprite 0
		// 7404 - Attribute 1 of sprite 1
		// ....
		//
		// Normally Zoom/Rotate functions are disabled in this mode, as the attributes are use for co-ordinate data
		// but setting Flip to 0x3 causes them to be used (ignoring flip) instead of the extra co-ordinates
		flip_x = false;
		flip_y = false;

		attr1word = spriteram[(base_addr)+0x400];
		tile |= (spriteram[(base_addr)+0x400] & 0x00ff) << 16;
		blendlevel = ((spriteram[(base_addr)+0x400] & 0x3f00) >> 8);
	}
	else // regular extended mode, just 1 extra entry per sprite
	{
		// 2nd sprite bank is...
		// 7400 - MMBB BBBB NNNN NNNN - M = Mosaic, B = blend level, N = sprite/tile number/adddress)    Attribute 1 of sprite 0
		// ....

		// before or after the 0 tile check?
		attr1word = spriteram[(base_addr / 4) + 0x400];
		tile |= (spriteram[(base_addr / 4) + 0x400] & 0x00ff) << 16;
		blendlevel = ((spriteram[(base_addr / 4) + 0x400] & 0x3f00) >> 8);
	}

	blendlevel >>= 1; // hack, drawing code expects 5 bits, not 6

	// good for gormiti, smartfp, wrlshunt, paccon, jak_totm, jak_s500, jak_gtg
	if (m_video_regs_42 & 0x0010) // direct addressing mode
	{
		// paccon and smartfp use this mode
		words_per_tile = 8;
	}
	else
	{
		// extended address bits only used in direct mode, jak_prr and other GPAC500 games rely on this
		tile &= 0xffff;
	}

	uint32_t palette_offset = (attr & 0x0f00) >> 4;

	// TODO: tkmag220 / myac220 don't set this bit and expect all sprite palettes to be from the same bank as background palettes
	// beijuehh (extended_sprites_mode == 2) appears to disagree with that logic, it has this set, but expects palettes and sprites
	// from the first bank but also needs the attr & 0x8000 check below for the 'pause' graphics so isn't ignoring the 'extended'
	// capabilities entirely.
	if ((palbank & 1) && (extended_sprites_mode != 2))
		palette_offset |= 0x100;

	// many other gpl16250 sets have this bit set when they want the upper 256 colours on a per-sprite basis, seems like an extended feature
	if (attr & 0x8000)
		palette_offset |= 0x200;

	// the Circuit Racing game in PDC100 needs this or some graphics have bad colours at the edges when turning as it leaves stray lower bits set
	palette_offset >>= nc_bpp;
	palette_offset <<= nc_bpp;

	// GPL1625xVA/VB sprite transforms: 'virtual 3D' quads (mode 0x0200 of
	// 0x707f), rotate (0x0040 of 0x7042, 64 steps of 5.625 degrees clockwise) and
	// zoom (0x0080, 6 bit level), plus mosaic (0x0020 with the shift in the second
	// sprite bank word)
	if (m_has_transformation_modes)
	{
		const bool sp25d_mode = m_has_3d_sprites && (m_video_regs_7f & 0x0200) && ((attr & 0x000c) != 0x000c);
		const bool ext_layout = (m_video_regs_42 & 0x0010) == 0x0010;
		const bool rot_enabled = (m_video_regs_42 & 0x0040) != 0;
		const bool zoom_enabled = (m_video_regs_42 & 0x0080) != 0;
		const bool mosaic_enabled = (m_video_regs_42 & 0x0020) != 0;
		const uint8_t rot_level = (spriteram[base_addr + 1] >> 10) & 0x3f;
		const uint8_t zoom_level = (spriteram[base_addr + 2] >> 10) & 0x3f;

		auto decode_zoom = [](uint8_t z) -> double
		{
			if (z == 0)
				return 1.0;
			if (z < 32)
				return double(z) / 32.0;
			return double(int(z) - 28) / 4.0;
		};
		const double zoom_scale = zoom_enabled ? decode_zoom(zoom_level) : 1.0;
		const int mosaic_shift = mosaic_enabled ? ((attr1word >> 14) & 3) : 0;
		const bool need_affine = sp25d_mode || (rot_enabled && rot_level != 0) || (zoom_enabled && zoom_scale != 1.0) || (mosaic_shift != 0);

		if (need_affine)
		{
			uint32_t affine_tile = raw_tile;
			if (sp25d_mode)
				affine_tile |= uint32_t(attr1word & 0x00ff) << 16;
			else if (ext_layout)
				affine_tile |= uint32_t(attr1word & 0x01ff) << 16;

			const uint32_t affine_words_per_tile = ext_layout ? 8 : bits_per_row * tile_h;
			const bool blend = (attr & 0x4000) != 0;
			const bool sp25d_enabled = (m_video_regs_7f & 0x0200) != 0;
			const bool affine_flip_x = !sp25d_enabled && (attr & 0x0004) != 0;
			const bool affine_flip_y = !sp25d_enabled && (attr & 0x0008) != 0;

			uint8_t affine_blendlevel = s_blend_levels[m_video_regs_2a & 3];
			if (ext_layout)
				affine_blendlevel = (attr1word & 0x3e00) >> 9;

			const uint32_t tw = tile_w;
			const uint32_t th = tile_h;
			const uint32_t masked_tilegfx = tilegfxdata_addr & 0x7ffffff;

			auto read_gfx_word = [&](uint32_t addr) -> uint16_t
			{
				uint16_t b;
				if (!read_from_csspace)
					b = spc.read_word(addr & 0x3fffff);
				else
				{
					const uint32_t a = addr & 0x7ffffff;
					if (a < m_csbase)
						b = m_cpuspace->read_word(a);
					else
						b = m_cs_space->read_word(a - m_csbase);
				}
				return (b << 8) | (b >> 8);
			};

			auto plot_sprite_pixel = [&](int dest_x, uint32_t src_x, uint32_t src_y)
			{
				if (dest_x < cliprect.min_x || dest_x > cliprect.max_x)
					return;
				if (src_x >= tw || src_y >= th)
					return;
				const uint32_t local_x = affine_flip_x ? ((tw - 1) - src_x) : src_x;
				const uint32_t local_y = affine_flip_y ? ((th - 1) - src_y) : src_y;
				const uint32_t row_base = masked_tilegfx + affine_words_per_tile * affine_tile + bits_per_row * local_y;
				const uint32_t bitpos = local_x * nc_bpp;
				const uint32_t word_index = bitpos >> 4;
				const uint32_t bit_in_word = bitpos & 0x0f;
				uint32_t bits = uint32_t(read_gfx_word(row_base + word_index)) << 16;
				if ((bit_in_word + nc_bpp) > 16)
					bits |= read_gfx_word(row_base + word_index + 1);
				const uint32_t shift = 32 - bit_in_word - nc_bpp;
				const uint32_t pixel = (bits >> shift) & ((1 << nc_bpp) - 1);
				const uint16_t rgb = paletteram[palette_offset + pixel];
				if (!(rgb & 0x8000))
				{
					if (blend && !(m_linebuf[dest_x] & 0x8000))
					{
						m_linebuf[dest_x] = (mix_channel((uint8_t)(m_linebuf[dest_x] >> 10) & 0x1f, (rgb >> 10) & 0x1f, affine_blendlevel) << 10) |
											(mix_channel((uint8_t)(m_linebuf[dest_x] >> 5) & 0x1f, (rgb >> 5) & 0x1f, affine_blendlevel) << 5) |
											(mix_channel((uint8_t)(m_linebuf[dest_x] >> 0) & 0x1f, (rgb >> 0) & 0x1f, affine_blendlevel) << 0);
					}
					else
					{
						m_linebuf[dest_x] = rgb;
					}
				}
			};

			auto sx10 = [](int v) -> int
			{
				v &= 0x3ff;
				if (v & 0x200)
					v -= 0x400;
				return v;
			};

			if (sp25d_mode)
			{
				const uint16_t b0w1 = spriteram[base_addr + 1];
				const uint16_t b0w2 = spriteram[base_addr + 2];
				const uint16_t b1w1 = spriteram[0x400 + base_addr + 1];
				const uint16_t b1w2 = spriteram[0x400 + base_addr + 2];
				const uint16_t b1w3 = spriteram[0x400 + base_addr + 3];

				int vx[4], vy[4];
				vx[0] = sx10(b0w1);
				vx[1] = sx10(b1w1);
				vx[2] = sx10(b1w2);
				vx[3] = sx10(b1w3);
				vy[0] = sx10(b0w2);
				vy[1] = sx10(int((b0w1 >> 10) & 0x3f) | (int((b1w2 >> 10) & 0x0f) << 6));
				vy[2] = sx10(int((b0w2 >> 10) & 0x3f) | (int((b1w3 >> 10) & 0x0f) << 6));
				int y3 = int((b1w1 >> 10) & 0x3f) | (int((b1w2 >> 14) & 0x03) << 6) | (int((b1w3 >> 14) & 0x03) << 8);
				vy[3] = sx10(y3);

				double px2[4], py2[4];
				for (int i = 0; i < 4; i++)
				{
					if (!(m_video_regs_42 & 0x0002))
					{
						px2[i] = double(highres ? 320 : 160) + double(vx[i]);
						py2[i] = double(highres ? 255 : 127) - double(vy[i]);
					}
					else
					{
						px2[i] = double(vx[i]);
						py2[i] = double(vy[i]);
					}
				}

				auto raster_tri = [&](int ia, int ib, int ic, double txa, double tya, double txb, double tyb, double txc, double tyc, int shared_edge)
				{
					const double x0 = px2[ia], y0 = py2[ia];
					const double x1 = px2[ib], y1 = py2[ib];
					const double x2 = px2[ic], y2 = py2[ic];
					const double den = (y1 - y2) * (x0 - x2) + (x2 - x1) * (y0 - y2);
					if (fabs(den) < 1e-9)
						return;
					const double minx_d = floor(fmin(x0, fmin(x1, x2))) - 1.0;
					const double maxx_d = ceil(fmax(x0, fmax(x1, x2))) + 1.0;
					const double miny_d = floor(fmin(y0, fmin(y1, y2))) - 1.0;
					const double maxy_d = ceil(fmax(y0, fmax(y1, y2))) + 1.0;
					if (double(scanline) + 0.5 < miny_d || double(scanline) + 0.5 > maxy_d)
						return;
					const int minx = int(fmax(double(cliprect.min_x), minx_d));
					const int maxx = int(fmin(double(cliprect.max_x), maxx_d));
					const double absden = fabs(den);
					// conservative 0.5px edge expansion (non-shared edges only) so
					// adjacent transformed quads do not leave 1px gaps between them
					const double tol0 = 0.5 * hypot(x1 - x2, y1 - y2) / absden;
					const double tol1 = 0.5 * hypot(x2 - x0, y2 - y0) / absden;
					const double tol2 = 0.5 * hypot(x0 - x1, y0 - y1) / absden;
					const double py = double(scanline) + 0.5;
					for (int xx = minx; xx <= maxx; xx++)
					{
						const double px = double(xx) + 0.5;
						const double b0 = ((y1 - y2) * (px - x2) + (x2 - x1) * (py - y2)) / den;
						const double b1 = ((y2 - y0) * (px - x2) + (x0 - x2) * (py - y2)) / den;
						const double b2 = 1.0 - b0 - b1;
						const double lim0 = -tol0;
						const double lim1 = (shared_edge == 2) ? 0.0 : -tol1;
						const double lim2 = (shared_edge == 3) ? 1e-6 : -tol2;
						if (b0 >= lim0 && b1 >= lim1 && b2 >= lim2)
						{
							const double tx = b0 * txa + b1 * txb + b2 * txc;
							const double ty = b0 * tya + b1 * tyb + b2 * tyc;
							int ix = int(floor(tx));
							int iy = int(floor(ty));
							if (ix < 0) ix = 0; else if (ix >= int(tw)) ix = int(tw) - 1;
							if (iy < 0) iy = 0; else if (iy >= int(th)) iy = int(th) - 1;
							plot_sprite_pixel(xx, uint32_t(ix), uint32_t(iy));
						}
					}
				};

				raster_tri(0, 1, 2, 0.0, 0.0, double(tw), 0.0, double(tw), double(th), 2); // b1 is the shared diagonal
				raster_tri(0, 2, 3, 0.0, 0.0, double(tw), double(th), 0.0, double(th), 3); // b2 is the shared diagonal
				return;
			}

			int16_t rx = int16_t(spriteram[base_addr + 1] & 0x03ff);
			int16_t ry = int16_t(spriteram[base_addr + 2] & 0x03ff);
			if (!(m_video_regs_42 & 0x0002))
			{
				rx = ((screenwidth / 2) + rx) - tw / 2;
				ry = ((screenheight / 2) - ry) - th / 2;
			}
			const int xleft = rx & xmask;
			const int yleft = ry & xmask;
			const double cx0 = double(xleft) + double(tw) / 2.0;
			const double cy0 = double(yleft) + double(th) / 2.0;

			double angle = 0.0;
			if (rot_enabled)
				angle = double(rot_level) * (2.0 * 3.14159265358979323846 / 64.0);
			const double ca = cos(angle);
			const double sa = sin(angle);
			const double inv_scale = 1.0 / zoom_scale;
			const double xext = zoom_scale * (fabs(ca) * double(tw) / 2.0 + fabs(sa) * double(th) / 2.0) + 8.0;
			const double yext = zoom_scale * (fabs(sa) * double(tw) / 2.0 + fabs(ca) * double(th) / 2.0) + 8.0;
			const int msize = mosaic_shift ? (1 << mosaic_shift) : 1;
			const int pxperiod = xmask + 1;
			const int pyperiod = xmask + 1;

			for (int yshift = -1; yshift <= 1; yshift++)
			{
				const double cy = cy0 + double(yshift * pyperiod);
				if (double(scanline) < cy - yext || double(scanline) > cy + yext)
					continue;
				for (int xshift = -1; xshift <= 1; xshift++)
				{
					const double cx = cx0 + double(xshift * pxperiod);
					if (double(cliprect.max_x) < cx - xext || double(cliprect.min_x) > cx + xext)
						continue;
					const int minx = int(fmax(double(cliprect.min_x), floor(cx - xext)));
					const int maxx = int(fmin(double(cliprect.max_x), ceil(cx + xext)));
					for (int xx = minx; xx <= maxx; xx++)
					{
						const double py = mosaic_shift ? (double(scanline & ~(msize - 1)) + 0.5) : (double(scanline) + 0.5);
						const double px = mosaic_shift ? (double(xx & ~(msize - 1)) + 0.5) : (double(xx) + 0.5);
						const double dx = px - cx;
						const double dy = py - cy;
						const double tx = double(tw) / 2.0 + (ca * dx + sa * dy) * inv_scale;
						const double ty = double(th) / 2.0 + (-sa * dx + ca * dy) * inv_scale;
						const int ix = int(floor(tx));
						const int iy = int(floor(ty));
						if (ix >= 0 && ix < int(tw) && iy >= 0 && iy < int(th))
							plot_sprite_pixel(xx, uint32_t(ix), uint32_t(iy));
					}
				}
			}
			return;
		}
	}

	if (firstline < lastline)
	{
		int scanx = scanline - firstline;

		if ((scanx >= 0) && (scanline <= lastline))
		{
			draw_tilestrip(read_from_csspace, screenwidth, xmask, blend, flip_x, cliprect, tile_h, tile_w, tilegfxdata_addr, tile, scanx, x, flip_y, palette_offset, nc_bpp, bits_per_row, words_per_tile, spc, paletteram, blendlevel);
		}
	}
	else
	{
		// clipped from top
		int tempfirstline = firstline - (screenheight<<1);
		int templastline = lastline;
		int scanx = scanline - tempfirstline;

		if ((scanx >= 0) && (scanline <= templastline))
		{
			draw_tilestrip(read_from_csspace, screenwidth, xmask, blend, flip_x, cliprect, tile_h, tile_w, tilegfxdata_addr, tile, scanx, x, flip_y, palette_offset, nc_bpp, bits_per_row, words_per_tile, spc, paletteram, blendlevel);
		}
		// clipped against the bottom
		tempfirstline = firstline;
		templastline = lastline + (screenheight<<1);
		scanx = scanline - tempfirstline;

		if ((scanx >= 0) && (scanline <= templastline))
		{
			draw_tilestrip(read_from_csspace, screenwidth, xmask, blend, flip_x, cliprect, tile_h, tile_w, tilegfxdata_addr, tile, scanx, x, flip_y, palette_offset, nc_bpp, bits_per_row, words_per_tile, spc, paletteram, blendlevel);
		}
	}
}

void gpl_renderer_device::draw_sprites(bool read_from_csspace, int extended_sprites_mode, uint32_t palbank, bool highres, const rectangle &cliprect, uint32_t scanline, int priority, uint32_t spritegfxdata_addr, address_space &spc, uint16_t *paletteram, uint16_t *spriteram)
{
	if (!(m_video_regs_42 & 0x0001))
		return;

	// sprite count / limit appears to be a GPL only feature
	int sprlimit = (m_video_regs_42 & 0xff00) >> 8;
	if (sprlimit == 0)
		sprlimit = 0x100;

	for (uint32_t n = 0; n < sprlimit; n++)
	{
		draw_sprite(read_from_csspace, extended_sprites_mode, palbank, highres, cliprect, scanline, priority, spritegfxdata_addr, 4 * n, spc, paletteram, spriteram);
	}
}

void gpl_renderer_device::new_line(const rectangle &cliprect)
{
	update_palette_lookup();

	for (int x = cliprect.min_x; x <= cliprect.max_x; x++)
	{
		m_linebuf[x] = 0x0000; // non-transparent (paccon blends against the back colour at least)
	}
}

void gpl_renderer_device::draw_page(bool read_from_csspace, uint32_t palbank, const rectangle &cliprect, uint32_t scanline, int priority, uint16_t tilegfxdata_addr_msb, uint16_t tilegfxdata_addr, uint16_t *scrollregs, uint16_t *tilemapregs, address_space &spc, uint16_t *paletteram, uint16_t *scrollram, uint32_t which, uint16_t *compram, uint16_t *bank1ram)
{
	const uint32_t attr = tilemapregs[0];
	const uint32_t ctrl = tilemapregs[1];

	if (!(ctrl & 0x0008))
	{
		return;
	}

	if (((attr & 0x3000) >> 12) != priority)
	{
		return;
	}

	// graphic data segments/bases
	uint32_t tilegfxdata_addr_full;

	if (m_video_regs_7f & 0x0040) // FREE == 1
	{
		tilegfxdata_addr_full = ((tilegfxdata_addr_msb & 0x07ff) << 16) | tilegfxdata_addr;
	}
	else // FREE == 0 (default / legacy)
	{
		tilegfxdata_addr_full = tilegfxdata_addr * 0x40;
	}

	// GPL162xx text effects: HCMP/VCMP on text 1/2, rotate on text 3/4
	if (m_has_transformation_modes)
	{
		const uint32_t text_mode = (ctrl >> 5) & 3;
		const bool text_affine = (which == 2 && (text_mode == 1 || text_mode == 2)) || (which == 3 && text_mode == 1);
		const bool text_hvcmp = (which == 0 && text_mode != 0) || (which == 1 && text_mode == 2);

		if (text_affine || text_hvcmp)
		{
			const bool highres = (m_video_regs_7f & 0x0010) != 0;
			const uint32_t screenwidth = highres ? 640 : 320;
			const uint32_t text_width = (attr & 0x8000) ? 1024 : 512;
			const uint32_t text_height = ((attr & 0x8000) ? 512 : 256) * ((attr & 0x4000) ? 2 : 1);
			const uint32_t tile_width = (attr & 0x0030) >> 4;
			const uint32_t tile_h = 8 << ((attr & 0x00c0) >> 6);
			const uint32_t tile_w = 8 << tile_width;
			const uint32_t tile_count_x = text_width / tile_w;
			const uint32_t bpp = attr & 0x0003;
			const uint32_t nc_bpp = ((bpp) + 1) << 1;
			const uint32_t bits_per_row = nc_bpp * tile_w / 16;
			const bool tx_direct = (m_video_regs_7f & 0x0004) != 0;
			const uint32_t words_per_tile = tx_direct ? 8 : bits_per_row * tile_h;
			const uint32_t tilemap_rambase = tilemapregs[2];
			const uint32_t exattributemap_rambase = tilemapregs[3];
			const int xscroll = scrollregs[0];
			const int yscroll = scrollregs[1];
			const int xoffset = (which >= 2) ? (scrollregs[2] & 0x0fff) : 0;
			const int yoffset = (which >= 2) ? (scrollregs[3] & 0x0fff) : 0;
			const bool upperpalselect = (tilegfxdata_addr_msb & 0x8000) != 0;
			const uint32_t gfx_addr = tilegfxdata_addr_full & 0x7ffffff;

			static const uint8_t s_blend_levels[4] = { 0x08, 0x10, 0x18, 0x20 };
			const uint8_t blendlevel = s_blend_levels[m_video_regs_2a & 3];

			auto read_gfx_word = [&](uint32_t addr) -> uint16_t
			{
				uint16_t b;
				if (!read_from_csspace)
				{
					b = spc.read_word(addr & 0x3fffff);
				}
				else
				{
					const uint32_t a = addr & 0x7ffffff;
					if (a < m_csbase)
						b = m_cpuspace->read_word(a);
					else
						b = m_cs_space->read_word(a - m_csbase);
				}
				return (b << 8) | (b >> 8);
			};

			auto plot_text_pixel = [&](int dest_x, uint32_t src_x, uint32_t src_y)
			{
				if (dest_x < cliprect.min_x || dest_x > cliprect.max_x)
					return;

				const uint32_t tile_x = src_x / tile_w;
				const uint32_t tile_y = src_y / tile_h;
				const uint32_t tile_scanline = src_y % tile_h;
				const uint32_t tile_address = tile_x + (tile_count_x * tile_y);

				uint32_t tile = (ctrl & 0x0004) ? spc.read_word(tilemap_rambase) : spc.read_word(tilemap_rambase + tile_address);
				if (!tile)
				{
					if (m_video_regs_7f & 0x0002)
						return;
				}

				uint32_t tileattr = attr;
				uint32_t tilectrl = ctrl;

				if (tx_direct)
				{
					uint16_t exattribute = (tilectrl & 0x0004) ? spc.read_word(exattributemap_rambase) : spc.read_word(exattributemap_rambase + tile_address / 2);
					if (tile_x & 1)
						exattribute >>= 8;
					else
						exattribute &= 0x00ff;
					tile |= uint32_t(exattribute & 0xff) << 16;
				}
				else if ((tilectrl & 2) == 0)
				{
					uint16_t exattribute = (tilectrl & 0x0004) ? spc.read_word(exattributemap_rambase) : spc.read_word(exattributemap_rambase + tile_address / 2);
					if (tile_x & 1)
						exattribute >>= 8;
					else
						exattribute &= 0x00ff;

					tileattr &= ~0x000c;
					tileattr |= (exattribute >> 2) & 0x000c;
					tileattr &= ~0x0f00;
					tileattr |= (exattribute << 8) & 0x0f00;
					tilectrl &= ~0x0100;
					tilectrl |= (exattribute << 2) & 0x0100;
				}

				const bool blend = (tilectrl & 0x0100) != 0;
				const bool flip_x = (tileattr & 0x0004) != 0;
				const bool flip_y = (tileattr & 0x0008) != 0;

				uint32_t palette_offset = (tileattr & 0x0f00) >> 4;
				if (upperpalselect)
					palette_offset |= 0x200;
				palette_offset >>= nc_bpp;
				palette_offset <<= nc_bpp;

				uint32_t local_x = src_x % tile_w;
				if (flip_x)
					local_x = (tile_w - 1) - local_x;
				uint32_t local_y = flip_y ? ((tile_h - 1) - tile_scanline) : tile_scanline;

				const uint32_t row_base = gfx_addr + words_per_tile * tile + bits_per_row * local_y;
				const uint32_t bitpos = local_x * nc_bpp;
				const uint32_t word_index = bitpos >> 4;
				const uint32_t bit_in_word = bitpos & 0x0f;
				uint32_t bits = uint32_t(read_gfx_word(row_base + word_index)) << 16;
				if ((bit_in_word + nc_bpp) > 16)
					bits |= read_gfx_word(row_base + word_index + 1);
				const uint32_t shift = 32 - bit_in_word - nc_bpp;
				const uint32_t pixel = (bits >> shift) & ((1 << nc_bpp) - 1);

				uint16_t rgb = paletteram[palette_offset + pixel];
				if (!(rgb & 0x8000))
				{
					if (blend && !(m_linebuf[dest_x] & 0x8000))
					{
						m_linebuf[dest_x] = (mix_channel((uint8_t)(m_linebuf[dest_x] >> 10) & 0x1f, (rgb >> 10) & 0x1f, blendlevel) << 10) |
											(mix_channel((uint8_t)(m_linebuf[dest_x] >> 5) & 0x1f, (rgb >> 5) & 0x1f, blendlevel) << 5) |
											(mix_channel((uint8_t)(m_linebuf[dest_x] >> 0) & 0x1f, (rgb >> 0) & 0x1f, blendlevel) << 0);
					}
					else
					{
						m_linebuf[dest_x] = rgb;
					}
				}
			};

			auto decode_cos_sin = [](uint16_t v) -> double
			{
				int s = v & 0x0fff;
				if (s & 0x0800)
					s -= 0x1000;
				double r = s / 1024.0;
				if (v & 0x1000)
					r *= 64.0;
				return r;
			};

			if (text_affine)
			{
				double cos_v = 0.0, sin_v = 0.0;
				if (which == 2)
				{
					if (text_mode == 1)
					{
						if (!bank1ram)
							return;
						cos_v = decode_cos_sin(bank1ram[0]);
						sin_v = decode_cos_sin(bank1ram[1]);
					}
					else
					{
						if (!bank1ram)
							return;
						const uint32_t line = highres ? (scanline / 2) : scanline;
						if (line >= 240)
							return;
						cos_v = decode_cos_sin(bank1ram[line * 2]);
						sin_v = decode_cos_sin(bank1ram[line * 2 + 1]);
					}
				}
				else
				{
					cos_v = decode_cos_sin(m_video_regs_28);
					sin_v = decode_cos_sin(m_video_regs_29);
				}

				const double dx_base = -double(xoffset);
				const double dy = double(int32_t(scanline)) - double(yoffset);
				for (int x = cliprect.min_x; x <= cliprect.max_x; x++)
				{
					const double dx = double(x) + dx_base;
					const double sx = double(xscroll) + cos_v * dx + sin_v * dy;
					const double sy = double(yscroll) - sin_v * dx + cos_v * dy;
					const int ix = int(floor(sx));
					const int iy = int(floor(sy));
					if (ix < 0 || ix >= int(text_width) || iy < 0 || iy >= int(text_height))
						continue;
					plot_text_pixel(x, uint32_t(ix), uint32_t(iy));
				}
				return;
			}

			// HCMP / VCMP modes
			const bool use_hcmp = (which == 0) && (text_mode == 1 || text_mode == 3);
			const bool use_vcmp = ((which == 0) && (text_mode == 2 || text_mode == 3)) || ((which == 1) && (text_mode == 2));

			int src_y = 0;
			if (use_vcmp)
			{
				const int vcomp_offset = m_video_regs_1d & 0x01ff;
				if (int(scanline) < vcomp_offset)
					return;
				const int vcomp_base = m_video_regs_1c & 0x01ff;
				int vcomp_step = m_video_regs_1e & 0x01ff;
				if (vcomp_step & 0x0100)
					vcomp_step -= 0x0200;
				const int vcomp_line = vcomp_base + (int(scanline) * vcomp_step) / (highres ? 512 : 256);
				if (vcomp_line == 0)
					return;
				const double sy = double(yscroll) + (double(scanline - vcomp_offset) * vcomp_line) / 32.0;
				src_y = int(floor(sy));
				if (src_y < 0 || src_y >= int(text_height))
					return;
			}
			else
			{
				src_y = (int(scanline) + yscroll) & (text_height - 1);
			}

			if (use_hcmp)
			{
				uint16_t hval = compram ? compram[highres ? (scanline / 2) : scanline] : 0x0080;
				int hcmp = hval & 0x00ff;
				if (hcmp == 0 || hcmp > 128)
					hcmp = 128;
				int hv = 0;
				if (ctrl & 0x0010)
				{
					uint16_t raw = scrollram ? scrollram[highres ? (scanline / 2) : scanline] : 0x0000;
					hv = raw & 0x01ff;
					if (hv & 0x0100)
						hv -= 0x0200;
				}
				const double center_screen = double(screenwidth) / 2.0 + double(hv);
				const double center_src = double(xscroll) + double(screenwidth) / 2.0;
				const double ratio = double(hcmp) / 128.0;
				for (int x = cliprect.min_x; x <= cliprect.max_x; x++)
				{
					double sx = center_src + (double(x) - center_screen) / ratio;
					int ix = int(floor(sx));
					if (ix < 0)
						ix = 0;
					else if (ix >= int(text_width))
						ix = int(text_width) - 1;
					plot_text_pixel(x, uint32_t(ix), uint32_t(src_y));
				}
			}
			else
			{
				for (int x = cliprect.min_x; x <= cliprect.max_x; x++)
				{
					const uint32_t ix = (uint32_t(x) + uint32_t(xscroll)) & (text_width - 1);
					plot_text_pixel(x, ix, uint32_t(src_y));
				}
			}
			return;
		}
	}

	if (ctrl & 0x0001) // Bitmap / Linemap mode! (basically screen width tile mode)
	{
		draw_linemap(read_from_csspace, cliprect, scanline, priority, tilegfxdata_addr_full, scrollregs, tilemapregs, spc, paletteram);
		return;
	}

	uint32_t logical_scanline = scanline;

	if (ctrl & 0x0040) // 'vertical compression feature' (later models only?)
	{
		// used by senspeed
		//if (m_video_regs_1e != 0x0000)
		//  popmessage("vertical compression mode with non-0 step amount %04x offset %04x step %04x\n", m_video_regs_1c, m_video_regs_1d, m_video_regs_1e);

		logical_scanline = m_ycmp_table[scanline];
		if (logical_scanline == 0xffffffff)
			return;
	}

	uint32_t total_width, y_mask, screenwidth;

	// TODO: both bits control overall tilemap size (NOT tied to screen resolution!)
	if (attr & 0x8000)
	{
		total_width = 1024;
		y_mask = 0x200;
		screenwidth = 640;
	}
	else
	{
		total_width = 512;
		y_mask = 0x100;
		screenwidth = 320;
	}

	if (attr & 0x4000)
	{
		y_mask <<= 1; // double height tilemap?
	}

	const uint32_t drawwidthmask = total_width - 1;
	y_mask--; // turn into actual mask

	const uint32_t xscroll = scrollregs[0];
	const uint32_t yscroll = scrollregs[1];
	const uint32_t tilemap_rambase = tilemapregs[2];
	const uint32_t exattributemap_rambase = tilemapregs[3];
	const int tile_width = (attr & 0x0030) >> 4;
	const uint32_t tile_h = 8 << ((attr & 0x00c0) >> 6);
	const uint32_t tile_w = 8 << (tile_width);
	const uint32_t tile_count_x = total_width / tile_w; // tilemaps are 512 or 1024 wide depending on screen mode?
	const uint32_t bitmap_y = (logical_scanline + yscroll) & y_mask; // tilemaps are 256 or 512 high depending on screen mode?
	const uint32_t y0 = bitmap_y / tile_h;
	const uint32_t tile_scanline = bitmap_y % tile_h;
	const uint8_t bpp = attr & 0x0003;
	const uint32_t nc_bpp = ((bpp)+1) << 1;
	const uint32_t bits_per_row = nc_bpp * tile_w / 16;
	const bool row_scroll = (ctrl & 0x0010);

	// Max blend level (3) should result in 100% opacity, per docs
	// Min blend level (0) should result in 25% opacity, per docs
	static const uint8_t s_blend_levels[4] = { 0x08, 0x10, 0x18, 0x20 };
	uint8_t blendlevel = s_blend_levels[m_video_regs_2a & 3];

	// good for gormiti, smartfp, wrlshunt, paccon, jak_totm, jak_s500, jak_gtg
	uint32_t words_per_tile;

	if (m_video_regs_7f & 0x0004) // TX_DIRECT
		words_per_tile = 8;
	else
		words_per_tile = bits_per_row * tile_h;

	int realxscroll = xscroll;

	// the logic seems to be different on GPL16250 compared to SPG2xx
	// see Galaxian in paccon and Crazy Moto in myac220, is this mode be selected or did behavior just change?
	if (row_scroll)
		realxscroll += (int16_t)scrollram[logical_scanline & 0xff];

	const int upperscrollbits = (realxscroll >> (tile_width + 3));
	const int endpos = (screenwidth + tile_w) / tile_w;

	for (uint32_t x0 = 0; x0 < endpos; x0++)
	{
		bool blend;
		bool flip_x;
		bool flip_y;
		uint32_t tile;
		uint32_t palette_offset;

		// get tile info
		const int realx0 = (x0 + upperscrollbits) & (tile_count_x - 1);
		uint32_t tile_address = realx0 + (tile_count_x * y0);

		tile = (ctrl & 0x0004) ? spc.read_word(tilemap_rambase) : spc.read_word(tilemap_rambase + tile_address);

		// TODO: no skipping in direct modes?
		if (!tile)
		{
			if (m_video_regs_7f & 0x0002)
			{
				// Galaga in paccon won't render '0' characters in the scoring table if you skip empty tiles, so maybe GPL16250 doesn't skip? - extra tile bits from extended read make no difference

				// probably not based on register m_video_regs_7f, but paccon galaga needs no skip, jak_gtg and jak_hmhsm needs to skip
				//49 0100 1001  no skip (paccon galaga)
				//4b 0100 1011  skip    (paccon pacman)
				//53 0101 0011  skip    (jak_gtg, jak_hmhsm)
				continue;
			}
		}

		uint32_t tileattr = attr;
		uint32_t tilectrl = ctrl;

		if (m_video_regs_7f & 0x0004) // TX_DIRECT
		{
			uint16_t exattribute = (tilectrl & 0x0004) ? spc.read_word(exattributemap_rambase) : spc.read_word(exattributemap_rambase + tile_address / 2);
			if (realx0 & 1)
				exattribute >>= 8;
			else
				exattribute &= 0x00ff;

			// when TX_DIRECT is used the attributes become extra addressing bits (smartfp)
			tile |= (exattribute & 0xff) << 16;
			//blendlevel = 0x1f; // hack
		}
		else
		{
			if ((tilectrl & 2) == 0)
			{
				// -(1) bld(1) flip(2) pal(4)
				uint16_t exattribute = (tilectrl & 0x0004) ? spc.read_word(exattributemap_rambase) : spc.read_word(exattributemap_rambase + tile_address / 2);
				if (realx0 & 1)
					exattribute >>= 8;
				else
					exattribute &= 0x00ff;

				tileattr &= ~0x000c;
				tileattr |= (exattribute >> 2) & 0x000c;    // flip

				tileattr &= ~0x0f00;
				tileattr |= (exattribute << 8) & 0x0f00;    // palette

				tilectrl &= ~0x0100;
				tilectrl |= (exattribute << 2) & 0x0100;    // blend
			}
		}

		blend = (tilectrl & 0x0100) ? true : false;
		flip_x = (tileattr & 0x0004) ? true : false;
		flip_y = (tileattr & 0x0008) ? true : false;

		palette_offset = (tileattr & 0x0f00) >> 4;
		// got tile info

		// TODO, some GPL models use 2 bits here, others only use this
		if (tilegfxdata_addr_msb & 0x8000)
			palette_offset |= 0x200;

		palette_offset >>= nc_bpp;
		palette_offset <<= nc_bpp;

		const int drawx = (x0 * tile_w) - (realxscroll & (tile_w - 1));
		draw_tilestrip(read_from_csspace, screenwidth, drawwidthmask, blend, flip_x, cliprect, tile_h, tile_w, tilegfxdata_addr_full, tile, tile_scanline, drawx, flip_y, palette_offset, nc_bpp, bits_per_row, words_per_tile, spc, paletteram, blendlevel);
	}
}

void gpl_renderer_device::apply_saturation_and_fade(bitmap_rgb32 &bitmap, const rectangle &cliprect, int scanline)
{
	uint32_t* src = &bitmap.pix(scanline, cliprect.min_x);

	for (int x = cliprect.min_x; x <= cliprect.max_x; x++)
	{
		uint16_t px = (m_linebuf[x] & 0x8000) ? 0x0 : m_linebuf[x];
		*src = m_rgb555_to_rgb888_current[px];
		src++;
	}
}


void gpl_renderer_device::update_palette_lookup()
{
	if (!m_brightness_or_saturation_dirty)
		return;

	static const float s_u8_to_float = 1.0f / 255.0f;
	static const float s_gray_r = 0.299f;
	static const float s_gray_g = 0.587f;
	static const float s_gray_b = 0.114f;
	const float sat_adjust = (0xff - (m_video_regs_3c & 0x00ff)) / (float)(0xff - 0x20);

	const uint16_t fade_offset = m_video_regs_30;

	for (uint16_t i = 0; i < 0x8000; i++)
	{
		uint32_t src = m_rgb555_to_rgb888[i];

		if ((m_video_regs_3c & 0x00ff) != 0x0020) // apply saturation
		{
			const uint32_t src_rgb = src;
			const float src_r = (uint8_t)(src_rgb >> 16) * s_u8_to_float;
			const float src_g = (uint8_t)(src_rgb >> 8) * s_u8_to_float;
			const float src_b = (uint8_t)(src_rgb >> 0) * s_u8_to_float;
			const float luma = src_r * s_gray_r + src_g * s_gray_g + src_b * s_gray_b;
			const float adjusted_r = luma + (src_r - luma) * sat_adjust;
			const float adjusted_g = luma + (src_g - luma) * sat_adjust;
			const float adjusted_b = luma + (src_b - luma) * sat_adjust;
			const int integer_r = (int)floor(adjusted_r * 255.0f);
			const int integer_g = (int)floor(adjusted_g * 255.0f);
			const int integer_b = (int)floor(adjusted_b * 255.0f);
			src = (integer_r > 255 ? 0xff0000 : (integer_r < 0 ? 0 : ((uint8_t)integer_r << 16))) |
				(integer_g > 255 ? 0x00ff00 : (integer_g < 0 ? 0 : ((uint8_t)integer_g << 8))) |
				(integer_b > 255 ? 0x0000ff : (integer_b < 0 ? 0 : (uint8_t)integer_b));
		}

		if (fade_offset != 0) // apply fade
		{
			const uint32_t src_rgb = src;
			const uint8_t src_r = (src_rgb >> 16) & 0xff;
			const uint8_t src_g = (src_rgb >> 8) & 0xff;
			const uint8_t src_b = (src_rgb >> 0) & 0xff;
			const uint8_t r = src_r - fade_offset;
			const uint8_t g = src_g - fade_offset;
			const uint8_t b = src_b - fade_offset;
			src = (r > src_r ? 0 : (r << 16)) |
				(g > src_g ? 0 : (g << 8)) |
				(b > src_b ? 0 : (b << 0));
		}

		m_rgb555_to_rgb888_current[i] = src;
	}

	m_brightness_or_saturation_dirty = false;
}
