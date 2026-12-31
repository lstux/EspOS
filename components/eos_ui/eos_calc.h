/* The calculation of the calculator: its text, what each key does to it, and its value. Without the interface, for the tests. */
#pragma once
#include <stdbool.h>
#include <stddef.h>

#define EOS_CALC_MAX 64

typedef struct {
    char text[EOS_CALC_MAX + 1];    /* digits . + - * / % ( ) */
    bool done;                      /* the text is a result: a digit starts again, an operator goes on with it */
} eos_calc_t;

typedef enum { EOS_CALC_OK, EOS_CALC_INCOMPLETE, EOS_CALC_ERROR } eos_calc_result_t;

/** Missing closing brackets are added. A percentage after + or - is one of what comes before: 50+10% is 55. */
eos_calc_result_t eos_calc_evaluate(const char *text, double *value);
/** @param out at least 24 bytes */
void eos_calc_format(double value, char *out, size_t size);
/** Adds one of the characters above, where it makes sense. 'b' is the bracket that fits, opening or closing. */
void eos_calc_type(eos_calc_t *calc, char key);
void eos_calc_delete(eos_calc_t *calc);
void eos_calc_clear(eos_calc_t *calc);
/** Puts the result in place of the text. When it has none, the text stays. */
eos_calc_result_t eos_calc_equals(eos_calc_t *calc);
