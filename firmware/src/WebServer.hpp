#pragma once

#include "credentials.hpp"
#include <esp_err.h>
#include <esp_wifi.h>
#include <esp_http_server.h>
#include <esp_event.h>
#include <esp_netif.h>
#include <nvs_flash.h>
#include <esp_log.h>
#include <driver/gpio.h>
#include <freertos/FreeRTOS.h>
#include <freertos/task.h>
#include <freertos/event_groups.h>
#include <cstring>
#include <cstdio>

static const char *WS_TAG = "WebServer";

#define WIFI_CONNECTED_BIT BIT0

class WebServer
{
public:
    explicit WebServer(gpio_num_t aPin) : thePin(aPin), theServer(nullptr), thePinState(false),
                                          theEventGroup(nullptr) {}

    void start()
    {
        run();
        // xTaskCreatePinnedToCore(&WebServer::taskEntry, "webserver", 8192, this, 5, nullptr, 1); REVISIT FI CORE 1 pinning is required
    }

private:
    // static void taskEntry(void *aArg)
    // {
    //     static_cast<WebServer *>(aArg)->run();
    //     vTaskDelete(nullptr);
    // }

    void run()
    {
        theEventGroup = xEventGroupCreate();
        esp_err_t myRet = nvs_flash_init();
        if (myRet == ESP_ERR_NVS_NO_FREE_PAGES || myRet == ESP_ERR_NVS_NEW_VERSION_FOUND)
        {
            nvs_flash_erase();
            nvs_flash_init();
        }

        esp_netif_init();
        esp_event_loop_create_default();
        esp_netif_create_default_wifi_sta();

        wifi_init_config_t myCfg = WIFI_INIT_CONFIG_DEFAULT();
        esp_wifi_init(&myCfg);

        esp_event_handler_instance_register(WIFI_EVENT, ESP_EVENT_ANY_ID,
                                            &WebServer::wifiEventHandler, this, nullptr);
        esp_event_handler_instance_register(IP_EVENT, IP_EVENT_STA_GOT_IP,
                                            &WebServer::wifiEventHandler, this, nullptr);

        wifi_config_t myWifiConfig = {};
        strncpy((char *)myWifiConfig.sta.ssid, WIFI_SSID, sizeof(myWifiConfig.sta.ssid) - 1);
        strncpy((char *)myWifiConfig.sta.password, WIFI_PASSWORD, sizeof(myWifiConfig.sta.password) - 1);

        esp_wifi_set_mode(WIFI_MODE_STA);
        esp_wifi_set_config(WIFI_IF_STA, &myWifiConfig);
        esp_wifi_start();

        EventBits_t myBits = xEventGroupWaitBits(theEventGroup, WIFI_CONNECTED_BIT,
                                                 pdFALSE, pdTRUE, pdMS_TO_TICKS(10000));
        if (myBits & WIFI_CONNECTED_BIT)
        {
            startHttpServer();
        }
        else
        {
            ESP_LOGW(WS_TAG, "WiFi connection timed out — HTTP server not started");
        }
    }

    gpio_num_t thePin;
    httpd_handle_t theServer;
    bool thePinState;
    EventGroupHandle_t theEventGroup;

    static void wifiEventHandler(void *aArg, esp_event_base_t aEventBase,
                                 int32_t aEventId, void *aEventData)
    {
        WebServer *mySelf = static_cast<WebServer *>(aArg);
        if (aEventBase == WIFI_EVENT && aEventId == WIFI_EVENT_STA_START)
        {
            esp_wifi_connect();
        }
        else if (aEventBase == IP_EVENT && aEventId == IP_EVENT_STA_GOT_IP)
        {
            ip_event_got_ip_t *myEvent = static_cast<ip_event_got_ip_t *>(aEventData);
            ESP_LOGI(WS_TAG, "Connected, IP: " IPSTR, IP2STR(&myEvent->ip_info.ip));
            xEventGroupSetBits(mySelf->theEventGroup, WIFI_CONNECTED_BIT);
        }
        else if (aEventBase == WIFI_EVENT && aEventId == WIFI_EVENT_STA_DISCONNECTED)
        {
            ESP_LOGW(WS_TAG, "Disconnected, reconnecting...");
            esp_wifi_connect();
        }
    }

    static esp_err_t rootHandler(httpd_req_t *aReq)
    {
        WebServer *mySelf = static_cast<WebServer *>(aReq->user_ctx);
        const char *myState = mySelf->thePinState ? "ON" : "OFF";
        const char *myBtnColor = mySelf->thePinState ? "#c0392b" : "#27ae60";
        char myHtml[600];
        snprintf(myHtml, sizeof(myHtml),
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
                 myBtnColor, mySelf->thePin, myState);
        httpd_resp_send(aReq, myHtml, HTTPD_RESP_USE_STRLEN);
        return ESP_OK;
    }

    static esp_err_t toggleHandler(httpd_req_t *aReq)
    {
        WebServer *mySelf = static_cast<WebServer *>(aReq->user_ctx);
        mySelf->thePinState = !mySelf->thePinState;
        gpio_set_level(mySelf->thePin, mySelf->thePinState ? 1 : 0);
        ESP_LOGI(WS_TAG, "GPIO %d -> %s", mySelf->thePin, mySelf->thePinState ? "ON" : "OFF");
        httpd_resp_set_status(aReq, "303 See Other");
        httpd_resp_set_hdr(aReq, "Location", "/");
        httpd_resp_send(aReq, nullptr, 0);
        return ESP_OK;
    }

    void startHttpServer()
    {
        httpd_config_t myConfig = HTTPD_DEFAULT_CONFIG();

        if (httpd_start(&theServer, &myConfig) != ESP_OK)
        {
            ESP_LOGE(WS_TAG, "Failed to start HTTP server");
            return;
        }

        httpd_uri_t myRoot = {};
        myRoot.uri = "/";
        myRoot.method = HTTP_GET;
        myRoot.handler = rootHandler;
        myRoot.user_ctx = this;
        httpd_register_uri_handler(theServer, &myRoot);

        httpd_uri_t myToggle = {};
        myToggle.uri = "/toggle";
        myToggle.method = HTTP_POST;
        myToggle.handler = toggleHandler;
        myToggle.user_ctx = this;
        httpd_register_uri_handler(theServer, &myToggle);

        ESP_LOGI(WS_TAG, "HTTP server started on port %d", myConfig.server_port);
    }
};
