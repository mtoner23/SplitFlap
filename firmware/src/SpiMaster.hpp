#pragma once

#include <cstdint>
#include <cstdio>
#include <array>
#include <string_view>
#include <chrono>
#include <memory>

#include "esp_log.h"
#include "esp_check.h"
#include "driver/spi_master.h"
#include "driver/gpio.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"

// ─────────────────────────────────────────────────────────────────────────────
//  SpiMaster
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
//    SpiMaster tester(SPI2_HOST, GPIO_NUM_11, GPIO_NUM_13,
//                     GPIO_NUM_12, GPIO_NUM_10,
//                     /*step_ms=*/ 2000, /*verbose=*/ true);
//    tester.init();
//    tester.runAll();
//    tester.deinit();
// ─────────────────────────────────────────────────────────────────────────────

class SpiMaster
{

    spi_host_device_t host;
    gpio_num_t mosi;
    gpio_num_t miso;
    gpio_num_t clk;
    gpio_num_t cs;
    uint32_t step_ms;
    bool verbose;
    int freq_hz;
    uint8_t spi_mode;
    spi_device_handle_t handle{nullptr};

    static constexpr const char *TAG = "SpiMaster";

public:
    SpiMaster(spi_host_device_t aHost,
              gpio_num_t aMosi,
              gpio_num_t aMiso,
              gpio_num_t aClk,
              gpio_num_t aCs,
              uint32_t aStepMs = 0,
              bool aVerbose = false,
              int aFreq = 1000000,
              uint8_t aSpiMode = 0)
        : host(aHost), mosi(aMosi), miso(aMiso), clk(aClk), cs(aCs),
          step_ms(aStepMs), verbose(aVerbose),
          freq_hz(aFreq), spi_mode(aSpiMode)
    {
    }

    // ── Lifecycle ─────────────────────────────────────────────────────────────
    esp_err_t init()
    {
        uint32_t SPI_BUS_FLAGS = SPICOMMON_BUSFLAG_MASTER | SPICOMMON_BUSFLAG_NATIVE_PINS;

        spi_bus_config_t bus{
            .mosi_io_num = mosi,
            .miso_io_num = miso,
            .sclk_io_num = clk,
            .quadwp_io_num = -1,
            .quadhd_io_num = -1,
            .data4_io_num = -1,
            .data5_io_num = -1,
            .data6_io_num = -1,
            .data7_io_num = -1,
            .data_io_default_level = 0,
            .max_transfer_sz = 64,
            .flags = SPI_BUS_FLAGS,
            .isr_cpu_id = ESP_INTR_CPU_AFFINITY_AUTO,
            .intr_flags = 0,
        };
        ESP_RETURN_ON_ERROR(
            spi_bus_initialize(host, &bus, SPI_DMA_CH_AUTO),
            TAG, "Bus init failed");

        // uint32_t SPI_DEVICE_FLAGS = SPI_DEVICE_TXBIT_LSBFIRST;

        spi_device_interface_config_t dev{
            .command_bits = 0,
            .address_bits = 0,
            .dummy_bits = 0,
            .mode = spi_mode,
            .clock_source = spi_clock_source_t{},
            .duty_cycle_pos = 0,
            .cs_ena_pretrans = 0,
            .cs_ena_posttrans = 0,
            .clock_speed_hz = freq_hz,
            .input_delay_ns = 0, // Possible revisit if problems
            .sample_point = SPI_SAMPLING_POINT_PHASE_0,
            .spics_io_num = -1, // Using manual CS pin control
            .flags = 0,
            .queue_size = 4,
            .pre_cb = NULL,
            .post_cb = NULL,
        };

        gpio_set_direction(cs, GPIO_MODE_OUTPUT);
        gpio_set_level(cs, 1);

        ESP_RETURN_ON_ERROR(
            spi_bus_add_device(host, &dev, &handle),
            TAG, "Add device failed");

        ESP_LOGI(TAG, "Initialized – host=%d MOSI=%d MISO=%d CLK=%d CS=%d "
                      "freq=%d mode=%d step_ms=%" PRIu32,
                 host, mosi, miso, clk, cs,
                 freq_hz, spi_mode, step_ms);
        return ESP_OK;
    }

    void deinit()
    {
        if (handle)
        {
            spi_bus_remove_device(handle);
            handle = nullptr;
        }
        spi_bus_free(host);
        ESP_LOGI(TAG, "Bus released");
    }

    // Tests

    // ── Run all sequences ─────────────────────────────────────────────────────
    esp_err_t runAll()
    {
        ESP_LOGI(TAG, "════  SPI test suite START  ════");

        ESP_RETURN_ON_ERROR(seqWalkingOnes(), TAG, "walking-ones failed");
        ESP_RETURN_ON_ERROR(seqCheckerboard(), TAG, "checkerboard failed");
        ESP_RETURN_ON_ERROR(seqAllOnes(), TAG, "allOnes failed");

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
            ESP_RETURN_ON_ERROR(transferByte(tx, rx), TAG, "transfer error");
            step(label);
            if (verbose)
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
            ESP_RETURN_ON_ERROR(transferByte(tx, rx), TAG, "transfer error");
            if (verbose)
                ESP_LOGI(TAG, "          RX=0x%02X", rx);
        }
        return ESP_OK;
    }

    /// All Ones – send all 0xFF 4 times
    esp_err_t seqAllOnes()
    {
        step("SEQ ▶ AllOnes  (0xFF)");
        for (int i = 0; i < 4; i++)
        {
            uint8_t tx = 0xFF;
            uint8_t rx{};
            char label[48];
            std::snprintf(label, sizeof(label),
                          "  pass %d  TX=0x%02X", i, tx);
            step(label);
            ESP_RETURN_ON_ERROR(transferByte(tx, rx), TAG, "transfer error");
            if (verbose)
                ESP_LOGI(TAG, "          RX=0x%02X", rx);
        }
        return ESP_OK;
    }

    /// Simple Read – test read 4 times
    esp_err_t seqRead()
    {
        step("SEQ ▶ Read");
        for (int i = 0; i < 4; i++)
        {
            uint8_t tx = 0;
            uint8_t rx{};
            char label[48];
            std::snprintf(label, sizeof(label),
                          "  pass %d  TX=0x%02X", i, tx);
            step(label);
            ESP_RETURN_ON_ERROR(transferByte(tx, rx), TAG, "transfer error");
            if (verbose)
                ESP_LOGI(TAG, "          RX=0x%02X", rx);
        }
        return ESP_OK;
    }

    /// Read the same bits of what you write
    esp_err_t seqReadWrite()
    {
        step("SEQ ▶ Read");
        for (int i = 0; i < 8; i++)
        {
            uint8_t tx = 1 << i;
            uint8_t rx{};
            char label[48];
            std::snprintf(label, sizeof(label),
                          "  pass %d  TX=0x%02X", i, tx);
            step(label);
            ESP_RETURN_ON_ERROR(transferByte(tx, rx), TAG, "transfer error");
            if (verbose)
                ESP_LOGI(TAG, "          RX=0x%02X", rx);
        }
        return ESP_OK;
    }

    /// Simple Read – test buffer read 4 times
    esp_err_t seqBuffRead()
    {
        step("SEQ ▶ Buffer Read");
        for (int i = 0; i < 4; i++)
        {
            uint32_t tx = 0;
            auto tx_buffer = reinterpret_cast<uint8_t *>(&tx);
            uint32_t rx{};
            auto rx_buffer = reinterpret_cast<uint8_t *>(&rx);
            char label[48];
            std::snprintf(label, sizeof(label),
                          "  pass %d  TX=0x%08lX", i, tx);
            step(label);
            ESP_RETURN_ON_ERROR(transferBuffer(tx_buffer, rx_buffer, 32), TAG, "transfer error");
            if (verbose)
                ESP_LOGI(TAG, "          RX=0x%08lX", rx);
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
            if (verbose || step_ms)
            {
                char label[32];
                std::snprintf(label, sizeof(label), "  TX=0x%02X", v);
                step(label);
            }
            uint8_t rx{};
            ESP_RETURN_ON_ERROR(transferByte(v, rx), TAG, "transfer error");
            if (verbose)
                ESP_LOGI(TAG, "  RX=0x%02X", rx);
            if (v >= end)
                break;
            if (static_cast<uint8_t>(v + step_val) < v)
                break; // wrap guard
        }
        return ESP_OK;
    }

    // ── Runtime speed control ─────────────────────────────────────────────────
    void setStepMs(uint32_t ms) { step_ms = ms; }
    void setVerbose(bool v) { verbose = v; }

    // --
    esp_err_t transferBuffer(uint8_t *tx_buffer, uint8_t *rx_buffer, std::uint16_t length)
    {
        spi_transaction_t t{};
        t.length = length; // bits
        t.tx_buffer = tx_buffer;
        t.rx_buffer = rx_buffer;
        spi_device_acquire_bus(handle, portMAX_DELAY);
        esp_err_t return_code = spi_device_transmit(handle, &t);
        if (return_code != ESP_OK)
        {
            return return_code;
        }
        gpio_set_level(cs, 0); // Pulse CS to load the 165 registers
        vTaskDelay(1);
        gpio_set_level(cs, 1);
        spi_device_release_bus(handle);
        return ESP_OK;
    }

    esp_err_t transferByte(uint8_t tx_byte, uint8_t &rx_byte)
    {
        return transferBuffer(&tx_byte, &rx_byte, 8);
    }

    // ── Log a phase label and optionally pause ────────────────────────────────
    void step(std::string_view label)
    {
        ESP_LOGI(TAG, "%.*s", static_cast<int>(label.size()), label.data());
        if (step_ms)
        {
            vTaskDelay(pdMS_TO_TICKS(step_ms));
        }
    }
};
