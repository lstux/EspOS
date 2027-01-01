/* Orol: what the parts of the game share. The picture is stored by columns, each from the bottom up (eos_gfx_frame). */
#pragma once

#include <stdbool.h>
#include <stdint.h>

#define WIDTH 512
#define HEIGHT 300
#define MAP 512                 /* cells a side, which wrap round */
#define MASK (MAP - 1)
#define FOCAL (WIDTH * 0.62f)           /* pixels for a width equal to the distance */
#define FOCAL_UP (FOCAL * 0.55f / 1)    /* heights are flatter than widths */
#define MARKS 4                 /* things placed in the landscape at a time */

/* ---- land.c ---- */

typedef struct { float x, y, height, heading, pitch, roll; } view_t;

bool land_start(uint16_t *frame);
void land_end(void);
float land_height(float x, float y);
/**
 * Draws the view. @param depths of the things to be placed, from the nearest: g_hidden then tells, for each and each
 * column, how high the ground in front of it goes
 */
void land_render(const view_t *view, const float *depths, int count);
extern int16_t g_hidden[MARKS][WIDTH];

/* ---- draw.c ---- */

typedef struct { float x, y; } point_t;         /* pixels, y upwards from the bottom */

void draw_to(uint16_t *frame);
/** A filled convex shape, its edges softened */
void draw_shape(const point_t *points, int count, uint16_t colour);
/** A ring, cut below @a hidden (one height for each column), or whole when NULL */
void draw_ring(float x, float y, float outer, float inner, uint16_t colour, const int16_t *hidden);
/** Capitals, figures and a few signs. @param y the top, from the top of the picture @return the width */
int draw_text(int x, int y, int size, uint16_t colour, const char *text);
int text_width(int size, const char *text);
/** Darkens a rectangle, y from the top */
void draw_shade(int x, int y, int width, int height);

/* ---- eagle.c ---- */

/** Orol seen from behind. @param bank radians, positive to the right @param beat of the wings, -1 to 1 */
void eagle_draw(float x, float y, float bank, float beat);
