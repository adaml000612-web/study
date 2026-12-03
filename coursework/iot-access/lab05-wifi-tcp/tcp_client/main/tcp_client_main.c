/*
 * SPDX-FileCopyrightText: 2022 Espressif Systems (Shanghai) CO LTD
 *
 * SPDX-License-Identifier: Unlicense OR CC0-1.0
 */
#include "nvs_flash.h"
#include "esp_netif.h"
#include "esp_event.h"
#include "sdkconfig.h"
#include "esp_wifi.h"
#include "esp_log.h"
#include "freertos/FreeRTOS.h"
#include "freertos/event_groups.h"
#include <string.h>


static const char *TAG = "wifi_sta";

#define WIFI_SSID      CONFIG_EXAMPLE_WIFI_SSID
#define WIFI_PASSWORD  CONFIG_EXAMPLE_WIFI_PASSWORD

#ifdef CONFIG_EXAMPLE_WIFI_CONN_MAX_RETRY
#define WIFI_MAX_RETRY CONFIG_EXAMPLE_WIFI_CONN_MAX_RETRY
#else
#define WIFI_MAX_RETRY 5
#endif

static EventGroupHandle_t s_wifi_event_group;
static int s_retry_num = 0;

#define WIFI_CONNECTED_BIT BIT0
#define WIFI_FAIL_BIT      BIT1

extern void tcp_client(void);

static void wifi_event_handler(void *arg, esp_event_base_t event_base,
                               int32_t event_id, void *event_data)
{
    if (event_base == WIFI_EVENT &&
        event_id == WIFI_EVENT_STA_START) {

        ESP_LOGI(TAG, "STA start, connecting to SSID:%s ...", WIFI_SSID);
        esp_wifi_connect();

    } else if (event_base == WIFI_EVENT &&
               event_id == WIFI_EVENT_STA_CONNECTED) {

        wifi_event_sta_connected_t *event =
            (wifi_event_sta_connected_t *)event_data;

        ESP_LOGI(TAG,
                 ">>> Link layer connected! SSID:%.*s "
                 "Channel:%d AID:%d Authmode:%d",
                 event->ssid_len, event->ssid,
                 event->channel, event->aid, event->authmode);

        ESP_LOGI(TAG,
                 "    [HINT] Link layer is up, but no IP yet! "
                 "Waiting for DHCP...");

    } else if (event_base == WIFI_EVENT &&
               event_id == WIFI_EVENT_STA_DISCONNECTED) {

        wifi_event_sta_disconnected_t *event =
            (wifi_event_sta_disconnected_t *)event_data;

        xEventGroupClearBits(s_wifi_event_group, WIFI_CONNECTED_BIT);

        ESP_LOGI(TAG, "<<< Disconnected! Reason:%d RSSI:%d dBm",
                 event->reason, event->rssi);

        if (s_retry_num < WIFI_MAX_RETRY) {
            s_retry_num++;

            ESP_LOGI(TAG, "    >>> Auto-reconnect: attempt %d/%d",
                     s_retry_num, WIFI_MAX_RETRY);

            esp_wifi_connect();
        } else {
            ESP_LOGE(TAG,
                     "    >>> Retry limit reached, stop reconnecting");

            xEventGroupSetBits(s_wifi_event_group, WIFI_FAIL_BIT);
        }

    } else if (event_base == IP_EVENT &&
               event_id == IP_EVENT_STA_GOT_IP) {

        ip_event_got_ip_t *event = (ip_event_got_ip_t *)event_data;

        ESP_LOGI(TAG, "got ip:" IPSTR " gateway:" IPSTR,
                 IP2STR(&event->ip_info.ip),
                 IP2STR(&event->ip_info.gw));

        s_retry_num = 0;
        xEventGroupClearBits(s_wifi_event_group, WIFI_FAIL_BIT);
        xEventGroupSetBits(s_wifi_event_group, WIFI_CONNECTED_BIT);
    }
}

static esp_err_t wifi_sta_connect(void)
{
    s_wifi_event_group = xEventGroupCreate();
    if (s_wifi_event_group == NULL) {
        ESP_LOGE(TAG, "Failed to create Wi-Fi event group");
        return ESP_ERR_NO_MEM;
    }

    ESP_ERROR_CHECK(esp_netif_init());
    ESP_ERROR_CHECK(esp_event_loop_create_default());

    // 创建 Station 网络接口
    esp_netif_create_default_wifi_sta();

    wifi_init_config_t cfg = WIFI_INIT_CONFIG_DEFAULT();
    ESP_ERROR_CHECK(esp_wifi_init(&cfg));

    // 注册 Wi-Fi 事件和获取 IP 事件
    ESP_ERROR_CHECK(esp_event_handler_instance_register(
        WIFI_EVENT,
        ESP_EVENT_ANY_ID,
        &wifi_event_handler,
        NULL,
        NULL));

    ESP_ERROR_CHECK(esp_event_handler_instance_register(
        IP_EVENT,
        IP_EVENT_STA_GOT_IP,
        &wifi_event_handler,
        NULL,
        NULL));

    wifi_config_t wifi_config = {0};

    strncpy((char *)wifi_config.sta.ssid,
            WIFI_SSID,
            sizeof(wifi_config.sta.ssid) - 1);

    strncpy((char *)wifi_config.sta.password,
            WIFI_PASSWORD,
            sizeof(wifi_config.sta.password) - 1);

    ESP_ERROR_CHECK(esp_wifi_set_mode(WIFI_MODE_STA));
    ESP_ERROR_CHECK(esp_wifi_set_config(WIFI_IF_STA, &wifi_config));
    ESP_ERROR_CHECK(esp_wifi_start());

    // 等待成功获取 IP，或重试次数耗尽
    EventBits_t bits = xEventGroupWaitBits(
        s_wifi_event_group,
        WIFI_CONNECTED_BIT | WIFI_FAIL_BIT,
        pdFALSE,
        pdFALSE,
        portMAX_DELAY);

    if (bits & WIFI_CONNECTED_BIT) {
        ESP_LOGI(TAG, "connected to ap SSID:%s", WIFI_SSID);
        return ESP_OK;
    }

    ESP_LOGE(TAG,
             "Failed to connect to SSID:%s, check SSID/password in menuconfig",
             WIFI_SSID);

    return ESP_FAIL;
}

void app_main(void)
{
    ESP_ERROR_CHECK(nvs_flash_init());

    // 联网失败后停止，保留日志供分析
    if (wifi_sta_connect() != ESP_OK) {
        return;
    }

    tcp_client();
}
