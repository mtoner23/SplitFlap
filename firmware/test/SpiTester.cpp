
#include "esp_log.h"
#include "esp_err.h"
#include "src/SpiMaster.hpp"

class SpiTester
{
    static constexpr const char *TAG = "SpiTester";

    SpiTester() default
    {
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
}

extern "C" void
app_main()
{
}