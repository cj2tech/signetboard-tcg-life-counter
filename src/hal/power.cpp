#ifdef ARDUINO
#include "power.h"
#include <Arduino.h>
#include <driver/gpio.h>
#include <esp_sleep.h>
#include <lvgl.h>
#include "audio.h"
#include "board_pins.h"
#include "esp_bsp.h"

static constexpr gpio_num_t BTN = (gpio_num_t)PIN_POWER_BTN;
static constexpr uint32_t SHORTEST_MS = 15;      // less is the contacts bouncing

static volatile uint8_t  s_missed = 0;           // reads that still have to report a finished press
static volatile uint32_t s_down_at = 0;

// Drawing can keep the LVGL task busy for longer than a quick press takes
static void IRAM_ATTR on_edge(void *)
{
    const uint32_t now = millis();
    if (!gpio_get_level(BTN)) s_down_at = now ? now : 1;
    else {
        if (s_down_at && now - s_down_at >= SHORTEST_MS) s_missed = 2;
        s_down_at = 0;
    }
}

void power_button_init()
{
    const gpio_config_t cfg = {
        .pin_bit_mask = 1ULL << BTN,
        .mode = GPIO_MODE_INPUT,
        .pull_up_en = GPIO_PULLUP_ENABLE,
        .pull_down_en = GPIO_PULLDOWN_DISABLE,
        .intr_type = GPIO_INTR_ANYEDGE,
    };
    gpio_config(&cfg);
    gpio_isr_handler_add(BTN, on_edge, nullptr);   // the service was installed with the display
}

bool power_button_down()
{
    if (!gpio_get_level(BTN)) { s_missed = 0; return true; }
    if (!s_missed) return false;
    s_missed = s_missed - 1;
    return true;
}

void power_touch(bool on) { bsp_touch_power(on); }

bool power_sleep()
{
    if (!gpio_get_level(BTN)) return true;

    // The panel must have the last picture before it sleeps: sending waits for
    // its frame signal, which stops then.
    lv_refr_now(nullptr);
    lv_disp_draw_buf_t *buf = lv_disp_get_default()->driver->draw_buf;
    for (int i = 0; i < 100 && buf->flushing; i++) vTaskDelay(pdMS_TO_TICKS(5));
    vTaskDelay(pdMS_TO_TICKS(30));
    audio_sleep(true);
    bsp_display_sleep(true);
    Serial.println("[power] sleeping");
    Serial.flush();

    // LVGL's clock must stand still: esp_timer would make up for every 2 ms of
    // the time asleep. It also pauses the turn timer.
    lvgl_port_stop();
    gpio_intr_disable(BTN);
    gpio_wakeup_enable(BTN, GPIO_INTR_LOW_LEVEL);
    esp_sleep_enable_gpio_wakeup();
    const esp_err_t err = esp_light_sleep_start();      // stays in here until the button is pressed
    esp_sleep_disable_wakeup_source(ESP_SLEEP_WAKEUP_GPIO);
    gpio_wakeup_disable(BTN);
    gpio_set_intr_type(BTN, GPIO_INTR_ANYEDGE);
    s_missed = 0;
    s_down_at = 0;
    gpio_intr_enable(BTN);
    lvgl_port_resume();

    bsp_display_sleep(false);
    audio_sleep(false);
    Serial.printf("[power] awake (%s)\n", esp_err_to_name(err));
    return err == ESP_OK;
}
#endif
