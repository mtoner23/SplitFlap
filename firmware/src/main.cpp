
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

static std::vector<MotorHandler> theMotorHandlers = {
    {0, HOME_OFFSETS[0]},
    // {1, HOME_OFFSETS[1]},
};

static WebServer webServer{LED_BUILTIN};
static SpiMaster theSpi(true);
static DisplayDriver theDisplayDriver{theSpi, theMotorHandlers};

extern "C" void app_main()
{
    ESP_LOGI("main", "Reset reason: %d", (int)esp_reset_reason());
    gpio_set_direction((gpio_num_t)LED_BUILTIN, GPIO_MODE_OUTPUT);

    theSpi.init();
    theDisplayDriver.clearDisplay();

    for (auto motor : theMotorHandlers)
        motor.init();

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

    // vTaskDelay(portMAX_DELAY); // block forever to keep app main alive

    return;
}