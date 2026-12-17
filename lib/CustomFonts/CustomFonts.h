#ifndef __CUSTOM_FONTS_H__
#define __CUSTOM_FONTS_H__

#include <lvgl.h>

#ifdef __cplusplus
extern "C" {
#endif

extern lv_font_t rm_font_12;
extern lv_font_t rm_font_16;
extern lv_font_t rm_font_22;
extern lv_font_t rm_font_24;
extern lv_font_t rm_font_48;
extern lv_font_t rm_icon_16;

/* UTF-8 encodings for U+E001 .. U+E005 */
#define RM_SYMBOL_UPLOAD    "\xEE\x80\x81"
#define RM_SYMBOL_DOWNLOAD  "\xEE\x80\x82"
#define RM_SYMBOL_MOON      "\xEE\x80\x83"
#define RM_SYMBOL_SUN       "\xEE\x80\x84"
#define RM_SYMBOL_WIFI      "\xEE\x80\x85"

#ifdef __cplusplus
}
#endif

#endif /* __CUSTOM_FONTS_H__ */
