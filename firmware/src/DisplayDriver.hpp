#pragma once

#include "common.hpp"
#include "SpiMaster.hpp"
#include "MotorHandler.hpp"

#include "esp_timer.h"
#include <vector>

class DisplayDriver
{
public:
    DisplayDriver(SpiMaster &aSpi, std::vector<MotorHandler> aMotors)
        : theSpi(aSpi), theMotors(std::move(aMotors)) {}

    static void tick(void *aArg)
    {
        static_cast<DisplayDriver *>(aArg)->update();
    }

    esp_err_t clearDisplay()
    {
        std::vector<uint8_t> tx(theMotors.size(), 0x00);
        std::vector<uint8_t> rx(theMotors.size(), 0x00);
        return theSpi.transferBuffer(tx.data(), rx.data(), theMotors.size() * 8);
    }

private:
    SpiMaster &theSpi;
    std::vector<MotorHandler> theMotors;
    size_t theCurrIndex = 0;
    unsigned long theIdleSince = 0;
    static constexpr const char *TAG = "DisplayDriver";
    size_t ticks = 0;

    void update()
    {
        unsigned long currTime = (unsigned long)(esp_timer_get_time() / 1000);

        bool anyCalibrating = false;
        bool anyRunning = false;
        for (auto motor : theMotors)
        {
            switch (motor.getState())
            {
            case MotorHandler::State::Calibrating:
                anyCalibrating = true;
                break;
            case MotorHandler::State::Running:
                anyRunning = true;
                break;
            case MotorHandler::State::Idle:
                break;
            }
        }

        MotorHandler::State effectiveState =
            anyCalibrating ? MotorHandler::State::Calibrating : anyRunning ? MotorHandler::State::Running
                                                                           : MotorHandler::State::Idle;

        switch (effectiveState)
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

            if (theCurrIndex < displayString.length() &&
                theCurrIndex < theMotors.size() &&
                currTime - theIdleSince > LETTER_DELAY_MS)
            {
                for (size_t i = 0; i < theMotors.size(); ++i)
                {
                    size_t charIdx = theCurrIndex + i;
                    if (charIdx >= displayString.length())
                        break;
                    ESP_LOGI(TAG, "Motor[%d] -> '%c'", i, displayString[charIdx]);
                    theMotors.at(i).setNextDisplay(displayString[charIdx]);
                }
                theCurrIndex += theMotors.size();
            }
            break;
        }
        }

        std::vector<uint8_t> txBuf(theMotors.size());
        std::vector<uint8_t> rxBuf(theMotors.size(), 0);

        for (size_t i = 0; i < theMotors.size(); ++i)
        {
            uint8_t pins = theMotors[i].update();
            txBuf[i] = createTx(pins);
        }

        // ESP_LOGI(TAG, "Sending 0: %x", txBuf[0]);
        // ESP_LOGI(TAG, "Sending 1: %x", txBuf[1]);

        theSpi.transferBuffer(txBuf.data(), rxBuf.data(), theMotors.size() * 8);

        if (ticks == 1000)
        {
            ESP_LOGI(TAG, "Reading 0: %x", rxBuf[0]);
            ESP_LOGI(TAG, "Reading 1: %x", rxBuf[1]);
            ticks = 0;
        }
        ticks++;

        for (size_t i = 0; i < theMotors.size(); ++i)
            theMotors[i]
                .setSensorValue(!(rxBuf[i] & 0x01));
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
