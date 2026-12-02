#pragma once

#include <cstdint>
#include <array>
#include <string>

#include "driver/gpio.h"

constexpr gpio_num_t MOTOR1 = GPIO_NUM_27;
constexpr gpio_num_t MOTOR2 = GPIO_NUM_25;
constexpr gpio_num_t MOTOR3 = GPIO_NUM_33;
constexpr gpio_num_t MOTOR4 = GPIO_NUM_32;
constexpr std::array<gpio_num_t, 4> MOTOR_PINS = {MOTOR1, MOTOR3, MOTOR2, MOTOR4};

constexpr gpio_num_t LED_BUILTIN = GPIO_NUM_2;

constexpr uint8_t SENSOR_PIN = 22;

static constexpr bool ENABLE_WEB_SERVER = false;
static constexpr bool ENABLE_DRIVE_DISPLAY = true;

static const std::string displayString = "TEST";
static const uint32_t LETTER_DELAY_MS = 1000;

constexpr int NUM_FLAPS = 45;
constexpr int STEPS_PER_CYCLE = 2048;
constexpr float STEPS_PER_FLAP = float(STEPS_PER_CYCLE) / float(NUM_FLAPS); // (~45.5)

constexpr int NUM_DIGITS = 1;
constexpr std::array<int, NUM_DIGITS> HOME_OFFSETS = {55};

constexpr uint32_t CALIBRATING_SPEED = 300;
constexpr uint32_t RUNNING_SPEED = 600;
constexpr uint32_t ACCELERATION = 500;

constexpr std::array<char, NUM_FLAPS> FLAPS_ARRAY = {
    ' ',
    'A',
    'B',
    'C',
    'D',
    'E',
    'F',
    'G',
    'H',
    'I',
    'J',
    'K',
    'L',
    'M',
    'N',
    'O',
    'P',
    'Q',
    'R',
    'S',
    'T',
    'U',
    'V',
    'W',
    'X',
    'Y',
    'Z',
    '$',
    '&',
    '#',
    '0',
    '1',
    '2',
    '3',
    '4',
    '5',
    '6',
    '7',
    '8',
    '9',
    ':',
    '.',
    '-',
    '?',
    '!',
};
