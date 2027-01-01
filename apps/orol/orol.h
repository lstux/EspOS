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
#define SLICES 28               /* distances at which the ground is remembered, to hide what is behind it */

/* ---- land.c ---- */

typedef struct { float x, y, height, heading, pitch, roll; } view_t;

bool land_start(uint16_t *frame);
/** The picture that the next land_render() draws into */
void land_target(uint16_t *frame);
void land_end(void);
float land_height(float x, float y);
/** The kind of ground, LAND_... */
int land_kind(float x, float y);
enum { LAND_WATER, LAND_MEADOW, LAND_FOREST, LAND_DARK_FOREST, LAND_ROCK, LAND_DARK_ROCK, LAND_SNOW, LAND_PATH };
/** The light and colours of a moment: 0 dawn, 1 day, 2 evening, 3 winter. Takes a fraction of a second */
void land_mood(int mood);
/** A colour of a thing at that distance, seen through the haze of the moment and in its light */
uint16_t land_tint(int r, int g, int b, float depth);
/** Draws the view, and remembers in g_hidden how high the ground goes at each of the distances */
void land_render(const view_t *view, float time);
extern int16_t g_hidden[SLICES][WIDTH];
/** @return what hides a thing at this distance, one height for each column */
const int16_t *land_hidden(float depth);
/** Where a point of the world is on the picture, y upwards. @return false behind the eye or too far */
bool land_project(const view_t *view, float x, float y, float height, float *sx, float *sy, float *depth);

/* ---- draw.c ---- */

typedef struct { float x, y; } point_t;         /* pixels, y upwards from the bottom */

void draw_to(uint16_t *frame);
/** A filled convex shape, its edges softened, cut below @a hidden when not NULL */
void draw_shape(const point_t *points, int count, uint16_t colour, const int16_t *hidden);
/** An upright rectangle, and a triangle standing on its base: quicker than draw_shape() */
void draw_rect(float left, float bottom, float width, float height, uint16_t colour, const int16_t *hidden);
void draw_peak(float x, float bottom, float half, float height, uint16_t colour, const int16_t *hidden);
/** An oval that lets see through, @a alpha of 32 */
void draw_glow(float x, float y, float rx, float ry, uint16_t colour, int alpha, const int16_t *hidden);
/** A ring, cut below @a hidden (one height for each column), or whole when NULL. @param alpha of 32 */
void draw_ring(float x, float y, float outer, float inner, uint16_t colour, int alpha, const int16_t *hidden);
/** Capitals, figures and a few signs. @param y the top, from the top of the picture @return the width */
int draw_text(int x, int y, int size, uint16_t colour, const char *text);
int text_width(int size, const char *text);
/** Darkens a rectangle, y from the top */
void draw_shade(int x, int y, int width, int height);

/* ---- scenery.c: trees, chalets, a castle and sheep ---- */

void scenery_start(void);
/** After land_render(), from the farthest. @param mood of land_mood() */
void scenery_draw(const view_t *view, int mood);

/* ---- eagle.c ---- */

/**
 * Orol seen from behind. @param bank radians, positive to the right @param beat of the wings, -1 to 1
 * @param sun -1 to 1: the side the light comes from, left to right
 */
void eagle_draw(float x, float y, float bank, float beat, float sun);
/** Where the ends of the wings are, after eagle_draw() */
void eagle_tips(point_t *left, point_t *right);
