/*
 * Drawing for apps: shapes, text and images, straight to the display.
 *
 *     if (eos_gfx_begin() != ESP_OK) return 1;         // no display
 *     eos_gfx_fill(0, 0, eos_gfx_width(), eos_gfx_height(), EOS_BLACK);
 *     eos_gfx_text(10, 10, "Bonjour", EOS_FONT_BIG, EOS_WHITE, EOS_BLACK);
 *     eos_key_t key;
 *     while (eos_key_read(&key, 60000) && key != EOS_KEY_BACK) { ... }
 *     eos_gfx_end();
 *
 * What is outside the display is cut. There is no hidden copy of the screen, as it would not fit in RAM: to
 * avoid flicker, redraw only what changes. Only the task that called eos_gfx_begin() may draw.
 */
#pragma once

#include <stdint.h>
#include "esp_err.h"

#ifdef __cplusplus
extern "C" {
#endif

/** 16-bit colour: 5 bits of red, 6 of green, 5 of blue */
typedef uint16_t eos_color_t;
#define EOS_RGB(r, g, b) ((eos_color_t)(((r) & 0xF8) << 8 | ((g) & 0xFC) << 3 | (b) >> 3))
#define EOS_BLACK EOS_RGB(0, 0, 0)
#define EOS_WHITE EOS_RGB(255, 255, 255)

typedef enum {
    EOS_FONT_TEXT,              /* 14 pixels */
    EOS_FONT_BIG,               /* 28 pixels */
    EOS_FONT_MONO,              /* 10 pixels, all characters 6 wide */
} eos_font_t;

/**
 * Takes the whole display, and the keys, from the graphical interface. The content is left as it was.
 * @return ESP_ERR_NOT_SUPPORTED on a board without a display
 */
esp_err_t eos_gfx_begin(void);
/** Gives them back. Done by the system if the app forgets to. */
void eos_gfx_end(void);
int eos_gfx_width(void);
int eos_gfx_height(void);

void eos_gfx_fill(int x, int y, int width, int height, eos_color_t color);
/** An outline, one pixel wide */
void eos_gfx_rect(int x, int y, int width, int height, eos_color_t color);
void eos_gfx_line(int x0, int y0, int x1, int y1, eos_color_t color);
void eos_gfx_circle(int x, int y, int radius, eos_color_t color);
/** A filled circle */
void eos_gfx_disc(int x, int y, int radius, eos_color_t color);
/**
 * One line of UTF-8 text, French accents included, on a filled background.
 * @return the width in pixels
 */
int eos_gfx_text(int x, int y, const char *text, eos_font_t font, eos_color_t color, eos_color_t background);
int eos_gfx_text_width(const char *text, eos_font_t font);
int eos_gfx_text_height(eos_font_t font);
/** @param pixels width * height colours, row by row */
void eos_gfx_bitmap(int x, int y, int width, int height, const eos_color_t *pixels);
/**
 * For games, on the ESP32-P4 boards: a whole picture, made larger to fill the display by the pixel accelerator of
 * the chip. It is given column by column, each from the bottom up: pixels[x * rows + (rows - 1 - y)] is (x, y),
 * which is how a landscape is drawn from the ground to the sky. The width of the display has to be a whole number of
 * times @a columns, and its height of times @a rows.
 * It returns while the picture is still being read: leave it untouched until the next call has returned, or
 * eos_gfx_end(). A game keeps two pictures and draws one while the other is shown.
 * @return ESP_ERR_NOT_SUPPORTED on another chip or display, ESP_ERR_INVALID_SIZE when it can't fill it
 */
esp_err_t eos_gfx_frame(const eos_color_t *pixels, int columns, int rows);

#ifdef __cplusplus
}
#endif
