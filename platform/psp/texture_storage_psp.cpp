/**************************************************************************/
/*  texture_storage_psp.cpp                                               */
/**************************************************************************/
/*                         This file is part of:                          */
/*                             GODOT ENGINE                               */
/*                        https://godotengine.org                         */
/**************************************************************************/
/* Copyright (c) 2014-present Godot Engine contributors (see AUTHORS.md). */
/* Copyright (c) 2007-2014 Juan Linietsky, Ariel Manzur.                  */
/*                                                                        */
/* Permission is hereby granted, free of charge, to any person obtaining  */
/* a copy of this software and associated documentation files (the        */
/* "Software"), to deal in the Software without restriction, including    */
/* without limitation the rights to use, copy, modify, merge, publish,    */
/* distribute, sublicense, and/or sell copies of the Software, and to     */
/* permit persons to whom the Software is furnished to do so, subject to  */
/* the following conditions:                                              */
/*                                                                        */
/* The above copyright notice and this permission notice shall be         */
/* included in all copies or substantial portions of the Software.        */
/*                                                                        */
/* THE SOFTWARE IS PROVIDED "AS IS", WITHOUT WARRANTY OF ANY KIND,        */
/* EXPRESS OR IMPLIED, INCLUDING BUT NOT LIMITED TO THE WARRANTIES OF     */
/* MERCHANTABILITY, FITNESS FOR A PARTICULAR PURPOSE AND NONINFRINGEMENT. */
/* IN NO EVENT SHALL THE AUTHORS OR COPYRIGHT HOLDERS BE LIABLE FOR ANY   */
/* CLAIM, DAMAGES OR OTHER LIABILITY, WHETHER IN AN ACTION OF CONTRACT,   */
/* TORT OR OTHERWISE, ARISING FROM, OUT OF OR IN CONNECTION WITH THE      */
/* SOFTWARE OR THE USE OR OTHER DEALINGS IN THE SOFTWARE.                 */
/**************************************************************************/

#include "texture_storage_psp.h"

#include <pspgu.h>

#include <malloc.h>
#include <vramalloc.h>
#include <cstdlib>

TextureStoragePSP *TextureStoragePSP::psp_singleton = nullptr;

static constexpr int MAX_TEXTURE_SIZE = 512;
// The power of two area outside of an image repeats its edge this far, so that linear
// filtering does not blend in what lies beyond.
static constexpr int EDGE = 4;

static _FORCE_INLINE_ int log2_ceil(int p_value) {
	int l = 0;
	while ((1 << l) < p_value) {
		l++;
	}
	return l;
}

static int psm_bits(int p_psm) {
	switch (p_psm) {
		case GU_PSM_8888:
			return 32;
		case GU_PSM_T8:
		case GU_PSM_DXT3:
		case GU_PSM_DXT5:
			return 8;
		case GU_PSM_T4:
		case GU_PSM_DXT1:
			return 4;
		default:
			return 16;
	}
}

// Rows of an uncompressed image as ABGR, without converting the whole image in memory.
static bool can_read_rows(Image::Format p_format) {
	switch (p_format) {
		case Image::FORMAT_L8:
		case Image::FORMAT_LA8:
		case Image::FORMAT_R8:
		case Image::FORMAT_RG8:
		case Image::FORMAT_RGB8:
		case Image::FORMAT_RGBA8:
			return true;
		default:
			return false;
	}
}

static void read_row(const uint8_t *p_src, Image::Format p_format, int p_width, uint32_t *r_row) {
	switch (p_format) {
		case Image::FORMAT_L8:
			for (int i = 0; i < p_width; i++) {
				r_row[i] = 0xFF000000 | (p_src[i] * 0x010101);
			}
			break;
		case Image::FORMAT_LA8:
			for (int i = 0; i < p_width; i++) {
				r_row[i] = (p_src[i * 2 + 1] << 24) | (p_src[i * 2] * 0x010101);
			}
			break;
		case Image::FORMAT_R8:
			for (int i = 0; i < p_width; i++) {
				r_row[i] = 0xFF000000 | p_src[i];
			}
			break;
		case Image::FORMAT_RG8:
			for (int i = 0; i < p_width; i++) {
				r_row[i] = 0xFF000000 | (p_src[i * 2 + 1] << 8) | p_src[i * 2];
			}
			break;
		case Image::FORMAT_RGB8:
			for (int i = 0; i < p_width; i++) {
				r_row[i] = 0xFF000000 | (p_src[i * 3 + 2] << 16) | (p_src[i * 3 + 1] << 8) | p_src[i * 3];
			}
			break;
		default:
			memcpy(r_row, p_src, p_width * 4);
			break;
	}
}

// Up to 256 distinct colors.
struct ColorSet {
	uint32_t keys[1024];
	int16_t values[1024];
	uint32_t colors[256];
	int count = 0;
	bool has_alpha = false;
	bool binary_alpha = true;

	ColorSet() { memset(values, 0xFF, sizeof(values)); }

	_FORCE_INLINE_ int find_or_add(uint32_t p_color) {
		uint32_t slot = (p_color * 2654435761u) >> 22;
		while (values[slot] >= 0) {
			if (keys[slot] == p_color) {
				return values[slot];
			}
			slot = (slot + 1) & 1023;
		}
		if (count == 256) {
			return -1;
		}
		keys[slot] = p_color;
		values[slot] = count;
		colors[count] = p_color;
		return count++;
	}
};

static _FORCE_INLINE_ uint32_t normalize(uint32_t p_color) {
	// Transparent pixels keep their color for linear filtering, but only in 32-bit textures.
	return (p_color >> 24) ? p_color : 0;
}

static _FORCE_INLINE_ uint16_t to_5650(uint32_t c) {
	return ((c >> 3) & 0x1F) | (((c >> 10) & 0x3F) << 5) | (((c >> 19) & 0x1F) << 11);
}
static _FORCE_INLINE_ uint16_t to_5551(uint32_t c) {
	return ((c >> 3) & 0x1F) | (((c >> 11) & 0x1F) << 5) | (((c >> 19) & 0x1F) << 10) | ((c >> 31) << 15);
}
static _FORCE_INLINE_ uint16_t to_4444(uint32_t c) {
	return ((c >> 4) & 0xF) | (((c >> 12) & 0xF) << 4) | (((c >> 20) & 0xF) << 8) | (((c >> 28) & 0xF) << 12);
}

void TextureStoragePSP::_free_data(Texture *p_texture) {
	if (p_texture->gu.data && !p_texture->gu.vram) {
		texture_memory -= p_texture->gu.data_size;
		GuContext::get_singleton()->free_deferred(p_texture->gu.data);
	}
	p_texture->gu = GuTexture();
}

bool TextureStoragePSP::_alloc_data(Texture *p_texture, uint32_t p_bytes, uint32_t p_clut_entries) {
	// Whole cache lines: the GE reads memory behind the CPU's back.
	const uint32_t bytes = (p_bytes + 63) & ~63u;
	const uint32_t total = (bytes + p_clut_entries * 4 + 63) & ~63u;
	uint8_t *data = (uint8_t *)GuContext::get_singleton()->allocate(total);
	ERR_FAIL_NULL_V_MSG(data, false, vformat("Out of memory for a %dx%d texture (%d KiB, %d KiB of textures loaded).", p_texture->width, p_texture->height, total / 1024, texture_memory / 1024));
	p_texture->gu.data = data;
	p_texture->gu.data_size = total;
	p_texture->gu.clut_entries = p_clut_entries;
	p_texture->gu.clut = p_clut_entries ? (uint32_t *)(data + bytes) : nullptr;
	texture_memory += total;
	return true;
}

void TextureStoragePSP::_upload_dxt(Texture *p_texture, const Ref<Image> &p_image, int p_level) {
	int64_t ofs, size;
	int w, h;
	p_image->get_mipmap_offset_size_and_dimensions(p_level, ofs, size, w, h);
	const bool dxt1 = p_image->get_format() == Image::FORMAT_DXT1;
	const bool dxt3 = p_image->get_format() == Image::FORMAT_DXT3;
	const int block_bytes = dxt1 ? 8 : 16;

	GuTexture &gu = p_texture->gu;
	gu.log2_w = MAX(log2_ceil(w), 2);
	gu.log2_h = MAX(log2_ceil(h), 2);
	gu.stride = 1 << gu.log2_w;
	const int blocks_w = (w + 3) / 4;
	const int blocks_h = (h + 3) / 4;
	const int dst_blocks_w = gu.stride / 4;
	if (!_alloc_data(p_texture, dst_blocks_w * blocks_h * block_bytes, 0)) {
		return;
	}
	gu.psm = dxt1 ? GU_PSM_DXT1 : (dxt3 ? GU_PSM_DXT3 : GU_PSM_DXT5);
	gu.content_w = w;
	gu.content_h = h;

	// The GE wants the same blocks as Direct3D with their parts in another order: color
	// indices before the end points, and color before alpha.
	const uint16_t *src = (const uint16_t *)(p_image->ptr() + ofs);
	for (int y = 0; y < blocks_h; y++) {
		uint16_t *dst = (uint16_t *)(gu.data + y * dst_blocks_w * block_bytes);
		for (int x = 0; x < dst_blocks_w; x++) {
			const uint16_t *s = src + MIN(x, blocks_w - 1) * (block_bytes / 2);
			const uint16_t *color = dxt1 ? s : s + 4;
			dst[0] = color[2];
			dst[1] = color[3];
			dst[2] = color[0];
			dst[3] = color[1];
			if (dxt3) {
				memcpy(dst + 4, s, 8);
			} else if (!dxt1) {
				dst[4] = s[1];
				dst[5] = s[2];
				dst[6] = s[3];
				dst[7] = s[0];
			}
			dst += block_bytes / 2;
		}
		src += blocks_w * (block_bytes / 2);
	}
}

void TextureStoragePSP::_upload(Texture *p_texture, const Ref<Image> &p_image) {
	_free_data(p_texture);
	p_texture->version = next_version++;
	p_texture->updates++;
	ERR_FAIL_COND(p_image.is_null() || p_image->is_empty());

	p_texture->width = p_image->get_width();
	p_texture->height = p_image->get_height();
	p_texture->format = p_image->get_format();

	Ref<Image> image = p_image;

	// The GE reads at most 512x512: use a smaller mipmap, or shrink.
	int level = 0;
	int w = image->get_width();
	int h = image->get_height();
	while (level < image->get_mipmap_count() && (w > MAX_TEXTURE_SIZE || h > MAX_TEXTURE_SIZE)) {
		level++;
		w = MAX(w / 2, 1);
		h = MAX(h / 2, 1);
	}

	const Image::Format source_format = image->get_format();
	if ((source_format == Image::FORMAT_DXT1 || source_format == Image::FORMAT_DXT3 || source_format == Image::FORMAT_DXT5) && w <= MAX_TEXTURE_SIZE && h <= MAX_TEXTURE_SIZE) {
		_upload_dxt(p_texture, image, level);
	} else {
		if (image->is_compressed()) {
			image = image->duplicate();
			ERR_FAIL_COND_MSG(image->decompress() != OK, vformat("Textures in the %s format can't be used on the PSP, import them as Lossless or as VRAM Compressed (S3TC).", Image::get_format_name(source_format)));
		}
		if (w > MAX_TEXTURE_SIZE || h > MAX_TEXTURE_SIZE) {
			if (w > 8 && h > 8) { // The default theme has an 800 pixels long strip.
				WARN_PRINT(vformat("A %dx%d texture was shrunk: the PSP's limit is 512x512.", p_texture->width, p_texture->height));
			}
			if (image == p_image) {
				image = image->duplicate();
			}
			image->clear_mipmaps();
			while (image->get_width() > MAX_TEXTURE_SIZE || image->get_height() > MAX_TEXTURE_SIZE) {
				image->shrink_x2();
			}
			w = image->get_width();
			h = image->get_height();
			level = 0;
		}
		if (!can_read_rows(image->get_format())) {
			if (image == p_image) {
				image = image->duplicate();
			}
			image->convert(Image::FORMAT_RGBA8);
		}

		int64_t ofs, size;
		image->get_mipmap_offset_size_and_dimensions(level, ofs, size, w, h);
		const uint8_t *src = image->ptr() + ofs;
		const Image::Format format = image->get_format();
		const int pixel_size = Image::get_format_pixel_size(format);

		uint32_t row[MAX_TEXTURE_SIZE + EDGE];

		// Pick the smallest format that loses nothing. Textures that keep changing skip the
		// search, except white text (font atlases), whose palette is known.
		static ColorSet *colors = nullptr; // 7 KiB, too much for the stack.
		int psm = GU_PSM_8888;
		bool alpha_ramp = false;
		if (format == Image::FORMAT_LA8) {
			alpha_ramp = true;
			for (int i = 0; i < w * h && alpha_ramp; i++) {
				alpha_ramp = src[i * 2] == 255 || src[i * 2 + 1] == 0;
			}
		}
		if (alpha_ramp) {
			psm = GU_PSM_T8;
		} else {
			bool has_alpha = false;
			bool binary_alpha = true;
			bool indexed = p_texture->updates <= 2;
			if (indexed || force_16_bit) {
				if (!colors) {
					colors = memnew(ColorSet);
				} else {
					*colors = ColorSet();
				}
				uint32_t last = 0;
				bool first = true;
				for (int y = 0; y < h; y++) {
					read_row(src + y * w * pixel_size, format, w, row);
					for (int x = 0; x < w; x++) {
						const uint32_t c = normalize(row[x]);
						if (c == last && !first) {
							continue;
						}
						first = false;
						last = c;
						const uint32_t a = c >> 24;
						has_alpha = has_alpha || a != 255;
						binary_alpha = binary_alpha && (a == 0 || a == 255);
						indexed = indexed && colors->find_or_add(c) >= 0;
					}
					if (!indexed && (!force_16_bit || !binary_alpha)) {
						break;
					}
				}
			}
			if (indexed) {
				psm = colors->count <= 16 ? GU_PSM_T4 : GU_PSM_T8;
			} else if (force_16_bit) {
				psm = !has_alpha ? GU_PSM_5650 : (binary_alpha ? GU_PSM_5551 : GU_PSM_4444);
			}
		}

		GuTexture &gu = p_texture->gu;
		gu.log2_w = log2_ceil(w);
		gu.log2_h = log2_ceil(h);
		const int bits = psm_bits(psm);
		// The buffer width must be a multiple of 16 bytes, and of a swizzle block's rows.
		const int row_bytes = MAX(((1 << gu.log2_w) * bits + 7) / 8, 16);
		const int pot_h = 1 << gu.log2_h;
		const int rows = MIN(h + EDGE, pot_h);
		const int cols = MIN(w + EDGE, 1 << gu.log2_w);
		const int swizzled_rows = (rows + 7) & ~7;

		if (!_alloc_data(p_texture, row_bytes * swizzled_rows, psm == GU_PSM_T4 ? 16 : (psm == GU_PSM_T8 ? 256 : 0))) {
			return;
		}
		gu.psm = psm;
		gu.stride = row_bytes * 8 / bits;
		gu.content_w = w;
		gu.content_h = h;
		// 16 bytes by 8 rows blocks: several times faster to sample for large textures.
		gu.swizzled = true;

		if (alpha_ramp) {
			for (uint32_t i = 0; i < 256; i++) {
				gu.clut[i] = (i << 24) | 0xFFFFFF;
			}
		} else if (gu.clut) {
			memset(gu.clut, 0, gu.clut_entries * 4);
			memcpy(gu.clut, colors->colors, colors->count * 4);
			// Clear texels share an entry. Filtering blends its color into the edges, where black
			// would show as a dark outline, so use the mean of the other colors.
			uint32_t sum[4] = {};
			int clear = -1;
			for (int i = 0; i < colors->count; i++) {
				const uint32_t c = colors->colors[i];
				const uint32_t a = c >> 24;
				if (a == 0) {
					clear = i;
				}
				for (int j = 0; j < 3; j++) {
					sum[j] += ((c >> (j * 8)) & 0xFF) * a;
				}
				sum[3] += a;
			}
			if (clear >= 0 && sum[3] > 0) {
				gu.clut[clear] = (sum[0] / sum[3]) | ((sum[1] / sum[3]) << 8) | ((sum[2] / sum[3]) << 16);
			}
		}

		memset(gu.data, 0, row_bytes * swizzled_rows);
		alignas(16) uint8_t line[MAX_TEXTURE_SIZE * 4];
		for (int y = 0; y < rows; y++) {
			const uint8_t *src_row = src + MIN(y, h - 1) * w * pixel_size;
			if (alpha_ramp) {
				for (int x = 0; x < w; x++) {
					line[x] = src_row[x * 2 + 1];
				}
				for (int x = w; x < cols; x++) {
					line[x] = line[w - 1];
				}
			} else {
				read_row(src_row, format, w, row);
				for (int x = w; x < cols; x++) {
					row[x] = row[w - 1];
				}
				switch (psm) {
					case GU_PSM_T4: {
						memset(line, 0, row_bytes);
						for (int x = 0; x < cols; x++) {
							line[x >> 1] |= colors->find_or_add(normalize(row[x])) << ((x & 1) * 4);
						}
					} break;
					case GU_PSM_T8: {
						for (int x = 0; x < cols; x++) {
							line[x] = colors->find_or_add(normalize(row[x]));
						}
					} break;
					case GU_PSM_5650: {
						for (int x = 0; x < cols; x++) {
							((uint16_t *)line)[x] = to_5650(row[x]);
						}
					} break;
					case GU_PSM_5551: {
						for (int x = 0; x < cols; x++) {
							((uint16_t *)line)[x] = to_5551(row[x]);
						}
					} break;
					case GU_PSM_4444: {
						for (int x = 0; x < cols; x++) {
							((uint16_t *)line)[x] = to_4444(row[x]);
						}
					} break;
					default: {
						memcpy(line, row, cols * 4);
					} break;
				}
			}
			const int used_bytes = (cols * bits + 7) / 8;
			uint8_t *dst = gu.data + (y & ~7) * row_bytes + (y & 7) * 16;
			for (int b = 0; b < used_bytes; b += 16) {
				memcpy(dst, line + b, MIN(16, used_bytes - b));
				dst += 128;
			}
		}
	}

	if (p_texture->gu.data) {
		p_texture->scale_x = (float)p_texture->gu.content_w / p_texture->width;
		p_texture->scale_y = (float)p_texture->gu.content_h / p_texture->height;
		GuContext::get_singleton()->write_back(p_texture->gu.data, p_texture->gu.data_size);
	}
}

TextureStoragePSP::Texture *TextureStoragePSP::get_texture(RID p_rid) const {
	Texture *texture = textures.get_or_null(p_rid);
	for (int i = 0; i < 4 && texture && texture->proxy_to.is_valid(); i++) {
		texture = textures.get_or_null(texture->proxy_to);
	}
	if (texture && texture->render_target.is_valid()) {
		// Viewports only update while something shows their texture.
		RenderTarget *rt = render_targets.get_or_null(texture->render_target);
		if (rt) {
			rt->used = true;
		}
	}
	return texture;
}

void TextureStoragePSP::canvas_texture_set_channel(RID p_canvas_texture, RSE::CanvasTextureChannel p_channel, RID p_texture) {
	CanvasTexture *ct = canvas_textures.get_or_null(p_canvas_texture);
	ERR_FAIL_NULL(ct);
	if (p_channel == RSE::CANVAS_TEXTURE_CHANNEL_DIFFUSE) {
		ct->diffuse = p_texture;
	}
}

void TextureStoragePSP::canvas_texture_set_texture_filter(RID p_item, RSE::CanvasItemTextureFilter p_filter) {
	CanvasTexture *ct = canvas_textures.get_or_null(p_item);
	ERR_FAIL_NULL(ct);
	ct->filter = p_filter;
}

void TextureStoragePSP::canvas_texture_set_texture_repeat(RID p_item, RSE::CanvasItemTextureRepeat p_repeat) {
	CanvasTexture *ct = canvas_textures.get_or_null(p_item);
	ERR_FAIL_NULL(ct);
	ct->repeat = p_repeat;
}

#ifndef _3D_DISABLED
// Lightmaps are HDR and linear. The GE multiplies what is already on screen by twice this
// texture, and works on sRGB values, so half of the sRGB value is stored: light of up to 4.6
// times white. The product of two sRGB values is close to the sRGB value of the product.
// Lightmaps come as half floats, and usually as BC6H. Decoding one takes the PSP long enough to
// notice, so it happens in strips: one per frame, or all at once when something gets drawn.
void TextureStoragePSP::_queue_lightmap(RID p_rid, Texture *p_texture, const Ref<Image> &p_image) {
	Ref<Image> image = p_image;
	if (image->get_width() > MAX_TEXTURE_SIZE || image->get_height() > MAX_TEXTURE_SIZE) {
		image = image->duplicate();
		ERR_FAIL_COND(image->is_compressed() && image->decompress() != OK);
		while (image->get_width() > MAX_TEXTURE_SIZE || image->get_height() > MAX_TEXTURE_SIZE) {
			image->shrink_x2();
		}
	}

	const int w = image->get_width();
	const int h = image->get_height();
	GuTexture &gu = p_texture->gu;
	gu = GuTexture();
	gu.log2_w = MAX(log2_ceil(w), 3);
	gu.log2_h = MAX(log2_ceil(h), 3);
	const int pot_w = 1 << gu.log2_w;
	const int rows = (MIN(h + EDGE, 1 << gu.log2_h) + 7) & ~7;
	const bool high_quality = pot_w * rows <= 256 * 256;
	if (!_alloc_data(p_texture, pot_w * (high_quality ? 4 : 2) * rows, 0)) {
		return;
	}
	gu.psm = high_quality ? GU_PSM_8888 : GU_PSM_5650;
	gu.stride = pot_w;
	gu.content_w = w;
	gu.content_h = h;
	gu.swizzled = true;

	PendingLightmap pending;
	pending.texture = p_rid;
	pending.layer = p_texture->layers.size();
	pending.image = image;
	pending_lightmaps.push_back(pending);
}

bool TextureStoragePSP::_decode_lightmap_strip(PendingLightmap &p_pending) {
	static uint8_t *lut = nullptr; // Indexed by the exponent and 6 bits of the mantissa.
	static constexpr int LUT_SIZE = 0x7C00 >> 4;
	if (!lut) {
		lut = (uint8_t *)memalloc(LUT_SIZE);
		for (int i = 0; i < LUT_SIZE; i++) {
			const float linear = Math::half_to_float((i << 4) | 8);
			const float srgb = linear < 0.0031308f ? 12.92f * linear : 1.055f * powf(linear, 1.0f / 2.4f) - 0.055f;
			lut[i] = (uint8_t)MIN(srgb * 127.5f + 0.5f, 255.0f);
		}
	}

	Ref<Image> image = p_pending.image;
	const int w = image->get_width();
	const int h = image->get_height();
	const int first = p_pending.row;
	int strip_offset = first; // Of the strip in the decoded image.
	int count = MIN(LIGHTMAP_STRIP, h - first);
	if (image->is_compressed()) {
		const Image::Format format = image->get_format();
		if (format == Image::FORMAT_BPTC_RGBF || format == Image::FORMAT_BPTC_RGBFU) {
			const int block_row = ((w + 3) / 4) * 16;
			const int strip_height = (count + 3) & ~3;
			Vector<uint8_t> blocks;
			blocks.resize(block_row * (strip_height / 4));
			memcpy(blocks.ptrw(), image->ptr() + first / 4 * block_row, blocks.size());
			image = Image::create_from_data(w, strip_height, false, format, blocks);
			strip_offset = 0;
		} else {
			image = image->duplicate();
			strip_offset = 0;
			count = h;
		}
		ERR_FAIL_COND_V_MSG(image->decompress() != OK || image->is_compressed(), true, vformat("Can't read a lightmap in the %s format.", Image::get_format_name(format)));
	}
	if (image->get_format() != Image::FORMAT_RGBH && image->get_format() != Image::FORMAT_RGBAH) {
		if (image == p_pending.image) {
			image = image->duplicate();
		}
		image->convert(Image::FORMAT_RGBH);
		if (strip_offset == first && count < h) {
			p_pending.image = image; // Once is enough.
		}
	}

	const GuTexture &gu = textures.get_or_null(p_pending.texture)->layers[p_pending.layer];
	const int channels = image->get_format() == Image::FORMAT_RGBAH ? 4 : 3;
	const bool high_quality = gu.psm == GU_PSM_8888;
	const int pot_w = 1 << gu.log2_w;
	const int row_bytes = pot_w * (high_quality ? 4 : 2);
	const bool last = first + count >= h;
	const int end = last ? (MIN(h + EDGE, 1 << gu.log2_h) + 7) & ~7 : first + count;

	static const uint8_t dither[4][4] = { { 0, 4, 1, 5 }, { 6, 2, 7, 3 }, { 1, 5, 0, 4 }, { 7, 3, 6, 2 } };
	const uint16_t *src = (const uint16_t *)image->ptr() + strip_offset * w * channels;
	alignas(16) uint8_t line[MAX_TEXTURE_SIZE * 4];
	for (int y = first; y < end; y++) {
		const uint16_t *row = src + (MIN(y, h - 1) - first) * w * channels;
		for (int x = 0; x < pot_w; x++) {
			const uint16_t *pixel = row + MIN(x, w - 1) * channels;
			uint32_t c[3];
			for (int i = 0; i < 3; i++) {
				const uint32_t v = pixel[i];
				c[i] = (v & 0x8000) ? 0 : (v >= 0x7C00 ? 255 : lut[v >> 4]);
			}
			if (high_quality) {
				((uint32_t *)line)[x] = 0xFF000000 | (c[2] << 16) | (c[1] << 8) | c[0];
			} else {
				const uint32_t d = dither[y & 3][x & 3];
				((uint16_t *)line)[x] = (MIN(c[0] + d, 255u) >> 3) | ((MIN(c[1] + d / 2, 255u) >> 2) << 5) | ((MIN(c[2] + d, 255u) >> 3) << 11);
			}
		}
		// Blocks of 16 bytes by 8 rows.
		uint8_t *dst = gu.data + (y & ~7) * row_bytes + (y & 7) * 16;
		for (int x = 0; x < row_bytes; x += 16) {
			memcpy(dst, line + x, 16);
			dst += 128;
		}
	}
	p_pending.row = first + count;
	if (last) {
		GuContext::get_singleton()->write_back(gu.data, gu.data_size);
	}
	return last;
}

void TextureStoragePSP::decode_lightmaps() {
	for (int i = 0; i < LIGHTMAP_STRIPS_PER_FRAME && !pending_lightmaps.is_empty(); i++) {
		if (_decode_lightmap_strip(pending_lightmaps[0])) {
			pending_lightmaps.remove_at(0);
		}
	}
}

void TextureStoragePSP::finish_lightmap(RID p_texture) {
	for (uint32_t i = 0; i < pending_lightmaps.size();) {
		if (pending_lightmaps[i].texture != p_texture) {
			i++;
			continue;
		}
		while (!_decode_lightmap_strip(pending_lightmaps[i])) {
		}
		pending_lightmaps.remove_at(i);
	}
}

void TextureStoragePSP::texture_2d_layered_initialize(RID p_texture, const Vector<Ref<Image>> &p_layers, RSE::TextureLayeredType p_layered_type) {
	textures.initialize_rid(p_texture);
	Texture *texture = textures.get_or_null(p_texture);
	for (const Ref<Image> &image : p_layers) {
		ERR_CONTINUE(image.is_null() || image->is_empty());
		texture->width = image->get_width();
		texture->height = image->get_height();
		texture->format = image->get_format();
		if ((image->get_format() >= Image::FORMAT_RF && image->get_format() <= Image::FORMAT_RGBE9995) || image->get_format() == Image::FORMAT_BPTC_RGBF || image->get_format() == Image::FORMAT_BPTC_RGBFU) {
			_queue_lightmap(p_texture, texture, image);
		} else {
			_upload(texture, image);
		}
		texture->layers.push_back(texture->gu);
		texture->gu = GuTexture();
	}
	texture->version = next_version++;
}
#endif

void TextureStoragePSP::texture_free(RID p_rid) {
	Texture *texture = textures.get_or_null(p_rid);
	ERR_FAIL_NULL(texture);
	// A batch being built may point to this texture.
	if (GuContext::get_singleton()->is_in_frame()) {
		GuContext::get_singleton()->flush();
	}
	_free_data(texture);
#ifndef _3D_DISABLED
	for (int i = (int)pending_lightmaps.size() - 1; i >= 0; i--) {
		if (pending_lightmaps[i].texture == p_rid) {
			pending_lightmaps.remove_at(i);
		}
	}
	for (GuTexture &layer : texture->layers) {
		texture->gu = layer;
		_free_data(texture);
	}
#endif
	textures.free(p_rid);
}

void TextureStoragePSP::texture_2d_initialize(RID p_texture, const Ref<Image> &p_image) {
	textures.initialize_rid(p_texture);
	_upload(textures.get_or_null(p_texture), p_image);
}

void TextureStoragePSP::texture_2d_update(RID p_texture, const Ref<Image> &p_image, int p_layer) {
	Texture *texture = textures.get_or_null(p_texture);
	ERR_FAIL_NULL(texture);
	if (p_layer == 0) {
		_upload(texture, p_image);
	}
}

void TextureStoragePSP::texture_proxy_initialize(RID p_texture, RID p_base) {
	textures.initialize_rid(p_texture);
	textures.get_or_null(p_texture)->proxy_to = p_base;
}

void TextureStoragePSP::texture_proxy_update(RID p_proxy, RID p_base) {
	Texture *texture = textures.get_or_null(p_proxy);
	ERR_FAIL_NULL(texture);
	texture->proxy_to = p_base;
}

void TextureStoragePSP::texture_2d_placeholder_initialize(RID p_texture) {
	Ref<Image> image = Image::create_empty(4, 4, false, Image::FORMAT_RGBA8);
	image->fill(Color(1, 0, 1, 1));
	texture_2d_initialize(p_texture, image);
}

Ref<Image> TextureStoragePSP::_read_framebuffer(const GuTarget &p_target, const Rect2i &p_rect) const {
	Vector<uint8_t> data;
	data.resize(p_rect.size.x * p_rect.size.y * 4);
	uint32_t *dst = (uint32_t *)data.ptrw();
	const uint32_t base = 0x44000000 + p_target.vram_offset; // Uncached VRAM.
	for (int y = 0; y < p_rect.size.y; y++) {
		for (int x = 0; x < p_rect.size.x; x++) {
			const uint32_t i = (y + p_rect.position.y) * p_target.stride + x + p_rect.position.x;
			uint32_t c;
			if (p_target.psm == GU_PSM_8888) {
				c = ((const volatile uint32_t *)base)[i];
			} else {
				const uint32_t s = ((const volatile uint16_t *)base)[i];
				c = ((s & 0x1F) * 255 / 31) | (((s >> 5 & 0x3F) * 255 / 63) << 8) | (((s >> 11) * 255 / 31) << 16);
			}
			*dst++ = p_target.transparent ? c : (c | 0xFF000000);
		}
	}
	return Image::create_from_data(p_rect.size.x, p_rect.size.y, false, Image::FORMAT_RGBA8, data);
}

Ref<Image> TextureStoragePSP::texture_2d_get(RID p_texture) const {
	const Texture *texture = get_texture(p_texture);
	ERR_FAIL_NULL_V(texture, Ref<Image>());

	if (texture->render_target.is_valid()) {
		const RenderTarget *rt = render_targets.get_or_null(texture->render_target);
		ERR_FAIL_NULL_V(rt, Ref<Image>());
		GuContext *gu = GuContext::get_singleton();
		gu->sync();
		if (rt->on_screen) {
			// After end_frame() the newest frame is in the back buffer until the next one starts.
			return _read_framebuffer(gu->get_back_buffer(), Rect2i(rt->screen_position, rt->size));
		}
		ERR_FAIL_NULL_V(rt->vram, Ref<Image>());
		return _read_framebuffer(rt->gu, Rect2i(Point2i(), rt->size));
	}

	const GuTexture &gu = texture->gu;
	if (!gu.data) {
		return Ref<Image>();
	}

	if (gu.psm == GU_PSM_DXT1 || gu.psm == GU_PSM_DXT3 || gu.psm == GU_PSM_DXT5) {
		const int block_bytes = gu.psm == GU_PSM_DXT1 ? 8 : 16;
		const int blocks_w = (gu.content_w + 3) / 4;
		const int blocks_h = (gu.content_h + 3) / 4;
		Vector<uint8_t> data;
		data.resize(blocks_w * blocks_h * block_bytes);
		uint16_t *dst = (uint16_t *)data.ptrw();
		for (int y = 0; y < blocks_h; y++) {
			const uint16_t *s = (const uint16_t *)(gu.data + y * (gu.stride / 4) * block_bytes);
			for (int x = 0; x < blocks_w; x++) {
				uint16_t *color = gu.psm == GU_PSM_DXT1 ? dst : dst + 4;
				color[0] = s[2];
				color[1] = s[3];
				color[2] = s[0];
				color[3] = s[1];
				if (gu.psm == GU_PSM_DXT3) {
					memcpy(dst, s + 4, 8);
				} else if (gu.psm == GU_PSM_DXT5) {
					dst[0] = s[7];
					dst[1] = s[4];
					dst[2] = s[5];
					dst[3] = s[6];
				}
				s += block_bytes / 2;
				dst += block_bytes / 2;
			}
		}
		const Image::Format format = gu.psm == GU_PSM_DXT1 ? Image::FORMAT_DXT1 : (gu.psm == GU_PSM_DXT3 ? Image::FORMAT_DXT3 : Image::FORMAT_DXT5);
		return Image::create_from_data(gu.content_w, gu.content_h, false, format, data);
	}

	Vector<uint8_t> data;
	data.resize(gu.content_w * gu.content_h * 4);
	uint32_t *dst = (uint32_t *)data.ptrw();
	const int bits = psm_bits(gu.psm);
	const int row_bytes = gu.stride * bits / 8;
	for (int y = 0; y < gu.content_h; y++) {
		const uint8_t *row = gu.data + (y & ~7) * row_bytes + (y & 7) * 16;
		for (int x = 0; x < gu.content_w; x++) {
			const int byte = x * bits / 8;
			const uint8_t *s = row + (byte >> 4) * 128 + (byte & 15);
			uint32_t c = 0;
			switch (gu.psm) {
				case GU_PSM_T4:
					c = gu.clut[(*s >> ((x & 1) * 4)) & 0xF];
					break;
				case GU_PSM_T8:
					c = gu.clut[*s];
					break;
				case GU_PSM_8888:
					c = *(const uint32_t *)s;
					break;
				default: {
					const uint32_t v = *(const uint16_t *)s;
					if (gu.psm == GU_PSM_5650) {
						c = 0xFF000000 | ((v & 0x1F) * 255 / 31) | (((v >> 5 & 0x3F) * 255 / 63) << 8) | (((v >> 11) * 255 / 31) << 16);
					} else if (gu.psm == GU_PSM_5551) {
						c = ((v >> 15) * 0xFF000000) | ((v & 0x1F) * 255 / 31) | (((v >> 5 & 0x1F) * 255 / 31) << 8) | (((v >> 10 & 0x1F) * 255 / 31) << 16);
					} else {
						c = ((v & 0xF) * 17) | (((v >> 4) & 0xF) * 17 << 8) | (((v >> 8) & 0xF) * 17 << 16) | (((v >> 12) & 0xF) * 17 << 24);
					}
				} break;
			}
			*dst++ = c;
		}
	}
	Ref<Image> image = Image::create_from_data(gu.content_w, gu.content_h, false, Image::FORMAT_RGBA8, data);
	if (can_read_rows(texture->format)) {
		image->convert(texture->format);
	}
	return image;
}

void TextureStoragePSP::texture_replace(RID p_texture, RID p_by_texture) {
	Texture *to = textures.get_or_null(p_texture);
	Texture *from = textures.get_or_null(p_by_texture);
	ERR_FAIL_NULL(to);
	ERR_FAIL_NULL(from);
	if (to == from) {
		return;
	}
	if (GuContext::get_singleton()->is_in_frame()) {
		GuContext::get_singleton()->flush();
	}
	_free_data(to);
	*to = *from;
	to->version = next_version++;
	from->gu = GuTexture();
	textures.free(p_by_texture);
}

void TextureStoragePSP::texture_set_size_override(RID p_texture, int p_width, int p_height) {
	Texture *texture = textures.get_or_null(p_texture);
	ERR_FAIL_NULL(texture);
	texture->width_override = p_width;
	texture->height_override = p_height;
	if (texture->gu.data && p_width > 0 && p_height > 0) {
		texture->scale_x = (float)texture->gu.content_w / p_width;
		texture->scale_y = (float)texture->gu.content_h / p_height;
	}
}

Image::Format TextureStoragePSP::texture_get_format(RID p_texture) const {
	const Texture *texture = get_texture(p_texture);
	return texture ? texture->format : Image::FORMAT_MAX;
}

Size2 TextureStoragePSP::texture_size_with_proxy(RID p_proxy) {
	const Texture *texture = get_texture(p_proxy);
	if (!texture) {
		return Size2();
	}
	return Size2(texture->width_override > 0 ? texture->width_override : texture->width, texture->height_override > 0 ? texture->height_override : texture->height);
}

bool TextureStoragePSP::free_rid(RID p_rid) {
	if (textures.owns(p_rid)) {
		texture_free(p_rid);
		return true;
	}
	if (canvas_textures.owns(p_rid)) {
		canvas_texture_free(p_rid);
		return true;
	}
	return false;
}

/* RENDER TARGET */

RID TextureStoragePSP::render_target_create() {
	RenderTarget rt;
	rt.texture = textures.make_rid(Texture());
	RID rid = render_targets.make_rid(rt);
	textures.get_or_null(rt.texture)->render_target = rid;
	return rid;
}

void TextureStoragePSP::_free_render_target_memory(RenderTarget *p_rt) {
	if (p_rt->vram) {
		// The GE may be drawing to it, or reading it.
		GuContext::get_singleton()->sync();
		vfree(p_rt->vram);
		p_rt->vram = nullptr;
	}
	Texture *texture = textures.get_or_null(p_rt->texture);
	texture->gu = GuTexture();
	texture->version = next_version++;
}

void TextureStoragePSP::render_target_free(RID p_rid) {
	RenderTarget *rt = render_targets.get_or_null(p_rid);
	ERR_FAIL_NULL(rt);
	_free_render_target_memory(rt);
	textures.free(rt->texture);
	render_targets.free(p_rid);
}

void TextureStoragePSP::_update_render_target(RenderTarget *p_rt) {
	_free_render_target_memory(p_rt);
	p_rt->allocation_failed = false;
	Texture *texture = textures.get_or_null(p_rt->texture);
	texture->width = p_rt->size.x;
	texture->height = p_rt->size.y;
}

bool TextureStoragePSP::render_target_prepare(RenderTarget *p_rt) {
	if (p_rt->on_screen || p_rt->vram) {
		return true;
	}
	if (p_rt->allocation_failed || p_rt->size.x <= 0 || p_rt->size.y <= 0) {
		return false;
	}
	p_rt->allocation_failed = true;
	ERR_FAIL_COND_V_MSG(p_rt->size.x > MAX_TEXTURE_SIZE || p_rt->size.y > MAX_TEXTURE_SIZE, false, "SubViewports can be at most 512x512 on the PSP.");

	// The GE only draws to its 2 MiB of video memory. Alpha needs 32 bits.
	const int log2_w = MAX(log2_ceil(p_rt->size.x), 6);
	int psm = GU_PSM_8888;
	void *vram = vramalloc((1 << log2_w) * p_rt->size.y * 4);
	if (!vram && !p_rt->transparent) {
		psm = GU_PSM_5650;
		vram = vramalloc((1 << log2_w) * p_rt->size.y * 2);
	}
	ERR_FAIL_NULL_V_MSG(vram, false, vformat("Not enough video memory for a %dx%d viewport.", p_rt->size.x, p_rt->size.y));
	p_rt->allocation_failed = false;
	p_rt->vram = vram;
	p_rt->gu.vram_offset = (uint32_t)vGuPointer(vram);
	p_rt->gu.stride = 1 << log2_w;
	p_rt->gu.width = p_rt->size.x;
	p_rt->gu.height = p_rt->size.y;
	p_rt->gu.psm = psm;
	p_rt->gu.transparent = p_rt->transparent;

	Texture *texture = textures.get_or_null(p_rt->texture);
	GuTexture &gu = texture->gu;
	gu.data = (uint8_t *)(0x04000000 + p_rt->gu.vram_offset);
	gu.vram = true;
	gu.psm = psm;
	gu.log2_w = log2_w;
	gu.log2_h = log2_ceil(p_rt->size.y);
	gu.stride = p_rt->gu.stride;
	gu.content_w = p_rt->size.x;
	gu.content_h = p_rt->size.y;
	texture->width = p_rt->size.x;
	texture->height = p_rt->size.y;
	texture->scale_x = 1.0f;
	texture->scale_y = 1.0f;
	texture->version = next_version++;
	return true;
}

void TextureStoragePSP::render_target_set_on_screen(RID p_rid, bool p_enable, const Point2i &p_position) {
	RenderTarget *rt = render_targets.get_or_null(p_rid);
	ERR_FAIL_NULL(rt);
	rt->screen_position = p_position;
	if (rt->on_screen != p_enable) {
		rt->on_screen = p_enable;
		if (p_enable) {
			_free_render_target_memory(rt);
		}
	}
}

void TextureStoragePSP::render_target_set_size(RID p_render_target, int p_width, int p_height, uint32_t p_view_count) {
	RenderTarget *rt = render_targets.get_or_null(p_render_target);
	ERR_FAIL_NULL(rt);
	if (rt->size == Size2i(p_width, p_height)) {
		return;
	}
	rt->size = Size2i(p_width, p_height);
	rt->on_screen = false;
	_update_render_target(rt);
}

Size2i TextureStoragePSP::render_target_get_size(RID p_render_target) const {
	const RenderTarget *rt = render_targets.get_or_null(p_render_target);
	return rt ? rt->size : Size2i();
}

void TextureStoragePSP::render_target_set_transparent(RID p_render_target, bool p_is_transparent) {
	RenderTarget *rt = render_targets.get_or_null(p_render_target);
	ERR_FAIL_NULL(rt);
	if (rt->transparent != p_is_transparent) {
		rt->transparent = p_is_transparent;
		_update_render_target(rt);
	}
}

bool TextureStoragePSP::render_target_get_transparent(RID p_render_target) const {
	const RenderTarget *rt = render_targets.get_or_null(p_render_target);
	return rt && rt->transparent;
}

bool TextureStoragePSP::render_target_was_used(RID p_render_target) const {
	const RenderTarget *rt = render_targets.get_or_null(p_render_target);
	return rt && rt->used;
}

void TextureStoragePSP::render_target_set_as_unused(RID p_render_target) {
	RenderTarget *rt = render_targets.get_or_null(p_render_target);
	ERR_FAIL_NULL(rt);
	rt->used = false;
}

void TextureStoragePSP::render_target_request_clear(RID p_render_target, const Color &p_clear_color) {
	RenderTarget *rt = render_targets.get_or_null(p_render_target);
	ERR_FAIL_NULL(rt);
	rt->clear_requested = true;
	rt->clear_color = p_clear_color;
}

bool TextureStoragePSP::render_target_is_clear_requested(RID p_render_target) {
	const RenderTarget *rt = render_targets.get_or_null(p_render_target);
	return rt && rt->clear_requested;
}

Color TextureStoragePSP::render_target_get_clear_request_color(RID p_render_target) {
	const RenderTarget *rt = render_targets.get_or_null(p_render_target);
	return rt ? rt->clear_color : Color();
}

void TextureStoragePSP::render_target_disable_clear_request(RID p_render_target) {
	RenderTarget *rt = render_targets.get_or_null(p_render_target);
	ERR_FAIL_NULL(rt);
	rt->clear_requested = false;
}

void TextureStoragePSP::render_target_do_clear_request(RID p_render_target) {
	RenderTarget *rt = render_targets.get_or_null(p_render_target);
	ERR_FAIL_NULL(rt);
	if (!rt->clear_requested) {
		return;
	}
	rt->clear_requested = false;
	if (!render_target_prepare(rt)) {
		return;
	}
	GuContext *gu = GuContext::get_singleton();
	if (rt->on_screen) {
		gu->set_target(gu->get_back_buffer());
		gu->set_scissor(Rect2i(rt->screen_position, rt->size));
	} else {
		gu->set_target(rt->gu);
	}
	gu->clear(rt->clear_color);
}

RID TextureStoragePSP::render_target_get_texture(RID p_render_target) {
	const RenderTarget *rt = render_targets.get_or_null(p_render_target);
	return rt ? rt->texture : RID();
}

TextureStoragePSP::TextureStoragePSP() {
	psp_singleton = this;
}

TextureStoragePSP::~TextureStoragePSP() {
	psp_singleton = nullptr;
}
