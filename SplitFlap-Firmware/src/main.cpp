
// #ifdef TEST

#include "common.hpp"

// #include "Arduino.h"
#include "AccelStepper.hpp"

#include "esp_log.h"
#include "esp_err.h"
#include "esp_check.h"
#include "esp_timer.h"
#include "driver/gpio.h"
#include "driver/spi_master.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "esp_task_wdt.h"

#include <cstdlib>
#include <string>
#include <algorithm>

#include "SpiTester.hpp"

#define LED_BUILTIN 2

static const char *TAG = "SplitFlap";

AccelStepper myStepper(AccelStepper::FULL4WIRE, MOTOR1, MOTOR3, MOTOR2, MOTOR4);

enum class State : uint8_t
{
    Idle,
    Running,
    Error,
    Calibrating,
};

// unsigned long theTime = 0;
unsigned long currTime = 0;
unsigned long prevTime = 0;
bool ledState = true;
State currState = State::Error;
bool foundHome = false;

char currDisplay = ' ';
char currIndex = 0;
bool foundTrigger = false;

const std::string DISPLAY_STRING = "QP";

bool isSensorTrue()
{
    // return analogRead(SENSOR_PIN) < 4000;
    return !gpio_get_level((gpio_num_t)SENSOR_PIN);
}

bool calibrate()
{

    if (currTime - prevTime > 200)
    {
        prevTime = currTime;
        ESP_LOGI(TAG, "Calibrating: Pos %ld", myStepper.currentPosition());
    }

    if (myStepper.distanceToGo() == 0)
    {
        if (myStepper.currentPosition() == 0)
        {
            ledState = false;
            return true;
        }
        else
        {
            ESP_LOGI(TAG, "NEVER FOUND HOME PANIC!!!");
            return true;
        }
    }

    if (isSensorTrue() && !foundHome)
    {
        ESP_LOGI(TAG, "HOME FOUND");
        ledState = true;
        foundHome = true;
        foundTrigger = true;
        myStepper.setCurrentPosition(HOME_OFFSET);
        myStepper.moveTo(0);
    }

    gpio_set_level((gpio_num_t)LED_BUILTIN, ledState ? 1 : 0);
    return false;
}

char getNextDisplay()
{
    char disp = DISPLAY_STRING[currIndex];
    if (currIndex + 1 >= (int)DISPLAY_STRING.length())
    {
        // currIndex = 0;
    }
    else
    {
        currIndex += 1;
    }
    return disp;
}

void goToCalibrating()
{
    prevTime = currTime;
    foundHome = false;
    foundTrigger = false;
    currState = State::Calibrating;
    myStepper.setMaxSpeed(CALIBRATING_SPEED);
    myStepper.moveTo(-1 * STEPS_PER_CYCLE * 10);
}

long getNextLocation(long aCurrLocation, char aDestChar)
{
    auto aFound = std::find(FLAPS_ARRAY.begin(), FLAPS_ARRAY.end(), aDestChar);
    if (aFound == FLAPS_ARRAY.end())
    {
        ESP_LOGE(TAG, "Error could not find char '%c' in FLAPS_ARRAY", aDestChar);
    }
    float myNextIndex = aFound - FLAPS_ARRAY.begin();
    float myDestLocPrecise = (float)myNextIndex * -STEPS_PER_FLAP;
    long nextLoc = (long)myDestLocPrecise;
    return nextLoc;
};

static void motor_callback(void *arg)
{

    // esp_task_wdt_reset();
    // vTaskDelay(10 / portTICK_PERIOD_MS);

    myStepper.run();
    currTime = (unsigned long)(esp_timer_get_time() / 1000);
    switch (currState)
    {
    case State::Error:
    {
        if (currTime - prevTime > 1000) // wait
        {
            // ESP_LOGI(TAG, "Begin Calibrating");
            goToCalibrating();
        }
        break;
    }
    case State::Calibrating:
    {
        if (calibrate())
        {
            prevTime = currTime;
            myStepper.setMaxSpeed(RUNNING_SPEED);
            currState = State::Idle;
            currDisplay = ' ';
            currIndex = 0;
            ESP_LOGI(TAG, "Going to Idle");
        }
        break;
    }
    case State::Idle:
    {
        if (currIndex >= DISPLAY_STRING.length())
        {
            // Done stay in idle
        }
        else if (currTime - prevTime > 1000) // wait per character
        {
            prevTime = currTime;
            auto nextDisp = getNextDisplay();
            long currLoc = myStepper.currentPosition();
            if (currLoc < -STEPS_PER_CYCLE)
            {
                currLoc = currLoc % STEPS_PER_CYCLE;
                ESP_LOGI(TAG, "Resetting current position: %ld", currLoc);
                myStepper.setCurrentPosition(currLoc);
            }
            auto nextLoc = getNextLocation(myStepper.currentPosition(), nextDisp);
            if (nextLoc > currLoc)
            {
                nextLoc -= STEPS_PER_CYCLE;
            }
            ESP_LOGI(TAG, "CurrPos: %ld, NextPos: %ld, NextChar: %c",
                     myStepper.currentPosition(), nextLoc, nextDisp);
            ESP_LOGI(TAG, "Moving relative: %ld", nextLoc - currLoc);
            myStepper.move(nextLoc - currLoc);
            currState = State::Running;
            ESP_LOGI(TAG, "Going to Running");
        }
        break;
    }
    case State::Running:
    {
        if (myStepper.distanceToGo() == 0)
        {
            currDisplay = FLAPS_ARRAY[currIndex];
            currState = State::Idle;
            ESP_LOGI(TAG, "Going to Idle");
            prevTime = currTime;
        }
        else
        {
            const int SENSOR_MARGIN = 8;
            const int SENSOR_WIDTH = 40;
            int myPos = int(myStepper.currentPosition());

            // Phase in [0, STEPS_PER_CYCLE): steps elapsed since the last expected
            // home trigger. The trigger fires when position = HOME_OFFSET - n*STEPS_PER_CYCLE,
            // so phase == 0 means exactly at the trigger point.
            int phase = (HOME_OFFSET - myPos) % STEPS_PER_CYCLE;
            if (phase < 0)
                phase += STEPS_PER_CYCLE;

            bool nearTrigger = phase < SENSOR_MARGIN || phase > STEPS_PER_CYCLE - SENSOR_MARGIN;
            bool inSensorWindow = phase <= SENSOR_WIDTH;
            bool beyondWindow = phase > SENSOR_WIDTH;

            if (isSensorTrue())
            {
                if (nearTrigger)
                {
                    // Expected: sensor fired within the calibrated trigger window.
                    foundTrigger = true;
                    // ESP_LOGI(TAG, "Home confirmed: pos %d, phase %d", myPos, phase);
                }
                else if (inSensorWindow)
                {
                    // Continue
                }
                else
                {
                    // Sensor fired far from the expected trigger point — something is wrong.
                    ESP_LOGI(TAG, "Unexpected home: pos %d, phase %d", myPos, phase);
                    currIndex = DISPLAY_STRING.length();
                    goToCalibrating();
                }
            }
            else
            {
                if (nearTrigger)
                {
                    // Inside the expected window but sensor not yet seen
                    // ESP_LOGI(TAG, "Looking for home, not found: pos %d, phase %d", myPos, phase);
                    foundTrigger = false;
                }
                else if (beyondWindow && !foundTrigger)
                {
                    // Just exited the trigger window without the sensor firing — missed trigger.
                    // ESP_LOGI(TAG, "Missed home trigger: pos %d, phase %d", myPos, phase);
                    currIndex = DISPLAY_STRING.length();
                    goToCalibrating();
                }
            }
        }
        break;
    }
    default:
    {
        currState = State::Error;
        ESP_LOGI(TAG, "Going to ERROR!!");
        break;
    }
    }
}

extern "C" void app_main()
{
    gpio_set_direction((gpio_num_t)LED_BUILTIN, GPIO_MODE_OUTPUT);
    gpio_set_direction((gpio_num_t)SENSOR_PIN, GPIO_MODE_INPUT);

    myStepper.setMaxSpeed(CALIBRATING_SPEED);
    myStepper.setAcceleration(ACCELERATION);
    // myStepper.setSpeed();

    vTaskDelay(pdMS_TO_TICKS(1000));

    currTime = (unsigned long)(esp_timer_get_time() / 1000);
    prevTime = currTime;

    esp_timer_create_args_t timer_args = {
        .callback = &motor_callback,
        .arg = NULL,
        .dispatch_method = esp_timer_dispatch_t{},
        .name = "motor_timer",
        .skip_unhandled_events = false,
    };
    esp_timer_handle_t motor_timer;
    esp_timer_create(&timer_args, &motor_timer);
    // esp_timer_start_periodic(motor_timer, 200);

    SpiTester dut = SpiTester{
        SPI2_HOST,
        GPIO_NUM_23,
        GPIO_NUM_19,
        GPIO_NUM_18,
        GPIO_NUM_5,
        1000,
        true,
    };

    ESP_ERROR_CHECK(dut.init());
    ESP_ERROR_CHECK(dut.seqWalkingOnes());

    return;
}

// #endif
