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
#include <cctype>
#include <mdns.h>

static const char *WS_TAG = "WebServer";

#define WIFI_CONNECTED_BIT BIT0

class WebServer
{
public:
    explicit WebServer(gpio_num_t aPin) : thePin(aPin), theServer(nullptr), thePinState(false),
                                          theEventGroup(nullptr), theNetif(nullptr)
    {
        theDisplayWord[0] = '\0';
    }

    const char *getDisplayWord() const { return theDisplayWord; }

    void start()
    {
        run();
    }

private:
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
        theNetif = esp_netif_create_default_wifi_sta();
        esp_netif_set_hostname(theNetif, "splitflap");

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
    esp_netif_t *theNetif;
    char theDisplayWord[64];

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
            mdns_init();
            mdns_hostname_set("splitflap");
            ESP_LOGI(WS_TAG, "mDNS hostname: splitflap.local");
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
        char myHtml[1024];
        snprintf(myHtml, sizeof(myHtml),
                 "<html><head><style>"
                 "body{font-family:sans-serif;text-align:center;padding:40px}"
                 "button{padding:16px 32px;font-size:18px;background:%s;color:white;"
                 "border:none;border-radius:8px;cursor:pointer;margin:8px}"
                 "input[type=text]{padding:10px;font-size:16px;width:220px;border-radius:6px;"
                 "border:1px solid #aaa}"
                 ".disp-btn{background:#2980b9}"
                 "</style></head><body>"
                 "<h2>GPIO %d</h2>"
                 "<p>State: <b>%s</b></p>"
                 "<form method='POST' action='/toggle'>"
                 "<button type='submit'>Toggle</button>"
                 "</form>"
                 "<hr style='margin:24px auto;width:300px'>"
                 "<h3>Display Word</h3>"
                 "<p>Current: <b>%s</b></p>"
                 "<form method='POST' action='/display'>"
                 "<input type='text' name='word' maxlength='63' placeholder='Enter word...'>"
                 "<br><button class='disp-btn' type='submit'>Send</button>"
                 "</form></body></html>",
                 myBtnColor, mySelf->thePin, myState,
                 mySelf->theDisplayWord[0] ? mySelf->theDisplayWord : "(none)");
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

    static esp_err_t displayHandler(httpd_req_t *aReq)
    {
        WebServer *mySelf = static_cast<WebServer *>(aReq->user_ctx);

        char myBody[80] = {};
        int myLen = httpd_req_recv(aReq, myBody, sizeof(myBody) - 1);
        if (myLen > 0)
        {
            myBody[myLen] = '\0';
            // body is URL-encoded: "word=hello%20world"
            const char *myPrefix = "word=";
            char *myVal = strstr(myBody, myPrefix);
            if (myVal)
            {
                myVal += strlen(myPrefix);
                urlDecode(mySelf->theDisplayWord, myVal, sizeof(mySelf->theDisplayWord));
                ESP_LOGI(WS_TAG, "Display word set: %s", mySelf->theDisplayWord);
            }
        }

        httpd_resp_set_status(aReq, "303 See Other");
        httpd_resp_set_hdr(aReq, "Location", "/");
        httpd_resp_send(aReq, nullptr, 0);
        return ESP_OK;
    }

    static void urlDecode(char *aDst, const char *aSrc, size_t aMax)
    {
        size_t myOut = 0;
        for (size_t i = 0; aSrc[i] && myOut < aMax - 1; ++i)
        {
            if (aSrc[i] == '%' && isxdigit((unsigned char)aSrc[i + 1]) && isxdigit((unsigned char)aSrc[i + 2]))
            {
                char myHex[3] = {aSrc[i + 1], aSrc[i + 2], '\0'};
                aDst[myOut++] = (char)strtol(myHex, nullptr, 16);
                i += 2;
            }
            else if (aSrc[i] == '+')
            {
                aDst[myOut++] = ' ';
            }
            else
            {
                aDst[myOut++] = aSrc[i];
            }
        }
        aDst[myOut] = '\0';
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

        httpd_uri_t myDisplay = {};
        myDisplay.uri = "/display";
        myDisplay.method = HTTP_POST;
        myDisplay.handler = displayHandler;
        myDisplay.user_ctx = this;
        httpd_register_uri_handler(theServer, &myDisplay);

        ESP_LOGI(WS_TAG, "HTTP server started on port %d", myConfig.server_port);
    }
};
