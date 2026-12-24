/* Draws known shapes for test_qemu.py, waits for a key, and ends without giving the display back */
#include "eos_app.h"
#include "eos_gfx.h"
#include "eos_input.h"

#define RED EOS_RGB(255, 0, 0)
#define GREEN EOS_RGB(0, 255, 0)
#define BLUE EOS_RGB(0, 0, 255)

static int drawing_main(int argc, char **argv)
{
    static eos_color_t image[8 * 4];
    if (eos_gfx_begin() != ESP_OK) return 1;
    eos_gfx_fill(-10, -10, 1000, 1000, BLUE);
    eos_gfx_fill(-5, -5, 15, 15, RED);              /* leaves 10 x 10 pixels */
    eos_gfx_rect(20, 20, 50, 30, GREEN);
    eos_gfx_line(100, 20, 160, 50, GREEN);
    eos_gfx_line(160, 60, 150, 100, RED);
    eos_gfx_circle(230, 60, 30, EOS_WHITE);
    eos_gfx_disc(230, 60, 15, RED);
    for (int i = 0; i < 32; i++) image[i] = i % 8 < 4 ? RED : GREEN;
    eos_gfx_bitmap(316, 100, 8, 4, image);          /* the right half is off the screen */
    eos_gfx_bitmap(40, 100, 8, 4, image);
    eos_gfx_text(20, 130, "Élève", EOS_FONT_BIG, EOS_WHITE, EOS_BLACK);
    int width = eos_gfx_text(20, 170, "Où ça ? À côté.", EOS_FONT_TEXT, EOS_BLACK, EOS_WHITE);
    printf("text %d %d\n", width, eos_gfx_text_width("Où ça ? À côté.", EOS_FONT_TEXT));
    eos_gfx_text(290, 200, "abcdefghij", EOS_FONT_MONO, EOS_WHITE, EOS_BLACK);
    eos_key_t key;
    eos_key_read(&key, 30000);
    return 0;
}

EOS_APP(drawing_main)
