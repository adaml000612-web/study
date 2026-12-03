/*
 * SPDX-FileCopyrightText: 2022 Espressif Systems (Shanghai) CO LTD
 *
 * SPDX-License-Identifier: Unlicense OR CC0-1.0
 */
#include "sdkconfig.h"
#include <string.h>
#include <unistd.h>
#include <sys/socket.h>
#include <errno.h>
#include <netdb.h>            // struct addrinfo
#include <arpa/inet.h>
#include "esp_netif.h"
#include "esp_log.h"
#include <stdio.h>
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "dht11.h"
#if defined(CONFIG_EXAMPLE_SOCKET_IP_INPUT_STDIN)
#include "addr_from_stdin.h"
#endif

#if defined(CONFIG_EXAMPLE_IPV4)
#define HOST_IP_ADDR CONFIG_EXAMPLE_IPV4_ADDR
#elif defined(CONFIG_EXAMPLE_SOCKET_IP_INPUT_STDIN)
#define HOST_IP_ADDR ""
#endif

#define PORT CONFIG_EXAMPLE_PORT

static const char *TAG = "example";



void tcp_client(void)
{
    
    char host_ip[] = HOST_IP_ADDR;
    int addr_family = 0;
    int ip_protocol = 0;

    while (1) {
#if defined(CONFIG_EXAMPLE_IPV4)
        struct sockaddr_in dest_addr;
        inet_pton(AF_INET, host_ip, &dest_addr.sin_addr);
        dest_addr.sin_family = AF_INET;
        dest_addr.sin_port = htons(PORT);
        addr_family = AF_INET;
        ip_protocol = IPPROTO_IP;
#elif defined(CONFIG_EXAMPLE_SOCKET_IP_INPUT_STDIN)
        struct sockaddr_storage dest_addr = { 0 };
        ESP_ERROR_CHECK(get_addr_from_stdin(PORT, SOCK_STREAM, &ip_protocol, &addr_family, &dest_addr));
#endif

        int sock =  socket(addr_family, SOCK_STREAM, ip_protocol);
        if (sock < 0) {
            ESP_LOGE(TAG, "Unable to create socket: errno %d", errno);
            break;
        }
        ESP_LOGI(TAG, "Socket created, connecting to %s:%d", host_ip, PORT);

            int err = connect(sock, (struct sockaddr *)&dest_addr,
                          sizeof(dest_addr));
        if (err != 0) {
            ESP_LOGE(TAG, "Socket unable to connect: errno %d", errno);
            close(sock);
            ESP_LOGI(TAG, "Retry TCP connection in 3 seconds...");
            vTaskDelay(pdMS_TO_TICKS(3000));
            continue;
        }
        ESP_LOGI(TAG, "Successfully connected");

                while (1) {
            static int seq = 0;
            float temperature = 0.0f;
            float humidity = 0.0f;
            char payload[128];

            int ret = dht11_read(&temperature, &humidity);
            if (ret != 0) {
                ESP_LOGW(TAG, "[DHT11] read failed: %d, skip this report",
                         ret);
                vTaskDelay(pdMS_TO_TICKS(3000));
                continue;
            }

            seq++;
            int length = snprintf(
                payload, sizeof(payload),
                "[#%d] Temp: %.1f C, Humi: %.1f %%\r\n",
                seq, temperature, humidity);

            /* TCP 可能一次只发送部分数据，因此循环发送完整消息 */
            int sent = 0;
            while (sent < length) {
                int written = send(sock, payload + sent,
                                   length - sent, 0);
                if (written <= 0) {
                    ESP_LOGE(TAG, "[SEND] failed: return=%d, errno=%d",
                             written, errno);
                    break;
                }
                sent += written;
            }

            if (sent < length) {
                break;
            }

            ESP_LOGI(TAG, "[SEND #%d] Temp: %.1f C, Humi: %.1f %%",
                     seq, temperature, humidity);

            vTaskDelay(pdMS_TO_TICKS(3000));
        }

        if (sock != -1) {
            ESP_LOGE(TAG, "Shutting down socket and restarting...");
            shutdown(sock, 0);
            close(sock);
        }
    }
}
