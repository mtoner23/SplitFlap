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

    esp_err_t clearDisplay()
    {
        uint8_t dummyRx = 0;
        return theSpi.transferByte(0x00, dummyRx); // change to buffer for multiple
    }

private:
    SpiMaster &theSpi;
    MotorHandler &theMotor;
    uint32_t theCurrIndex = 0;
    unsigned long theIdleSince = 0;
    uint8_t theValue = 0x01;
    static constexpr const char *TAG = "DisplayDriver";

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

            if (theCurrIndex < displayString.length() && currTime - theIdleSince > LETTER_DELAY_MS)
            {
                ESP_LOGI(TAG, "Crrindx: %x, length %x", theCurrIndex, displayString.length());
                theMotor.setNextDisplay(displayString[theCurrIndex]);
                theCurrIndex++;
            }
            break;
        }
        }

        uint8_t pins = theMotor.update();
        pins = createTx(pins);

        // if (theCurrIndex < displayString.length())
        // {
        // }
        // else
        // {
        //     // ESP_LOGI(TAG, "Done");
        //     pins = 0b00000000;
        // }

        uint8_t sensorRx = 0;
        // ESP_LOGI("Display", "pins : %x", pins);
        theSpi.transferByte(pins, sensorRx);
        // ESP_LOGI(TAG, "Sensor Read: %x", sensorRx);
        theMotor.setSensorValue(!(sensorRx & 0x01));
    }

    uint8_t createTx(uint8_t pins)
    {                                                 // transform 4 bit pins output to 8 bit driving tx value
        uint8_t x = ((pins >> 1) ^ (pins >> 2)) & 1u; // swap bits 2/3
        pins ^= (x << 1) | (x << 2);
        pins = ~pins;
        pins &= 0b00001111; // zero top bits to turn off led
        pins |= 0b10000000;
        return pins;
    }
};
