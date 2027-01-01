#include "eos_calc.h"

#include <ctype.h>
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

/* ---- Value ---- */

#define MAX_DEPTH 8         /* brackets in brackets: each takes some of the stack */

typedef struct {
    const char *next;
    int depth;
    eos_calc_result_t result;
} parser_t;

static double read_sum(parser_t *p);

static double fail(parser_t *p, eos_calc_result_t result)
{
    if (p->result == EOS_CALC_OK) p->result = result;
    return 0;
}

static double read_operand(parser_t *p)
{
    bool negative = false;
    for (; *p->next == '-'; p->next++) negative = !negative;
    double value;
    if (*p->next == '(') {
        if (++p->depth > MAX_DEPTH) return fail(p, EOS_CALC_ERROR);
        p->next++;
        value = read_sum(p);
        if (*p->next == ')') p->next++;
        else if (*p->next) return fail(p, EOS_CALC_ERROR);
        p->depth--;
    } else if (isdigit((unsigned char)*p->next) || *p->next == '.') {
        char *end;
        value = strtod(p->next, &end);
        if (end == p->next) return fail(p, EOS_CALC_INCOMPLETE);       /* a point alone */
        p->next = end;
    } else {
        return fail(p, *p->next ? EOS_CALC_ERROR : EOS_CALC_INCOMPLETE);
    }
    return negative ? -value : value;
}

/* @param[out] percent true for a percentage alone */
static double read_product(parser_t *p, bool *percent)
{
    double value = read_operand(p);
    *percent = false;
    while (p->result == EOS_CALC_OK) {
        const char c = *p->next;
        if (c == '%') {
            p->next++;
            value /= 100;
            *percent = true;
            continue;
        }
        if (c == '\0' || c == '+' || c == '-' || c == ')') break;
        if (c == '*' || c == '/') p->next++;        /* without a sign, as in 2(3+4), it is a product */
        double other = read_operand(p);
        for (; *p->next == '%'; p->next++) other /= 100;
        value = c == '/' ? value / other : value * other;
        *percent = false;
    }
    return value;
}

static double read_sum(parser_t *p)
{
    bool percent;
    double value = read_product(p, &percent);
    while (p->result == EOS_CALC_OK && (*p->next == '+' || *p->next == '-')) {
        const bool minus = *p->next++ == '-';
        double other = read_product(p, &percent);
        if (percent) other *= value;
        value = minus ? value - other : value + other;
    }
    return value;
}

eos_calc_result_t eos_calc_evaluate(const char *text, double *value)
{
    parser_t p = { .next = text };
    *value = read_sum(&p);
    if (p.result == EOS_CALC_OK && (*p.next || !isfinite(*value))) p.result = EOS_CALC_ERROR;
    return p.result;
}

void eos_calc_format(double value, char *out, size_t size)
{
    /* 12 digits hide the rounding of 0.1+0.2. No "-0". */
    snprintf(out, size, "%.12g", value == 0 ? 0 : value);
}

/* ---- Keys ---- */

static bool is_operator(char c) { return c && strchr("+-*/", c); }

/* After it, an operator makes sense */
static bool ends_operand(char c) { return isdigit((unsigned char)c) || c == '.' || c == ')' || c == '%'; }

static int open_brackets(const char *text)
{
    int count = 0;
    for (; *text; text++) count += *text == '(' ? 1 : *text == ')' ? -1 : 0;
    return count;
}

/* True when the text ends with a number that has a point or an exponent */
static bool has_point(const char *text)
{
    size_t i = strlen(text);
    while (i > 0 && isdigit((unsigned char)text[i - 1])) i--;
    return i > 0 && (text[i - 1] == '.' || (i > 1 && is_operator(text[i - 1]) && text[i - 2] == 'e'));
}

void eos_calc_type(eos_calc_t *calc, char key)
{
    char *text = calc->text;
    size_t length = strlen(text);
    if (calc->done && (isdigit((unsigned char)key) || key == '.' || key == '(' || key == 'b')) text[length = 0] = '\0';
    char last = length ? text[length - 1] : '\0';
    if (key == 'b') key = open_brackets(text) > 0 && ends_operand(last) ? ')' : '(';

    if (is_operator(key)) {
        /* It takes the place of the one before, but a number can be negative after * and / */
        const bool sign = key == '-' && (last == '\0' || last == '(' || last == '*' || last == '/');
        if (!sign) {
            while (length && is_operator(text[length - 1])) text[--length] = '\0';
            last = length ? text[length - 1] : '\0';
            if (!ends_operand(last)) return;
        }
    } else if (key == '%') {
        if (!ends_operand(last)) return;
    } else if (key == ')') {
        if (!ends_operand(last) || open_brackets(text) <= 0) return;
    } else if (key == '.') {
        if (has_point(text)) return;
    } else if (key != '(' && !isdigit((unsigned char)key)) {
        return;
    }
    if (length >= EOS_CALC_MAX) return;
    calc->done = false;
    text[length] = key;
    text[length + 1] = '\0';
}

void eos_calc_delete(eos_calc_t *calc)
{
    const size_t length = strlen(calc->text);
    if (calc->done) eos_calc_clear(calc);
    else if (length) calc->text[length - 1] = '\0';
}

void eos_calc_clear(eos_calc_t *calc) { *calc = (eos_calc_t){ 0 }; }

eos_calc_result_t eos_calc_equals(eos_calc_t *calc)
{
    double value;
    const eos_calc_result_t result = eos_calc_evaluate(calc->text, &value);
    if (result != EOS_CALC_OK) return result;
    eos_calc_format(value, calc->text, sizeof(calc->text));
    calc->done = true;
    return result;
}
