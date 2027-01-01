/*
 * Playback through the ES8311 codec: its control is on the I2C bus, and the samples go through an I2S port whose MCLK
 * is 256 times the rate. The amplifier behind it is switched by the board's "speaker" pin.
 * The registers and their order are those of Espressif's esp_codec_dev driver for this chip (Apache-2.0).
 */
#include "eos_audio.h"
#include "eos.h"
#include "eos_board.h"

#include <stdio.h>
#include <stdlib.h>
#include "driver/gpio.h"
#include "driver/i2c_master.h"
#include "driver/i2s_std.h"
#include "esp_log.h"
#include "freertos/FreeRTOS.h"
#include "freertos/semphr.h"

#define TAG "eos_audio"
#define CODEC_ADDRESS 0x18
#define I2C_TIMEOUT_MS 50
#define DEFAULT_VOLUME 60
#define VOLUME_KEY "volume"

enum {
    REG_RESET = 0x00, REG_CLK1 = 0x01, REG_CLK2 = 0x02, REG_CLK3 = 0x03, REG_CLK4 = 0x04, REG_CLK5 = 0x05, REG_CLK6 = 0x06,
    REG_CLK7 = 0x07, REG_CLK8 = 0x08, REG_SDPIN = 0x09, REG_SDPOUT = 0x0A, REG_SYS0B = 0x0B, REG_SYS0C = 0x0C, REG_SYS0D = 0x0D,
    REG_SYS0E = 0x0E, REG_SYS10 = 0x10, REG_SYS11 = 0x11, REG_SYS12 = 0x12, REG_SYS13 = 0x13, REG_SYS14 = 0x14, REG_ADC15 = 0x15,
    REG_ADC16 = 0x16, REG_ADC17 = 0x17, REG_ADC1B = 0x1B, REG_ADC1C = 0x1C, REG_DAC31 = 0x31, REG_DAC32 = 0x32, REG_DAC37 = 0x37,
    REG_GPIO44 = 0x44, REG_GP45 = 0x45, REG_ID1 = 0xFD, REG_ID2 = 0xFE,
};

/* Rate, then what the clock manager needs when MCLK is 256 times the rate: the DAC oversampling is 0x20 up to 16 kHz, 0x10 above */
static const struct { uint32_t rate; uint8_t dac_osr; } s_rates[] = {
    { 8000, 0x20 }, { 11025, 0x20 }, { 12000, 0x20 }, { 16000, 0x20 },
    { 22050, 0x10 }, { 24000, 0x10 }, { 32000, 0x10 }, { 44100, 0x10 }, { 48000, 0x10 },
};

static i2s_chan_handle_t s_tx;
static i2c_master_dev_handle_t s_codec;
static SemaphoreHandle_t s_lock;
static uint32_t s_rate;
static int s_volume = -1;

bool eos_audio_present(void) { return eos_board()->audio.codec; }

/* ---- Codec ---- */

static esp_err_t write_reg(uint8_t reg, uint8_t value)
{
    const uint8_t data[] = { reg, value };
    return i2c_master_transmit(s_codec, data, sizeof(data), I2C_TIMEOUT_MS);
}

static esp_err_t read_reg(uint8_t reg, uint8_t *value)
{
    return i2c_master_transmit_receive(s_codec, &reg, 1, value, 1, I2C_TIMEOUT_MS);
}

static esp_err_t update_reg(uint8_t reg, uint8_t keep, uint8_t set)
{
    uint8_t value;
    esp_err_t err = read_reg(reg, &value);
    return err != ESP_OK ? err : write_reg(reg, (value & keep) | set);
}

static esp_err_t codec_attach(void)
{
    if (s_codec) return ESP_OK;
    i2c_master_bus_handle_t bus;
    esp_err_t err = eos_board_i2c(&bus);
    if (err != ESP_OK) return err;
    const i2c_device_config_t config = { .dev_addr_length = I2C_ADDR_BIT_LEN_7, .device_address = CODEC_ADDRESS, .scl_speed_hz = 100000 };
    err = i2c_master_bus_add_device(bus, &config, &s_codec);
    if (err != ESP_OK) return err;
    uint8_t id1 = 0, id2 = 0;
    if (read_reg(REG_ID1, &id1) != ESP_OK || read_reg(REG_ID2, &id2) != ESP_OK) {
        i2c_master_bus_rm_device(s_codec);
        s_codec = NULL;
        return ESP_ERR_NOT_FOUND;
    }
    ESP_LOGI(TAG, "ES8311 found, chip id %02x%02x", id1, id2);
    return ESP_OK;
}

/* 0 to 100 %: the chip goes from -95.5 dB to +32 dB by 0.5 dB, and 0xBF is 0 dB, the most that is kept clean */
static uint8_t volume_register(int percent)
{
    if (percent <= 0) return 0;
    const int db_tenths = -500 * (100 - percent) / 100;                 /* 1 % is about -50 dB, 100 % is 0 dB */
    return (uint8_t)(0xBF + db_tenths / 5);
}

static esp_err_t codec_volume(int percent)
{
    esp_err_t err = update_reg(REG_DAC31, 0x9F, percent <= 0 ? 0x60 : 0x00);       /* mute bits */
    return err != ESP_OK ? err : write_reg(REG_DAC32, volume_register(percent));
}

static esp_err_t codec_start(uint32_t rate, uint8_t dac_osr)
{
    esp_err_t err = ESP_OK;
    /* Reset, slave mode, MCLK from the pin */
    err |= write_reg(REG_CLK1, 0x30);
    err |= write_reg(REG_CLK2, 0x00);
    err |= write_reg(REG_CLK3, 0x10);
    err |= write_reg(REG_ADC16, 0x24);
    err |= write_reg(REG_CLK4, 0x10);
    err |= write_reg(REG_CLK5, 0x00);
    err |= write_reg(REG_SYS0B, 0x00);
    err |= write_reg(REG_SYS0C, 0x00);
    err |= write_reg(REG_SYS10, 0x1F);
    err |= write_reg(REG_SYS11, 0x7F);
    err |= write_reg(REG_RESET, 0x80);
    err |= update_reg(REG_RESET, 0xBF, 0x00);
    err |= write_reg(REG_CLK1, 0x3F);
    err |= update_reg(REG_CLK6, ~0x20, 0x00);
    err |= write_reg(REG_SYS13, 0x10);
    err |= write_reg(REG_ADC1B, 0x0A);
    err |= write_reg(REG_ADC1C, 0x6A);
    err |= write_reg(REG_GPIO44, 0x50);
    /* I2S format, 16 bits */
    err |= update_reg(REG_SDPIN, 0xFC, 0x00);
    err |= update_reg(REG_SDPOUT, 0xFC, 0x00);
    err |= update_reg(REG_SDPIN, 0xFF, 0x0C);
    err |= update_reg(REG_SDPOUT, 0xFF, 0x0C);
    /* The clocks for MCLK = 256 * rate: no pre-divider, no multiplier, a bit clock of 4 * 64 */
    err |= update_reg(REG_CLK2, 0x07, 0x00);
    err |= write_reg(REG_CLK5, 0x00);
    err |= update_reg(REG_CLK3, 0x80, 0x10);
    err |= update_reg(REG_CLK4, 0x80, dac_osr);
    err |= update_reg(REG_CLK7, 0xC0, 0x00);
    err |= write_reg(REG_CLK8, 0xFF);
    err |= update_reg(REG_CLK6, 0xE0, 0x03);
    /* Start: the DAC on, the ADC off */
    err |= write_reg(REG_RESET, 0x80);
    err |= write_reg(REG_CLK1, 0x3F);
    err |= update_reg(REG_SDPIN, 0xBF, 0x00);
    err |= update_reg(REG_SDPOUT, 0xFF, 0x40);
    err |= write_reg(REG_ADC17, 0xBF);
    err |= write_reg(REG_SYS0E, 0x02);
    err |= write_reg(REG_SYS12, 0x00);
    err |= write_reg(REG_SYS14, 0x1A);
    err |= write_reg(REG_SYS0D, 0x01);
    err |= write_reg(REG_ADC15, 0x40);
    err |= write_reg(REG_DAC37, 0x18);         /* the DAC volume moves by small steps: no click when muting */
    err |= write_reg(REG_GP45, 0x00);
    (void)rate;
    return err == ESP_OK ? ESP_OK : ESP_FAIL;
}

static void codec_stop(void)
{
    if (!s_codec) return;
    write_reg(REG_DAC32, 0x00);
    write_reg(REG_ADC17, 0x00);
    write_reg(REG_SYS0E, 0xFF);
    write_reg(REG_SYS12, 0x02);
    write_reg(REG_SYS14, 0x00);
    write_reg(REG_SYS0D, 0xFA);
    write_reg(REG_ADC15, 0x00);
    write_reg(REG_CLK2, 0x10);
    write_reg(REG_RESET, 0x00);
    write_reg(REG_RESET, 0x1F);
    write_reg(REG_CLK1, 0x30);
    write_reg(REG_CLK1, 0x00);
    write_reg(REG_GP45, 0x00);
    write_reg(REG_SYS0D, 0xFC);
    write_reg(REG_CLK2, 0x00);
}

/* ---- Volume ---- */

int eos_audio_volume(void)
{
    if (s_volume < 0) {
        char text[8];
        s_volume = DEFAULT_VOLUME;
        if (eos_config_get(VOLUME_KEY, text, sizeof(text)) == ESP_OK) {
            const int value = atoi(text);
            if (value >= 0 && value <= 100) s_volume = value;
        }
    }
    return s_volume;
}

static esp_err_t apply_volume(int percent)
{
    s_volume = percent < 0 ? 0 : percent > 100 ? 100 : percent;
    esp_err_t err = ESP_OK;
    if (s_lock) xSemaphoreTake(s_lock, portMAX_DELAY);
    if (s_rate) {
        err = codec_volume(s_volume);
        if (eos_board()->speaker >= 0) gpio_set_level(eos_board()->speaker, s_volume > 0);
    }
    if (s_lock) xSemaphoreGive(s_lock);
    return err;
}

void eos_audio_preview_volume(int percent) { apply_volume(percent); }

esp_err_t eos_audio_set_volume(int percent)
{
    const esp_err_t err = apply_volume(percent);
    char text[8];
    snprintf(text, sizeof(text), "%d", s_volume);
    eos_config_set(VOLUME_KEY, text);
    return err;
}

/* ---- Playback ---- */

static void lock(void)
{
    if (!s_lock) s_lock = xSemaphoreCreateMutex();
    xSemaphoreTake(s_lock, portMAX_DELAY);
}

uint32_t eos_audio_rate(void) { return s_rate; }

static void close_locked(void)
{
    if (!s_rate) return;
    /* Quiet first, then the amplifier, then the codec: each of them clicks when cut in the middle of a sound */
    codec_volume(0);
    vTaskDelay(pdMS_TO_TICKS(50));
    if (eos_board()->speaker >= 0) gpio_set_level(eos_board()->speaker, 0);
    vTaskDelay(pdMS_TO_TICKS(20));
    codec_stop();
    i2s_channel_disable(s_tx);
    i2s_del_channel(s_tx);
    s_tx = NULL;
    s_rate = 0;
}

void eos_audio_close(void)
{
    lock();
    close_locked();
    xSemaphoreGive(s_lock);
}

esp_err_t eos_audio_open(uint32_t rate)
{
    const eos_board_t *board = eos_board();
    if (!board->audio.codec) return ESP_ERR_NOT_SUPPORTED;
    int entry = -1;
    for (size_t i = 0; i < sizeof(s_rates) / sizeof(s_rates[0]); i++) {
        if (s_rates[i].rate == rate) entry = (int)i;
    }
    if (entry < 0) return ESP_ERR_NOT_SUPPORTED;

    lock();
    esp_err_t err = ESP_OK;
    if (s_rate == rate) goto done;
    close_locked();
    err = codec_attach();
    if (err != ESP_OK) goto done;

    i2s_chan_config_t channel = I2S_CHANNEL_DEFAULT_CONFIG(I2S_NUM_AUTO, I2S_ROLE_MASTER);
    channel.auto_clear_after_cb = true;        /* silence, not the last samples, when the player is late */
    channel.dma_desc_num = 6;
    channel.dma_frame_num = 240;
    err = i2s_new_channel(&channel, &s_tx, NULL);
    if (err != ESP_OK) goto done;
    i2s_std_config_t config = {
        .clk_cfg = I2S_STD_CLK_DEFAULT_CONFIG(rate),
        .slot_cfg = I2S_STD_PHILIPS_SLOT_DEFAULT_CONFIG(I2S_DATA_BIT_WIDTH_16BIT, I2S_SLOT_MODE_STEREO),
        .gpio_cfg = { .mclk = board->audio.mclk, .bclk = board->audio.bclk, .ws = board->audio.ws, .dout = board->audio.dout, .din = I2S_GPIO_UNUSED },
    };
    config.clk_cfg.mclk_multiple = I2S_MCLK_MULTIPLE_256;
    err = i2s_channel_init_std_mode(s_tx, &config);
    if (err == ESP_OK) err = i2s_channel_enable(s_tx);
    if (err != ESP_OK) {
        i2s_del_channel(s_tx);
        s_tx = NULL;
        goto done;
    }
    /* The codec needs MCLK to take its settings */
    vTaskDelay(pdMS_TO_TICKS(10));
    err = codec_start(rate, s_rates[entry].dac_osr);
    if (err == ESP_OK) err = codec_volume(0);
    if (err != ESP_OK) {
        i2s_channel_disable(s_tx);
        i2s_del_channel(s_tx);
        s_tx = NULL;
        goto done;
    }
    s_rate = rate;
    /* The amplifier comes on while the DAC is muted and its output steady, then the volume comes up */
    vTaskDelay(pdMS_TO_TICKS(20));
    if (board->speaker >= 0) gpio_set_level(board->speaker, eos_audio_volume() > 0);       /* off, not even a click */
    vTaskDelay(pdMS_TO_TICKS(50));
    err = codec_volume(eos_audio_volume());
done:
    xSemaphoreGive(s_lock);
    return err;
}

esp_err_t eos_audio_write(const int16_t *stereo, size_t frames, uint32_t timeout_ms)
{
    if (!s_rate) return ESP_ERR_INVALID_STATE;
    size_t written = 0;
    const esp_err_t err = i2s_channel_write(s_tx, stereo, frames * 2 * sizeof(int16_t), &written, timeout_ms);
    return err == ESP_ERR_TIMEOUT ? ESP_ERR_TIMEOUT : err;
}
