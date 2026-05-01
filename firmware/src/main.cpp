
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

static constexpr bool ENABLE_WEB_SERVER = true;

static MotorHandler theMotorHandler{0, HOME_OFFSET};
static WebServer webServer{LED_BUILTIN};

static constexpr std::array<gpio_num_t, 4> MOTOR_PINS = {MOTOR1, MOTOR3, MOTOR2, MOTOR4};

static const std::string displayString = "MIKE";

void driveDisplay(void *)
{
    // ESP_LOGI("Main", "Test");
    static int currIndex = 0;
    static unsigned long idleSince = 0;

    unsigned long currTime = (unsigned long)(esp_timer_get_time() / 1000);
    auto state = theMotorHandler.getState();

    switch (state)
    {
    case MotorHandler::State::Calibrating:
        break;
    case MotorHandler::State::Running:
        idleSince = 0;
        break;
    case MotorHandler::State::Idle:
    {
        if (idleSince == 0)
            idleSince = currTime;

        if (currIndex < (int)displayString.length() && currTime - idleSince > 1000)
        {
            theMotorHandler.setNextDisplay(displayString[currIndex]);
            currIndex++;
        }
        break;
    }
    }

    uint8_t pins = theMotorHandler.update();
    // ESP_LOGI("Tick", "pins: 0x%4D", pins);
    for (int i = 0; i < 4; i++)
    {
        gpio_set_level(MOTOR_PINS.at(i), (pins >> i) & 1);
    }
}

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

    theMotorHandler.init();

    if (ENABLE_WEB_SERVER)
    {

        webServer.start();
    }

    esp_timer_create_args_t timer_args = {
        .callback = &driveDisplay,
        .arg = NULL,
        .dispatch_method = esp_timer_dispatch_t{},
        .name = "display_timer",
        .skip_unhandled_events = false,
    };
    esp_timer_handle_t display_timer;
    esp_timer_create(&timer_args, &display_timer);
    esp_timer_start_periodic(display_timer, 200);

    // SpiMaster busDriver = SpiMaster{
    //     1000,
    //     true,
    // };

    // ESP_ERROR_CHECK(busDriver.init());

    // vTaskDelay(portMAX_DELAY); // block forever to keep app main alive

    return;
}