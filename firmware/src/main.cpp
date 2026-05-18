
#include "common.hpp"

#include "esp_log.h"
#include "esp_err.h"
#include "esp_check.h"
#include "esp_timer.h"
#include "driver/gpio.h"
#include "driver/spi_master.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "esp_task_wdt.h"

#include "SpiMaster.hpp"
#include "WebServer.hpp"
#include "AccelStepper.hpp"
#include "MotorHandler.hpp"
#include "DisplayDriver.hpp"

static MotorHandler theMotorHandler{0, HOME_OFFSET};
static WebServer webServer{LED_BUILTIN};
static SpiMaster theSpi(true);
static DisplayDriver theDisplayDriver{theSpi, theMotorHandler};

extern "C" void app_main()
{

    ESP_LOGI("main", "Reset reason: %d", (int)esp_reset_reason());
    gpio_set_direction((gpio_num_t)LED_BUILTIN, GPIO_MODE_OUTPUT);
    gpio_set_direction((gpio_num_t)SENSOR_PIN, GPIO_MODE_INPUT);

    gpio_reset_pin(MOTOR1);
    gpio_reset_pin(MOTOR2);
    gpio_reset_pin(MOTOR3);
    gpio_reset_pin(MOTOR4);

    gpio_set_direction(MOTOR1, GPIO_MODE_OUTPUT);
    gpio_set_direction(MOTOR2, GPIO_MODE_OUTPUT);
    gpio_set_direction(MOTOR3, GPIO_MODE_OUTPUT);
    gpio_set_direction(MOTOR4, GPIO_MODE_OUTPUT);

    vTaskDelay(pdMS_TO_TICKS(1000));

    theSpi.init();
    theDisplayDriver.clearDisplay();

    theMotorHandler.init();

    if (ENABLE_WEB_SERVER)
    {
        webServer.start();
    }

    esp_timer_create_args_t timer_args = {
        .callback = &DisplayDriver::tick,
        .arg = &theDisplayDriver,
        .dispatch_method = esp_timer_dispatch_t{},
        .name = "display_timer",
        .skip_unhandled_events = false,
    };
    esp_timer_handle_t display_timer;
    esp_timer_create(&timer_args, &display_timer);

    if (ENABLE_DRIVE_DISPLAY)
    {
        esp_timer_start_periodic(display_timer, 200);
    }

    // ESP_ERROR_CHECK(busDriver.init());

    // vTaskDelay(portMAX_DELAY); // block forever to keep app main alive

    return;
}