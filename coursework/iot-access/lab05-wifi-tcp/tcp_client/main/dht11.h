#pragma once

/**
 * @brief 读取 DHT11 温湿度数据
 * @param temperature 输出温度，单位：摄氏度
 * @param humidity 输出相对湿度，单位：%
 * @return 0：成功；-1：超时；-2：校验失败
 */
int dht11_read(float *temperature, float *humidity);