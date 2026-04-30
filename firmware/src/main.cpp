
// #ifdef TEST

#include "common.hpp"

// #include "Arduino.h"
#include "AccelStepper.hpp"
#include "MotorHandler.hpp"

#include "esp_log.h"
#include "esp_err.h"
#include "esp_check.h"
#include "esp_timer.h"
#include "driver/gpio.h"
#include "driver/spi_master.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "esp_task_wdt.h"

#include "SpiTester.hpp"
#include "WebServer.hpp"

static const char *TAG = "SplitFlap";

AccelStepper myStepper{};
MotorHandler motorHandler{myStepper};
WebServer webServer{(gpio_num_t)LED_BUILTIN};

static void motor_callback(void *arg)
{
    static_cast<MotorHandler *>(arg)->update();
}

extern "C" void app_main()
{
    gpio_set_direction((gpio_num_t)LED_BUILTIN, GPIO_MODE_OUTPUT);
    gpio_set_direction((gpio_num_t)SENSOR_PIN, GPIO_MODE_INPUT);

    myStepper.setMaxSpeed(CALIBRATING_SPEED);
    myStepper.setAcceleration(ACCELERATION);

    vTaskDelay(pdMS_TO_TICKS(1000));

    esp_timer_create_args_t timer_args = {
        .callback = &motor_callback,
        .arg = &motorHandler,
        .dispatch_method = esp_timer_dispatch_t{},
        .name = "motor_timer",
        .skip_unhandled_events = false,
    };
    esp_timer_handle_t motor_timer;
    esp_timer_create(&timer_args, &motor_timer);
    esp_timer_start_periodic(motor_timer, 200);

    SpiMaster dut = SpiMaster{
        SPI3_HOST,
        GPIO_NUM_23,
        GPIO_NUM_19,
        GPIO_NUM_18,
        GPIO_NUM_17,
        1000,
        true,
    };

    ESP_ERROR_CHECK(dut.init());
    // ESP_ERROR_CHECK(dut.seqWalkingOnes());
    // ESP_ERROR_CHECK(dut.runAll());
    // ESP_ERROR_CHECK(dut.seqRead());
    // ESP_ERROR_CHECK(dut.seqReadWrite());
    // ESP_ERROR_CHECK(dut.seqBuffRead());

    return;
}

// #endif
