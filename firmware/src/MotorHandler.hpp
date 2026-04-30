#pragma once

#include "common.hpp"
#include "AccelStepper.hpp"
#include "driver/gpio.h"
#include "esp_log.h"
#include "esp_timer.h"

#include <string>
#include <algorithm>

#define LED_BUILTIN 2

class MotorHandler
{
public:
    MotorHandler(AccelStepper &stepper, int aHomeOffset) : myStepper(stepper), homeOffset(aHomeOffset) {}

    void update()
    {
        currTime = (unsigned long)(esp_timer_get_time() / 1000);
        switch (currState)
        {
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
                // Done, stay in idle
            }
            else if (currTime - prevTime > 1000)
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

                int phase = (homeOffset - myPos) % STEPS_PER_CYCLE;
                if (phase < 0)
                    phase += STEPS_PER_CYCLE;

                bool nearTrigger = phase < SENSOR_MARGIN || phase > STEPS_PER_CYCLE - SENSOR_MARGIN;
                bool inSensorWindow = phase <= SENSOR_WIDTH;
                bool beyondWindow = phase > SENSOR_WIDTH;

                if (isSensorTrue())
                {
                    if (nearTrigger)
                    {
                        foundTrigger = true;
                    }
                    else if (inSensorWindow)
                    {
                        // Do nothing
                    }
                    else
                    {
                        ESP_LOGI(TAG, "Unexpected home: pos %d, phase %d", myPos, phase);
                        currIndex = DISPLAY_STRING.length();
                        goToCalibrating();
                    }
                }
                else
                {
                    if (nearTrigger)
                    {
                        foundTrigger = false;
                    }
                    else if (beyondWindow && !foundTrigger)
                    {
                        ESP_LOGI(TAG, "Missed home trigger!: pos %d, phase %d", myPos, phase);
                        currIndex = DISPLAY_STRING.length();
                        goToCalibrating();
                    }
                }
            }
            break;
        }
        default:
        {
            goToCalibrating();
            break;
        }
        }

        myStepper.update();
    }

private:
    inline static const char *TAG = "MotorHandler";

    enum class State : uint8_t
    {
        Idle,
        Running,
        Calibrating,
    };

    const std::string DISPLAY_STRING = "REBEKAH";

    AccelStepper &myStepper;
    const int homeOffset;

    unsigned long currTime = 0;
    unsigned long prevTime = 0;
    bool ledState = true;
    State currState = State::Calibrating;
    bool foundHome = false;

    char currDisplay = ' ';
    char currIndex = 0;
    bool foundTrigger = false;

    bool isSensorTrue()
    {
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
            myStepper.setCurrentPosition(homeOffset);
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
    }
};
