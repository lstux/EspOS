#include "eos.h"
#include "eos_app_symbols.h"
#include "eos_gfx.h"
#include "eos_gpio.h"
#include "eos_http.h"
#include "eos_image.h"
#include "eos_input.h"
#include "eos_wifi.h"

#include "esp_elf.h"
#include "private/elf_symbol.h"
#include <math.h>
#include <stdio.h>
#include <string.h>
#include <strings.h>
#include <dirent.h>
#include <stdlib.h>
#include <sys/stat.h>
#include <time.h>
#include <unistd.h>
#include "esp_random.h"
#include "esp_timer.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"

/* Functions that the compiler calls by itself, for 64-bit integers and floating point. Their real types don't matter here. */
extern void __divdi3(void);
extern void __moddi3(void);
extern void __udivdi3(void);
extern void __umoddi3(void);
extern void __muldi3(void);
extern void __ashldi3(void);
extern void __ashrdi3(void);
extern void __lshrdi3(void);
extern void __adddf3(void);
extern void __subdf3(void);
extern void __muldf3(void);
extern void __eqdf2(void);
extern void __nedf2(void);
extern void __ledf2(void);
extern void __gedf2(void);
extern void __fixdfsi(void);
extern void __floatsidf(void);
extern void __floatdidf(void);
extern void __fixdfdi(void);
extern void __truncdfsf2(void);
extern void __extendsfdf2(void);
#if !__riscv_flen          /* the ESP32-P4 has instructions for these */
extern void __addsf3(void);
extern void __subsf3(void);
extern void __mulsf3(void);
#endif
extern void __divsf3(void);
extern void __floatdisf(void);
extern void __fixsfdi(void);

/* What an ELF app can call, besides elf_loader's own libc and ESP-IDF tables */
static const struct esp_elfsym s_symbols[] = {
    ESP_ELFSYM_EXPORT(eos_version),
    ESP_ELFSYM_EXPORT(eos_language),
    ESP_ELFSYM_EXPORT(eos_abi_supported),
    ESP_ELFSYM_EXPORT(eos_info),
    ESP_ELFSYM_EXPORT(eos_config_get),
    ESP_ELFSYM_EXPORT(eos_config_set),
    ESP_ELFSYM_EXPORT(eos_config_erase),
    ESP_ELFSYM_EXPORT(eos_fs_mounts),
    ESP_ELFSYM_EXPORT(eos_fs_usage),
    ESP_ELFSYM_EXPORT(eos_path_resolve),
    ESP_ELFSYM_EXPORT(eos_path_cwd),
    ESP_ELFSYM_EXPORT(eos_key_read),
    ESP_ELFSYM_EXPORT(eos_key_grab),
    ESP_ELFSYM_EXPORT(eos_key_name),
    ESP_ELFSYM_EXPORT(eos_gamepad_state),
    ESP_ELFSYM_EXPORT(eos_touch_read),
    ESP_ELFSYM_EXPORT(eos_touch_read_second),
    ESP_ELFSYM_EXPORT(eos_gpio_count),
    ESP_ELFSYM_EXPORT(eos_gpio_get),
    ESP_ELFSYM_EXPORT(eos_gpio_input),
    ESP_ELFSYM_EXPORT(eos_gpio_write),
    ESP_ELFSYM_EXPORT(eos_gpio_pwm),
    ESP_ELFSYM_EXPORT(eos_gpio_release),
    ESP_ELFSYM_EXPORT(eos_gfx_begin),
    ESP_ELFSYM_EXPORT(eos_gfx_end),
    ESP_ELFSYM_EXPORT(eos_gfx_width),
    ESP_ELFSYM_EXPORT(eos_gfx_height),
    ESP_ELFSYM_EXPORT(eos_gfx_fill),
    ESP_ELFSYM_EXPORT(eos_gfx_rect),
    ESP_ELFSYM_EXPORT(eos_gfx_line),
    ESP_ELFSYM_EXPORT(eos_gfx_circle),
    ESP_ELFSYM_EXPORT(eos_gfx_disc),
    ESP_ELFSYM_EXPORT(eos_gfx_text),
    ESP_ELFSYM_EXPORT(eos_gfx_text_width),
    ESP_ELFSYM_EXPORT(eos_gfx_text_height),
    ESP_ELFSYM_EXPORT(eos_gfx_bitmap),
    ESP_ELFSYM_EXPORT(eos_gfx_frame),
    ESP_ELFSYM_EXPORT(eos_jpeg_decode),
    ESP_ELFSYM_EXPORT(eos_http_get),
    ESP_ELFSYM_EXPORT(eos_http_download),
    ESP_ELFSYM_EXPORT(eos_wifi_start),
    ESP_ELFSYM_EXPORT(eos_wifi_status),
    ESP_ELFSYM_EXPORT(esp_timer_get_time),
    ESP_ELFSYM_EXPORT(esp_err_to_name),
    ESP_ELFSYM_EXPORT(vTaskDelay),
    ESP_ELFSYM_EXPORT(ulTaskGenericNotifyTake),
    ESP_ELFSYM_EXPORT(uxTaskPriorityGet),
    ESP_ELFSYM_EXPORT(vTaskDelete),
    ESP_ELFSYM_EXPORT(xTaskCreatePinnedToCore),
    ESP_ELFSYM_EXPORT(xTaskGenericNotify),
    ESP_ELFSYM_EXPORT(xTaskGetCurrentTaskHandle),
    ESP_ELFSYM_EXPORT(esp_random),
    ESP_ELFSYM_EXPORT(snprintf),
    ESP_ELFSYM_EXPORT(vsnprintf),
    ESP_ELFSYM_EXPORT(sscanf),
    ESP_ELFSYM_EXPORT(memmove),
    ESP_ELFSYM_EXPORT(memcmp),
    ESP_ELFSYM_EXPORT(strncmp),
    ESP_ELFSYM_EXPORT(strlcpy),
    ESP_ELFSYM_EXPORT(strcpy),
    ESP_ELFSYM_EXPORT(strcat),
    ESP_ELFSYM_EXPORT(strdup),
    ESP_ELFSYM_EXPORT(strstr),
    ESP_ELFSYM_EXPORT(strcasecmp),
    ESP_ELFSYM_EXPORT(strncasecmp),
    ESP_ELFSYM_EXPORT(atoi),
    ESP_ELFSYM_EXPORT(qsort),
    ESP_ELFSYM_EXPORT(time),
    ESP_ELFSYM_EXPORT(localtime_r),
    ESP_ELFSYM_EXPORT(fopen),
    ESP_ELFSYM_EXPORT(fclose),
    ESP_ELFSYM_EXPORT(fread),
    ESP_ELFSYM_EXPORT(fgets),
    ESP_ELFSYM_EXPORT(fseek),
    ESP_ELFSYM_EXPORT(ftell),
    ESP_ELFSYM_EXPORT(fflush),
    ESP_ELFSYM_EXPORT(ferror),
    ESP_ELFSYM_EXPORT(stat),
    ESP_ELFSYM_EXPORT(mkdir),
    ESP_ELFSYM_EXPORT(rename),
    ESP_ELFSYM_EXPORT(unlink),
    ESP_ELFSYM_EXPORT(rmdir),
    ESP_ELFSYM_EXPORT(opendir),
    ESP_ELFSYM_EXPORT(readdir),
    ESP_ELFSYM_EXPORT(closedir),
    ESP_ELFSYM_EXPORT(__divdi3),
    ESP_ELFSYM_EXPORT(__moddi3),
    ESP_ELFSYM_EXPORT(__udivdi3),
    ESP_ELFSYM_EXPORT(__umoddi3),
    ESP_ELFSYM_EXPORT(__muldi3),
    ESP_ELFSYM_EXPORT(__ashldi3),
    ESP_ELFSYM_EXPORT(__ashrdi3),
    ESP_ELFSYM_EXPORT(__lshrdi3),
    ESP_ELFSYM_EXPORT(__adddf3),
    ESP_ELFSYM_EXPORT(__subdf3),
    ESP_ELFSYM_EXPORT(__muldf3),
    ESP_ELFSYM_EXPORT(__eqdf2),
    ESP_ELFSYM_EXPORT(__nedf2),
    ESP_ELFSYM_EXPORT(__ledf2),
    ESP_ELFSYM_EXPORT(__gedf2),
    ESP_ELFSYM_EXPORT(__fixdfsi),
    ESP_ELFSYM_EXPORT(__floatsidf),
    ESP_ELFSYM_EXPORT(__floatdidf),
    ESP_ELFSYM_EXPORT(__fixdfdi),
    ESP_ELFSYM_EXPORT(__truncdfsf2),
    ESP_ELFSYM_EXPORT(__extendsfdf2),
#if !__riscv_flen          /* the ESP32-P4 has instructions for these */
    ESP_ELFSYM_EXPORT(__addsf3),
    ESP_ELFSYM_EXPORT(__subsf3),
    ESP_ELFSYM_EXPORT(__mulsf3),
#endif
    ESP_ELFSYM_EXPORT(__divsf3),
    ESP_ELFSYM_EXPORT(__floatdisf),
    ESP_ELFSYM_EXPORT(__fixsfdi),
    ESP_ELFSYM_EXPORT(sinf),
    ESP_ELFSYM_EXPORT(cosf),
    ESP_ELFSYM_EXPORT(atan2f),
    ESP_ELFSYM_EXPORT(sqrtf),
    ESP_ELFSYM_EXPORT(powf),
    ESP_ELFSYM_END
};

int eos_app_symbols_register(void) { return esp_elf_register_symbol(s_symbols); }
