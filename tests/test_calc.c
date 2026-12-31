/* Host test of the calculator. */
#include "eos_calc.h"

#include <stdio.h>
#include <string.h>

static int s_failed;

static void check(const char *what, const char *got, const char *expected)
{
    const int ok = strcmp(got, expected) == 0;
    printf("%s  %s: %s\n", ok ? "ok  " : "FAIL", what, got);
    if (!ok) printf("      expected %s\n", expected);
    s_failed += !ok;
}

static const char *value_of(const char *text)
{
    static char out[24];
    double value;
    switch (eos_calc_evaluate(text, &value)) {
        case EOS_CALC_OK: eos_calc_format(value, out, sizeof(out)); return out;
        case EOS_CALC_INCOMPLETE: return "incomplete";
        default: return "error";
    }
}

/* '=' for the result, '<' to delete, 'C' to clear */
static const char *typed(const char *keys)
{
    static eos_calc_t calc;
    eos_calc_clear(&calc);
    for (; *keys; keys++) {
        if (*keys == '=') eos_calc_equals(&calc);
        else if (*keys == '<') eos_calc_delete(&calc);
        else if (*keys == 'C') eos_calc_clear(&calc);
        else eos_calc_type(&calc, *keys);
    }
    return calc.text;
}

int main(void)
{
    static const char *const values[][2] = {
        { "2+3*4", "14" }, { "(2+3)*4", "20" }, { "10-4-3", "3" }, { "100/8/2", "6.25" }, { "0.1+0.2", "0.3" }, { "-5+2", "-3" },
        { "2*-3", "-6" }, { "2(3+4)", "14" }, { "(1+1)(2+2)", "8" }, { "(1+2", "3" }, { "((2+3)*(1+1", "10" }, { "1/3", "0.333333333333" },
        { "50+10%", "55" }, { "50-10%", "45" }, { "200*5%", "10" }, { "10%", "0.1" }, { "50+10%*2", "50.2" }, { "8/50%", "16" },
        { "1e+15+1", "1e+15" }, { "999999999*999999999", "9.99999998e+17" }, { "0*-1", "0" }, { ".5+5.", "5.5" },
        { "5/0", "error" }, { "0/0", "error" }, { "5+", "incomplete" }, { "", "incomplete" }, { "(", "incomplete" }, { ".", "incomplete" }, { "2+)", "error" },
        { "((((((((1))))))))", "1" }, { "(((((((((1)))))))))", "error" }, { "(1)+((((((((1))))))))", "2" },
    };
    for (size_t i = 0; i < sizeof(values) / sizeof(values[0]); i++) check(values[i][0], value_of(values[i][0]), values[i][1]);

    static const char *const keys[][2] = {
        { "12+3=", "15" }, { "12+3=*2=", "30" }, { "12+3=7", "7" }, { "12+3=<", "" }, { "5+-*3", "5*3" }, { "5*-3=", "-15" }, { "5*-+3", "5+3" },
        { "+*/5", "5" }, { "-5", "-5" }, { "1.2.3", "1.23" }, { "1.2+3.4", "1.2+3.4" }, { "b2+3b*4=", "20" }, { "2b3", "2(3" }, { "bb1bb", "((1))" },
        { "5)", "5" }, { "()", "(" }, { "(+5", "(5" }, { "%5%", "5%" }, { "5/0=", "5/0" }, { "5+=", "5+" }, { "123<<", "1" }, { "<", "" }, { "12C3", "3" },
        { "9999999999*9999999999=.5", ".5" }, { "9999999999*9999999999=+1", "9.999999998e+19+1" },
        { "1/0C2x", "2" }, { "1234567890123456789012345678901234567890123456789012345678901234567890", "1234567890123456789012345678901234567890123456789012345678901234" },
    };
    for (size_t i = 0; i < sizeof(keys) / sizeof(keys[0]); i++) check(keys[i][0], typed(keys[i][0]), keys[i][1]);
    printf("calc: %s\n", s_failed ? "FAILED" : "ok");
    return s_failed != 0;
}
