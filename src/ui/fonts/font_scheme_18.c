// Generated from the Archenemy set symbol: "1", 18 pixels tall, 4 bits per pixel.

#ifdef LV_LVGL_H_INCLUDE_SIMPLE
#include "lvgl.h"
#else
#include "lvgl.h"
#endif

#ifndef FONT_SCHEME_18
#define FONT_SCHEME_18 1
#endif

#if FONT_SCHEME_18

/*-----------------
 *    BITMAPS
 *----------------*/

/*Store the image of the glyphs*/
static LV_ATTRIBUTE_LARGE_CONST const uint8_t glyph_bitmap[] = {
    0x0, 0x0, 0x0, 0x4, 0x0, 0x0, 0x0, 0x0, 0x0, 0x15, 0x1, 0xc1,
    0x5, 0x10, 0x0, 0x0, 0x1c, 0x50, 0x4f, 0x40, 0x5c, 0x10, 0x0, 0xc,
    0xc0, 0x8, 0xf8, 0x0, 0xdc, 0x0, 0x7, 0xf6, 0x0, 0xdf, 0xd0, 0x6,
    0xf7, 0x2, 0xef, 0x20, 0x3f, 0xff, 0x30, 0x2f, 0xe2, 0x8f, 0xd1, 0x7,
    0xff, 0xf7, 0x1, 0xdf, 0x8c, 0xfc, 0x0, 0xcf, 0xff, 0xc0, 0xc, 0xfc,
    0xff, 0xc0, 0x3f, 0xff, 0xff, 0x30, 0xcf, 0xeb, 0xfd, 0x4, 0xdf, 0xff,
    0xd4, 0xd, 0xfb, 0xa, 0xf2, 0x1, 0xdf, 0xd1, 0x2, 0xfa, 0x0, 0xa,
    0xa0, 0xc, 0xfc, 0x0, 0xaa, 0x0, 0x0, 0x3f, 0xbc, 0xff, 0xfc, 0xbf,
    0x30, 0x0, 0x2, 0xbf, 0xff, 0xff, 0xff, 0xb2, 0x0, 0x0, 0x1, 0xcf,
    0xff, 0xff, 0xc1, 0x0, 0x0, 0x0, 0x1, 0xcf, 0xff, 0xc1, 0x0, 0x0,
    0x0, 0x0, 0x1, 0xcf, 0xc1, 0x0, 0x0, 0x0, 0x0, 0x0, 0x2, 0xb2,
    0x0, 0x0, 0x0,
};


/*---------------------
 *  GLYPH DESCRIPTION
 *--------------------*/

static const lv_font_fmt_txt_glyph_dsc_t glyph_dsc[] = {
    {.bitmap_index = 0, .adv_w = 0, .box_w = 0, .box_h = 0, .ofs_x = 0, .ofs_y = 0} /* id = 0 reserved */,
    {.bitmap_index = 0, .adv_w = 240, .box_w = 15, .box_h = 18, .ofs_x = 0, .ofs_y = 0}
};

/*---------------------
 *  CHARACTER MAPPING
 *--------------------*/


/*Collect the unicode lists and glyph_id offsets*/
static const lv_font_fmt_txt_cmap_t cmaps[] =
{
    {
        .range_start = 49, .range_length = 1, .glyph_id_start = 1,
        .unicode_list = NULL, .glyph_id_ofs_list = NULL, .list_length = 0, .type = LV_FONT_FMT_TXT_CMAP_FORMAT0_TINY
    }
};



/*--------------------
 *  ALL CUSTOM DATA
 *--------------------*/

#if LVGL_VERSION_MAJOR == 8
/*Store all the custom data of the font*/
static  lv_font_fmt_txt_glyph_cache_t cache;
#endif

#if LVGL_VERSION_MAJOR >= 8
static const lv_font_fmt_txt_dsc_t font_dsc = {
#else
static lv_font_fmt_txt_dsc_t font_dsc = {
#endif
    .glyph_bitmap = glyph_bitmap,
    .glyph_dsc = glyph_dsc,
    .cmaps = cmaps,
    .kern_dsc = NULL,
    .kern_scale = 0,
    .cmap_num = 1,
    .bpp = 4,
    .kern_classes = 0,
    .bitmap_format = 0,
#if LVGL_VERSION_MAJOR == 8
    .cache = &cache
#endif
};



/*-----------------
 *  PUBLIC FONT
 *----------------*/

/*Initialize a public general font descriptor*/
#if LVGL_VERSION_MAJOR >= 8
const lv_font_t font_scheme_18 = {
#else
lv_font_t font_scheme_18 = {
#endif
    .get_glyph_dsc = lv_font_get_glyph_dsc_fmt_txt,    /*Function pointer to get glyph's data*/
    .get_glyph_bitmap = lv_font_get_bitmap_fmt_txt,    /*Function pointer to get glyph's bitmap*/
    .line_height = 18,          /*The maximum line height required by the font*/
    .base_line = 0,             /*Baseline measured from the bottom of the line*/
#if !(LVGL_VERSION_MAJOR == 6 && LVGL_VERSION_MINOR == 0)
    .subpx = LV_FONT_SUBPX_NONE,
#endif
#if LV_VERSION_CHECK(7, 4, 0) || LVGL_VERSION_MAJOR >= 8
    .underline_position = 0,
    .underline_thickness = 0,
#endif
    .dsc = &font_dsc,          /*The custom font data. Will be accessed by `get_glyph_bitmap/dsc` */
#if LV_VERSION_CHECK(8, 2, 0) || LVGL_VERSION_MAJOR >= 9
    .fallback = NULL,
#endif
    .user_data = NULL,
};



#endif /*#if FONT_SCHEME_18*/

