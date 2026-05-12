#pragma once

#include "common.hpp"
#include "SpiMaster.hpp"
#include "MotorHandler.hpp"

#include "esp_timer.h"

class DisplayDriver
{
public:
    DisplayDriver(SpiMaster &aSpi, MotorHandler &aMotor)
        : theSpi(aSpi), theMotor(aMotor) {}

    static void tick(void *aArg)
    {
        static_cast<DisplayDriver *>(aArg)->update();
    }

private:
    void update()
    {
        unsigned long currTime = (unsigned long)(esp_timer_get_time() / 1000);
        auto state = theMotor.getState();

        switch (state)
        {
        case MotorHandler::State::Calibrating:
            break;
        case MotorHandler::State::Running:
            theIdleSince = 0;
            break;
        case MotorHandler::State::Idle:
        {
            if (theIdleSince == 0)
                theIdleSince = currTime;

            if (theCurrIndex < (int)displayString.length() && currTime - theIdleSince > LETTER_DELAY_MS)
            {
                theMotor.setNextDisplay(displayString[theCurrIndex]);
                theCurrIndex++;
            }
            break;
        }
        }

        uint8_t pins = theMotor.update();
        uint8_t dummy_rx = 0;
        theSpi.transferByte(pins, dummy_rx);
    }

    SpiMaster &theSpi;
    MotorHandler &theMotor;
    int theCurrIndex = 0;
    unsigned long theIdleSince = 0;
};
