#pragma once

#include <cstdint>
#include <cstdio>
#include <array>
#include <string_view>
#include <chrono>

#include "esp_log.h"
#include "esp_check.h"
#include "driver/spi_master.h"
#include "driver/gpio.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"

// ─────────────────────────────────────────────────────────────────────────────
//  SpiTester
//
//  Drop-in C++ class that wraps the ESP-IDF spi_master driver and drives a
//  set of diagnostic sequences useful for bring-up and manual probing.
//
//  Slow-step mode
//  ──────────────
//  Construct with step_ms > 0 to insert a pause (and a log line) between
//  every bus phase.  Typical values:
//    0        → full speed, minimal logging  (automated smoke-test)
//    500      → scope / logic-analyser speed
//    2000     → DMM / manual probe speed
//
//  Example
//  ───────
//    SpiTester tester(SPI2_HOST, GPIO_NUM_11, GPIO_NUM_13,
//                     GPIO_NUM_12, GPIO_NUM_10,
//                     /*step_ms=*/ 2000, /*verbose=*/ true);
//    tester.init();
//    tester.runAll();
//    tester.deinit();
// ─────────────────────────────────────────────────────────────────────────────

class SpiTester
{
public:
    // ── Construction ──────────────────────────────────────────────────────────
    SpiTester(spi_host_device_t host,
              gpio_num_t mosi,
              gpio_num_t miso,
              gpio_num_t clk,
              gpio_num_t cs,
              uint32_t step_ms = 0,
              bool verbose = false,
              int freq_hz = 1'000'000,
              uint8_t spi_mode = 0)
        : host_(host), mosi_(mosi), miso_(miso), clk_(clk), cs_(cs),
          step_ms_(step_ms), verbose_(verbose),
          freq_hz_(freq_hz), spi_mode_(spi_mode)
    {
    }

    // ── Lifecycle ─────────────────────────────────────────────────────────────
    esp_err_t init()
    {
        // uint32_t SPI_FLAGS = SPICOMMON_BUSFLAG_MASTER | SPICOMMON_BUSFLAG_NATIVE_PINS;
        uint32_t SPI_FLAGS = 0;
        spi_bus_config_t bus{
            .mosi_io_num = mosi_,
            .miso_io_num = miso_,
            .sclk_io_num = clk_,
            .quadwp_io_num = -1,
            .quadhd_io_num = -1,
            .data4_io_num = -1,
            .data5_io_num = -1,
            .data6_io_num = -1,
            .data7_io_num = -1,
            .data_io_default_level = 0,
            .max_transfer_sz = 64,
            .flags = SPI_FLAGS,
            .isr_cpu_id = ESP_INTR_CPU_AFFINITY_AUTO,
            .intr_flags = 0,
        };
        ESP_RETURN_ON_ERROR(
            spi_bus_initialize(host_, &bus, SPI_DMA_CH_AUTO),
            TAG, "Bus init failed");

        spi_device_interface_config_t dev{
            .command_bits = 0,
            .address_bits = 0,
            .dummy_bits = 0,
            .mode = spi_mode_,
            .clock_source = spi_clock_source_t{},
            .duty_cycle_pos = 0,
            .cs_ena_pretrans = 0,
            .cs_ena_posttrans = 0,
            .clock_speed_hz = freq_hz_,
            .input_delay_ns = 0, // POssible revisit
            .sample_point = SPI_SAMPLING_POINT_PHASE_0,
            .spics_io_num = cs_,
            .flags = SPI_FLAGS,
            .queue_size = 4,
            .pre_cb = NULL,
            .post_cb = NULL,
        };
        ESP_RETURN_ON_ERROR(
            spi_bus_add_device(host_, &dev, &handle_),
            TAG, "Add device failed");

        ESP_LOGI(TAG, "Initialised – host=%d MOSI=%d MISO=%d CLK=%d CS=%d "
                      "freq=%d mode=%d step_ms=%" PRIu32,
                 host_, mosi_, miso_, clk_, cs_,
                 freq_hz_, spi_mode_, step_ms_);
        return ESP_OK;
    }

    void deinit()
    {
        if (handle_)
        {
            spi_bus_remove_device(handle_);
            handle_ = nullptr;
        }
        spi_bus_free(host_);
        ESP_LOGI(TAG, "Bus released");
    }

    // ── Run all sequences ─────────────────────────────────────────────────────
    esp_err_t runAll()
    {
        ESP_LOGI(TAG, "════  SPI test suite START  ════");

        ESP_RETURN_ON_ERROR(seqWalkingOnes(), TAG, "walking-ones failed");
        ESP_RETURN_ON_ERROR(seqCheckerboard(), TAG, "checkerboard failed");
        ESP_RETURN_ON_ERROR(seqCounterRamp(0x00, 0x0F, 1), TAG, "ramp failed");
        ESP_RETURN_ON_ERROR(seqCsToggle(4), TAG, "CS-toggle failed");

        ESP_LOGI(TAG, "════  SPI test suite PASSED  ════");
        return ESP_OK;
    }

    // ── Individual sequences (public so callers can mix-and-match) ────────────

    /// Walking ones – sends 0x01, 0x02, 0x04 … 0x80.
    /// Each call puts exactly one MOSI bit high, letting you probe each line.
    esp_err_t seqWalkingOnes()
    {
        step("SEQ ▶ Walking-ones  (MOSI bit 0 → 7)");
        for (int b = 0; b < 8; b++)
        {
            uint8_t tx = static_cast<uint8_t>(1u << b);
            uint8_t rx{};
            char label[48];
            std::snprintf(label, sizeof(label),
                          "  bit %d  TX=0x%02X", b, tx);
            step(label);
            ESP_LOGI(TAG, "post step");
            ESP_RETURN_ON_ERROR(transfer(tx, rx), TAG, "transfer error");
            if (verbose_)
                ESP_LOGI(TAG, "         RX=0x%02X", rx);
        }
        return ESP_OK;
    }

    /// Checkerboard – alternates 0xAA / 0x55.
    /// Every other MOSI bit toggles each time; good for crosstalk checks.
    esp_err_t seqCheckerboard()
    {
        step("SEQ ▶ Checkerboard  (0xAA ↔ 0x55)");
        constexpr std::array<uint8_t, 2> pat{0xAA, 0x55};
        for (int i = 0; i < 4; i++)
        {
            uint8_t tx = pat[i & 1];
            uint8_t rx{};
            char label[48];
            std::snprintf(label, sizeof(label),
                          "  pass %d  TX=0x%02X", i, tx);
            step(label);
            ESP_RETURN_ON_ERROR(transfer(tx, rx), TAG, "transfer error");
            if (verbose_)
                ESP_LOGI(TAG, "          RX=0x%02X", rx);
        }
        return ESP_OK;
    }

    /// Counter ramp – increments from start to end in steps.
    /// Produces a staircase waveform on a scope.
    esp_err_t seqCounterRamp(uint8_t start, uint8_t end, uint8_t step_val = 1)
    {
        step("SEQ ▶ Counter ramp");
        for (uint8_t v = start;; v = static_cast<uint8_t>(v + step_val))
        {
            if (verbose_ || step_ms_)
            {
                char label[32];
                std::snprintf(label, sizeof(label), "  TX=0x%02X", v);
                step(label);
            }
            uint8_t rx{};
            ESP_RETURN_ON_ERROR(transfer(v, rx), TAG, "transfer error");
            if (verbose_)
                ESP_LOGI(TAG, "  RX=0x%02X", rx);
            if (v >= end)
                break;
            if (static_cast<uint8_t>(v + step_val) < v)
                break; // wrap guard
        }
        return ESP_OK;
    }

    /// CS-toggle stress – pulses CS N times with sentinel byte 0xA5.
    /// Lets you verify CS assert/de-assert timing on a scope.
    esp_err_t seqCsToggle(int count)
    {
        step("SEQ ▶ CS-toggle stress  (sentinel=0xA5)");
        constexpr uint8_t sentinel = 0xA5;
        for (int i = 0; i < count; i++)
        {
            char label[48];
            std::snprintf(label, sizeof(label),
                          "  toggle %d/%d", i + 1, count);
            step(label);
            uint8_t rx{};
            ESP_RETURN_ON_ERROR(transfer(sentinel, rx), TAG, "transfer error");
            if (verbose_)
                ESP_LOGI(TAG, "         RX=0x%02X", rx);
        }
        return ESP_OK;
    }

    // ── Runtime speed control ─────────────────────────────────────────────────
    void setStepMs(uint32_t ms) { step_ms_ = ms; }
    void setVerbose(bool v) { verbose_ = v; }

private:
    // ── Single-byte full-duplex transfer via spi_device_transmit ─────────────
    esp_err_t transfer(uint8_t tx_byte, uint8_t &rx_byte)
    {
        spi_transaction_t t{};
        t.length = 8; // bits
        t.tx_buffer = &tx_byte;
        t.rx_buffer = &rx_byte;
        spi_device_acquire_bus(handle_, portMAX_DELAY);
        esp_err_t return_code = spi_device_transmit(handle_, &t);
        if (return_code != ESP_OK)
        {
            return return_code;
        }
        spi_device_release_bus(handle_);
        return ESP_OK;
    }

    // ── Log a phase label and optionally pause ────────────────────────────────
    void step(std::string_view label)
    {
        ESP_LOGI(TAG, "%.*s", static_cast<int>(label.size()), label.data());
        if (step_ms_)
        {
            vTaskDelay(pdMS_TO_TICKS(step_ms_));
        }
    }

    // ── Members ───────────────────────────────────────────────────────────────
    spi_host_device_t host_;
    gpio_num_t mosi_, miso_, clk_, cs_;
    uint32_t step_ms_;
    bool verbose_;
    int freq_hz_;
    uint8_t spi_mode_;
    spi_device_handle_t handle_{nullptr};

    static constexpr const char *TAG = "SpiTester";
};
