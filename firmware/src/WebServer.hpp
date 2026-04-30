#pragma once

#include "esp_wifi.h"
#include "esp_http_server.h"
#include "esp_event.h"
#include "esp_netif.h"
#include "nvs_flash.h"
#include "esp_log.h"
#include "driver/gpio.h"
#include "freertos/FreeRTOS.h"
#include "freertos/event_groups.h"
#include <cstring>
#include <cstdio>

static const char *WS_TAG = "WebServer";
static const char *WIFI_SSID = "MyNetwork";
static const char *WIFI_PASS = "mypassword";

#define WIFI_CONNECTED_BIT BIT0

class WebServer
{
public:
    explicit WebServer(gpio_num_t pin) : _pin(pin), _server(nullptr), _pinState(false)
    {
        _eventGroup = xEventGroupCreate();
    }

    void start()
    {
        esp_err_t ret = nvs_flash_init();
        if (ret == ESP_ERR_NVS_NO_FREE_PAGES || ret == ESP_ERR_NVS_NEW_VERSION_FOUND)
        {
            nvs_flash_erase();
            nvs_flash_init();
        }

        esp_netif_init();
        esp_event_loop_create_default();
        esp_netif_create_default_wifi_sta();

        wifi_init_config_t cfg = WIFI_INIT_CONFIG_DEFAULT();
        esp_wifi_init(&cfg);

        esp_event_handler_instance_register(WIFI_EVENT, ESP_EVENT_ANY_ID,
                                            &WebServer::wifiEventHandler, this, nullptr);
        esp_event_handler_instance_register(IP_EVENT, IP_EVENT_STA_GOT_IP,
                                            &WebServer::wifiEventHandler, this, nullptr);

        wifi_config_t wifi_config = {};
        strncpy((char *)wifi_config.sta.ssid, WIFI_SSID, sizeof(wifi_config.sta.ssid) - 1);
        strncpy((char *)wifi_config.sta.password, WIFI_PASS, sizeof(wifi_config.sta.password) - 1);

        esp_wifi_set_mode(WIFI_MODE_STA);
        esp_wifi_set_config(WIFI_IF_STA, &wifi_config);
        esp_wifi_start();

        EventBits_t bits = xEventGroupWaitBits(_eventGroup, WIFI_CONNECTED_BIT,
                                               pdFALSE, pdTRUE, pdMS_TO_TICKS(10000));
        if (bits & WIFI_CONNECTED_BIT)
        {
            startHttpServer();
        }
        else
        {
            ESP_LOGW(WS_TAG, "WiFi connection timed out — HTTP server not started");
        }
    }

private:
    gpio_num_t _pin;
    httpd_handle_t _server;
    bool _pinState;
    EventGroupHandle_t _eventGroup;

    static void wifiEventHandler(void *arg, esp_event_base_t event_base,
                                 int32_t event_id, void *event_data)
    {
        WebServer *self = static_cast<WebServer *>(arg);
        if (event_base == WIFI_EVENT && event_id == WIFI_EVENT_STA_START)
        {
            esp_wifi_connect();
        }
        else if (event_base == IP_EVENT && event_id == IP_EVENT_STA_GOT_IP)
        {
            ip_event_got_ip_t *event = static_cast<ip_event_got_ip_t *>(event_data);
            ESP_LOGI(WS_TAG, "Connected, IP: " IPSTR, IP2STR(&event->ip_info.ip));
            xEventGroupSetBits(self->_eventGroup, WIFI_CONNECTED_BIT);
        }
        else if (event_base == WIFI_EVENT && event_id == WIFI_EVENT_STA_DISCONNECTED)
        {
            ESP_LOGW(WS_TAG, "Disconnected, reconnecting...");
            esp_wifi_connect();
        }
    }

    static esp_err_t rootHandler(httpd_req_t *req)
    {
        WebServer *self = static_cast<WebServer *>(req->user_ctx);
        const char *state = self->_pinState ? "ON" : "OFF";
        const char *btnColor = self->_pinState ? "#c0392b" : "#27ae60";
        char html[600];
        snprintf(html, sizeof(html),
                 "<html><head><style>"
                 "body{font-family:sans-serif;text-align:center;padding:40px}"
                 "button{padding:16px 32px;font-size:18px;background:%s;color:white;"
                 "border:none;border-radius:8px;cursor:pointer}"
                 "</style></head><body>"
                 "<h2>GPIO %d</h2>"
                 "<p>State: <b>%s</b></p>"
                 "<form method='POST' action='/toggle'>"
                 "<button type='submit'>Toggle</button>"
                 "</form></body></html>",
                 btnColor, self->_pin, state);
        httpd_resp_send(req, html, HTTPD_RESP_USE_STRLEN);
        return ESP_OK;
    }

    static esp_err_t toggleHandler(httpd_req_t *req)
    {
        WebServer *self = static_cast<WebServer *>(req->user_ctx);
        self->_pinState = !self->_pinState;
        gpio_set_level(self->_pin, self->_pinState ? 1 : 0);
        ESP_LOGI(WS_TAG, "GPIO %d -> %s", self->_pin, self->_pinState ? "ON" : "OFF");
        httpd_resp_set_status(req, "303 See Other");
        httpd_resp_set_hdr(req, "Location", "/");
        httpd_resp_send(req, nullptr, 0);
        return ESP_OK;
    }

    void startHttpServer()
    {
        httpd_config_t config = HTTPD_DEFAULT_CONFIG();

        if (httpd_start(&_server, &config) != ESP_OK)
        {
            ESP_LOGE(WS_TAG, "Failed to start HTTP server");
            return;
        }

        httpd_uri_t root = {};
        root.uri = "/";
        root.method = HTTP_GET;
        root.handler = rootHandler;
        root.user_ctx = this;
        httpd_register_uri_handler(_server, &root);

        httpd_uri_t toggle = {};
        toggle.uri = "/toggle";
        toggle.method = HTTP_POST;
        toggle.handler = toggleHandler;
        toggle.user_ctx = this;
        httpd_register_uri_handler(_server, &toggle);

        ESP_LOGI(WS_TAG, "HTTP server started on port %d", config.server_port);
    }
};
