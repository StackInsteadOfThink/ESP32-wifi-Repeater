#ifndef CONFIG_H
#define CONFIG_H

/* ============================================================================
 *  ESP32 WiFi 中继器 —— 可调参数集中在这里
 *  板子：ESP32-S2 / ESP32-2432S028（2.8" 彩屏开发板）
 *  改完保存，重新编译上传即可
 * ==========================================================================*/

/* ------------------------- 热点（AP）默认参数 ------------------------- */
#define DEFAULT_AP_SSID     "ESP32-Repeater"   // 板子自身放出的热点名
#define DEFAULT_AP_PASS     ""                 // 空字符串 = 开放热点（配网阶段用）；
                                               // 长度 >= 8 时启用 WPA2 加密
#define AP_IP_ADDR          "192.168.4.1"      // 板子热点网关 / 配网页地址
#define AP_SUBNET           "255.255.255.0"

/* ------------------------- 中继行为参数 ------------------------- */
#define STA_RECONNECT_MS    10000   // 上游断线后重连间隔（毫秒）
#define STATUS_REFRESH_MS   2000    // 串口/屏幕状态刷新间隔
#define WIFI_SCAN_TIMEOUT   3000    // Web 配网页扫描超时

/* ------------------------- 屏幕（可选） -------------------------
 * 0 = 不开屏幕，只走串口 + Web 配网页（最稳，先把中继跑通）
 * 1 = 打开板载彩屏显示状态；需要在 Arduino 库管理器装 TFT_eSPI
 *
 * 注意：ESP32-S2 版 和 经典 ESP32-2432S028R(WROOM-32) 引脚不一样，
 * 下面默认填的是经典 WROOM-32 版 ILI9341 引脚；S2 版请按板子丝印改。
 * --------------------------------------------------------------- */
#define USE_TFT             0

#if USE_TFT
// 经典 ESP32-2432S028R（ESP32-WROOM-32, ILI9341）参考引脚
#define TFT_MOSI    13
#define TFT_MISO    12
#define TFT_SCLK    14
#define TFT_CS      15
#define TFT_DC       2
#define TFT_RST      4
#define TFT_BL      21
#define TFT_WIDTH   240
#define TFT_HEIGHT  320
#endif

/* ------------------------- 串口 ------------------------- */
#define SERIAL_BAUD         115200

#endif // CONFIG_H
