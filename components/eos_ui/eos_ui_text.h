/* The texts of the screen interface. The language is chosen when building (CONFIG_EOS_LANGUAGE_*, or
 * `EOS_LANG=fr tools/build.sh ...`). A text that the language file does not define stays in English.
 * They are constants, so that screens can be declared with them in static data.
 * To add a language: lang/xx.h, a choice in components/eos_core/Kconfig, configs/lang_xx.defaults. */
#pragma once
#include "sdkconfig.h"

#if CONFIG_EOS_LANGUAGE_FR
#include "lang/fr.h"
#endif
#include "lang/en.h"
