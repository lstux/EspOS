/* For boards without a display, so that the same apps can be loaded there */
#include "eos_gfx.h"

esp_err_t eos_gfx_begin(void) { return ESP_ERR_NOT_SUPPORTED; }
void eos_gfx_end(void) {}
int eos_gfx_width(void) { return 0; }
int eos_gfx_height(void) { return 0; }
void eos_gfx_fill(int x, int y, int width, int height, eos_color_t color) {}
void eos_gfx_rect(int x, int y, int width, int height, eos_color_t color) {}
void eos_gfx_line(int x0, int y0, int x1, int y1, eos_color_t color) {}
void eos_gfx_circle(int x, int y, int radius, eos_color_t color) {}
void eos_gfx_disc(int x, int y, int radius, eos_color_t color) {}
int eos_gfx_text(int x, int y, const char *text, eos_font_t font, eos_color_t color, eos_color_t background) { return 0; }
int eos_gfx_text_width(const char *text, eos_font_t font) { return 0; }
int eos_gfx_text_height(eos_font_t font) { return 0; }
void eos_gfx_bitmap(int x, int y, int width, int height, const eos_color_t *pixels) {}
esp_err_t eos_gfx_frame(const eos_color_t *pixels, int columns, int rows) { return ESP_ERR_NOT_SUPPORTED; }
