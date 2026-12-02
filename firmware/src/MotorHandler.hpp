#pragma once

#include <cstdio>
#include "common.hpp"
#include "AccelStepper.hpp"
#include "driver/gpio.h"
#include "esp_log.h"
#include "esp_timer.h"

#include <string>
#include <algorithm>

const int SENSOR_MARGIN = 12;
const int SENSOR_WIDTH = 60;

struct motorHandlerResponse
{
    enum class handlerStatus
    {
        OK,
        ERROR
    };

    handlerStatus status;
    uint8_t pins : 4;

    motorHandlerResponse createOkMotorHandlerResponse(uint8_t pins)
    {
        return motorHandlerResponse{.status = handlerStatus::OK, .pins = pins};
    }
};

class MotorHandler
{
public:
    enum class State : uint8_t
    {
        Idle,
        Running,
        Calibrating,
    };

private:
    char TAG[20];

    const int theHomeOffset;
    AccelStepper theStepper;

    State currState = State::Calibrating;
    bool foundHome = false;
    bool foundTrigger = false;

    char currDisplay = ' ';
    char nextDisplay = ' ';

    bool theSensorValue = false;

public:
    MotorHandler(uint8_t idx, int aHomeOffset) : theHomeOffset(aHomeOffset),
                                                 theStepper(AccelStepper{})
    {
        snprintf(TAG, sizeof(TAG), "MotorHandler %d", idx);
        // TODO, possibly add sensor width here if its variable per module
        ESP_LOGI(TAG, "Idx: %d, Home Offset: %d", idx, aHomeOffset);
        theStepper.setMaxSpeed(CALIBRATING_SPEED);
        theStepper.setAcceleration(ACCELERATION);
    }

    void setNextDisplay(char aNext)
    {
        nextDisplay = aNext;
    }

    char getNextDisplay()
    {
        return nextDisplay;
    }

    State getState()
    {
        return currState;
    }

    uint8_t update()
    {
        switch (currState)
        {
        case State::Calibrating:
        {
            if (calibrate())
            {
                theStepper.setMaxSpeed(RUNNING_SPEED);
                currState = State::Idle;
                currDisplay = ' ';
                ESP_LOGI(TAG, "Going to Idle");
            }
            break;
        }
        case State::Idle:
        {
            if (getNextDisplay() != currDisplay)
            {
                long currLoc = theStepper.currentPosition();
                if (currLoc < -STEPS_PER_CYCLE)
                {
                    currLoc = currLoc % STEPS_PER_CYCLE;
                    theStepper.setCurrentPosition(currLoc);
                }
                auto nextLoc = getNextLocation(theStepper.currentPosition(), getNextDisplay());
                if (nextLoc > currLoc)
                {
                    nextLoc -= STEPS_PER_CYCLE;
                }
                ESP_LOGI(TAG, "CurrPos: %ld, NextPos: %ld, NextChar: %c",
                         theStepper.currentPosition(), nextLoc, getNextDisplay());
                ESP_LOGI(TAG, "Moving relative: %ld", nextLoc - currLoc);
                theStepper.move(nextLoc - currLoc);
                currState = State::Running;
                ESP_LOGI(TAG, "Going to Running");
            }
            break;
        }
        case State::Running:
        {
            if (theStepper.distanceToGo() == 0)
            {
                currDisplay = nextDisplay;
                currState = State::Idle;
                ESP_LOGI(TAG, "Done, Going to Idle");
            }
            else
            {
                int myPos = int(theStepper.currentPosition());

                int phase = (theHomeOffset - myPos) % STEPS_PER_CYCLE;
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

        if (currState == State::Idle)
        {
            // return theStepper.update();
            return 0b0000; // Disengage motor (possible source or miscalibration)
            // Having issues here. possibly from loose, drum/frame in my single unit...
        }
        else
        {

            return theStepper.update();
        }
    }

    void init()
    {
        goToCalibrating();
    }

    void setSensorValue(bool aValue)
    {
        theSensorValue = aValue;
    }

private:
    bool isSensorTrue()
    {
        return theSensorValue;
    }

    void goToCalibrating()
    {
        foundHome = false;
        foundTrigger = false;
        currState = State::Calibrating;
        ESP_LOGI(TAG, "Going to calibrating");
        theStepper.setMaxSpeed(CALIBRATING_SPEED);
        theStepper.moveTo(-1 * STEPS_PER_CYCLE * 10);
    }

    bool calibrate()
    {
        // ESP_LOGI(TAG, "cali: distance: %ld", theStepper.distanceToGo());
        if (theStepper.distanceToGo() == 0)
        {
            if (theStepper.currentPosition() == 0)
            {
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
            foundHome = true;
            foundTrigger = true;
            theStepper.setCurrentPosition(theHomeOffset);
            theStepper.moveTo(0);
        }

        return false;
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
