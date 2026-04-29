#pragma once

#include "esp_timer.h"
#include "driver/gpio.h"
#include <cstdint>
#include <cmath>
#include <algorithm>

// ESP-IDF port of AccelStepper (FULL4WIRE mode only).
// Public API is identical to the original library.
// Arduino replacements:
//   micros()           -> esp_timer_get_time()   (returns microseconds as int64_t)
//   digitalWrite()     -> gpio_set_level()
//   pinMode(OUTPUT)    -> gpio_set_direction()
class AccelStepper
{
public:
    static constexpr uint8_t FULL4WIRE = 4;

    AccelStepper(uint8_t interface, uint8_t pin1, uint8_t pin2, uint8_t pin3, uint8_t pin4)
        : _currentPos(0), _targetPos(0), _speed(0.0f), _maxSpeed(0.0f),
          _acceleration(0.0f), _stepInterval(0), _lastStepTime(0),
          _n(0), _c0(0.0f), _cn(0.0f), _cmin(1.0f), _direction(1)
    {
        _pin[0] = pin1;
        _pin[1] = pin2;
        _pin[2] = pin3;
        _pin[3] = pin4;
        for (int i = 0; i < 4; i++)
        {
            gpio_set_direction((gpio_num_t)_pin[i], GPIO_MODE_OUTPUT);
            gpio_set_level((gpio_num_t)_pin[i], 0);
        }
    }

    void setMaxSpeed(float speed)
    {
        if (speed < 0.0f) speed = -speed;
        if (_maxSpeed != speed)
        {
            _maxSpeed = speed;
            _cmin = 1000000.0f / speed;
            if (_n > 0)
            {
                _n = (long)((_speed * _speed) / (2.0f * _acceleration));
                computeNewSpeed();
            }
        }
    }

    void setAcceleration(float acceleration)
    {
        if (acceleration == 0.0f) return;
        if (_acceleration != acceleration)
        {
            _n = (long)(_n * (_acceleration / acceleration));
            _c0 = 0.676f * sqrtf(2.0f / acceleration) * 1000000.0f;
            _acceleration = acceleration;
            computeNewSpeed();
        }
    }

    void moveTo(long absolute)
    {
        if (_targetPos != absolute)
        {
            _targetPos = absolute;
            computeNewSpeed();
        }
    }

    void move(long relative) { moveTo(_currentPos + relative); }

    bool run()
    {
        if (runSpeed()) computeNewSpeed();
        return _speed != 0.0f || distanceToGo() != 0;
    }

    long currentPosition() const { return _currentPos; }
    long distanceToGo() const { return _targetPos - _currentPos; }
    float speed() const { return _speed; }

    void setCurrentPosition(long position)
    {
        _targetPos = _currentPos = position;
        _n = 0;
        _stepInterval = 0;
        _speed = 0.0f;
    }

private:
    bool runSpeed()
    {
        if (!_stepInterval) return false;
        unsigned long now = (unsigned long)esp_timer_get_time();
        if (now - _lastStepTime >= _stepInterval)
        {
            _direction == 1 ? _currentPos++ : _currentPos--;
            step4(_currentPos);
            _lastStepTime = now;
            return true;
        }
        return false;
    }

    // Matches the original AccelStepper FULL4WIRE step sequence exactly.
    void step4(long step)
    {
        switch (step & 0x3)
        {
        case 0: setOutputPins(0b0101); break;
        case 1: setOutputPins(0b0110); break;
        case 2: setOutputPins(0b1010); break;
        case 3: setOutputPins(0b1001); break;
        }
    }

    void setOutputPins(uint8_t mask)
    {
        for (int i = 0; i < 4; i++)
            gpio_set_level((gpio_num_t)_pin[i], (mask >> i) & 1);
    }

    // Bazzi/Austin constant-acceleration algorithm — identical to AccelStepper source.
    float computeNewSpeed()
    {
        long distanceTo = distanceToGo();
        long stepsToStop = (long)((_speed * _speed) / (2.0f * _acceleration));

        if (distanceTo == 0 && stepsToStop <= 1)
        {
            _stepInterval = 0;
            _speed = 0.0f;
            _n = 0;
            return _speed;
        }

        if (distanceTo > 0)
        {
            if (_n > 0)
            {
                if (stepsToStop >= distanceTo || _direction == -1)
                    _n = -stepsToStop;
            }
            else if (_n < 0)
            {
                if (stepsToStop < distanceTo && _direction == 1)
                    _n = -stepsToStop;
            }
        }
        else if (distanceTo < 0)
        {
            if (_n > 0)
            {
                if (stepsToStop >= -distanceTo || _direction == 1)
                    _n = -stepsToStop;
            }
            else if (_n < 0)
            {
                if (stepsToStop < -distanceTo && _direction == -1)
                    _n = -stepsToStop;
            }
        }

        if (_n == 0)
        {
            _cn = _c0;
            _direction = (distanceTo > 0) ? 1 : -1;
        }
        else
        {
            _cn = _cn - ((2.0f * _cn) / ((4.0f * _n) + 1));
            _cn = std::max(_cn, _cmin);
        }
        _n++;
        _stepInterval = (unsigned long)fabsf(_cn);
        _speed = 1000000.0f / _cn;
        if (_direction == -1) _speed = -_speed;
        return _speed;
    }

    uint8_t _pin[4];
    long _currentPos;
    long _targetPos;
    float _speed;
    float _maxSpeed;
    float _acceleration;
    unsigned long _stepInterval;
    unsigned long _lastStepTime;
    long _n;
    float _c0;
    float _cn;
    float _cmin;
    int _direction;
};
