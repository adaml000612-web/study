#include "dht11.h"

#include <stdint.h>
#include "driver/gpio.h"
#include "esp_log.h"
#include "esp_rom_sys.h"

#define DHT11_GPIO GPIO_NUM_4

static const char *TAG = "dht11";

int dht11_read(float *temperature, float *humidity)
{
    uint8_t data[5] = {0};
    int timeout;

    /* 1. 主机发送起始信号 */
    gpio_set_direction(DHT11_GPIO, GPIO_MODE_OUTPUT);
    gpio_set_level(DHT11_GPIO, 0);
    esp_rom_delay_us(18000);

    gpio_set_level(DHT11_GPIO, 1);
    esp_rom_delay_us(30);
    gpio_set_direction(DHT11_GPIO, GPIO_MODE_INPUT);

    /* 2. 等待传感器响应 */
    timeout = 0;
    while (gpio_get_level(DHT11_GPIO) == 1) {
        if (++timeout > 200) {
            return -1;
        }
        esp_rom_delay_us(1);
    }

    timeout = 0;
    while (gpio_get_level(DHT11_GPIO) == 0) {
        if (++timeout > 200) {
            return -1;
        }
        esp_rom_delay_us(1);
    }

    timeout = 0;
    while (gpio_get_level(DHT11_GPIO) == 1) {
        if (++timeout > 200) {
            return -1;
        }
        esp_rom_delay_us(1);
    }

    /* 3. 读取 40 位数据，共 5 字节 */
    for (int i = 0; i < 40; i++) {
        timeout = 0;
        while (gpio_get_level(DHT11_GPIO) == 0) {
            if (++timeout > 200) {
                return -1;
            }
            esp_rom_delay_us(1);
        }

        /* 在高电平开始后约 40 us 采样，区分 0 和 1 */
        esp_rom_delay_us(40);
        if (gpio_get_level(DHT11_GPIO) == 1) {
            data[i / 8] |= (1U << (7 - (i % 8)));
        }

        timeout = 0;
        while (gpio_get_level(DHT11_GPIO) == 1) {
            if (++timeout > 200) {
                return -1;
            }
            esp_rom_delay_us(1);
        }
    }

    /* 4. 校验数据 */
    uint8_t checksum =
        (uint8_t)(data[0] + data[1] + data[2] + data[3]);

    if (checksum != data[4]) {
        ESP_LOGE(TAG, "checksum error: calc=0x%02x, recv=0x%02x",
                 checksum, data[4]);
        return -2;
    }

    *humidity = data[0] + data[1] * 0.1f;
    *temperature = data[2] + data[3] * 0.1f;

    return 0;
}