# cyber-clock-c3

悬浮时钟 / A floating clock for **ESP32-C3 SuperMini + 1.54" 240×240 ST7789 + 25.4 mm beam-splitter cube**.

Same wiring as [cyber-aquarium-c3](https://github.com/baggioyfan/cyber-aquarium-c3) — one panel, two firmwares.

![layout](docs/layout.png)

## 显示内容

| 位置 | 内容 |
|---|---|
| 顶部 | 星期 + 日期，`MON 12-07` |
| 中央 | `HH:MM`，自绘七段，66 px 高，冒号每秒闪 |
| 分隔线 | — |
| 天气行 | WMO 天气图标 + 当前温度（如 `19°`） |
| 低温行 | 今日最高 / 最低 |
| 底部 | `LINK  WX 23:15` 或 `NO LINK` |

全部内容落在中心 **220×220** 安全区（屏幕 27.72 mm 比棱镜 25.4 mm 每边宽 1.16 mm，多出来的部分必须保持黑，否则棱镜边缘会漏光）。

23:00–06:00 自动进入夜间配色：不是调背光（这块屏的 BLK 接在 3V3 上），而是把整个调色板压到 55%，纯黑底上不容易刺眼。

## 数据来源

- **时间**：SNTP，`ntp.aliyun.com` / `ntp.tencent.com` / `cn.pool.ntp.org`，开机同步一次，之后每小时重同步
- **天气**：[open-meteo](https://open-meteo.com/)，**明文 HTTP，无需 API key**，每 20 分钟一次（免费额度 600 次/天，实际用 72 次）

城市写在 `src/cfg.h` 的 `LAT` / `LON`，默认泰顺（27.557 N, 119.717 E）。改这两行重新编译即可换地方。

## 接线

与鱼缸固件完全一致：

| ST7789 | SuperMini |
|---|---|
| SCLK | GPIO6 |
| MOSI | GPIO7 |
| DC | GPIO4 |
| CS | GPIO5 |
| RST | 3V3 |
| BLK | 3V3 |
| VCC | 3V3 |
| GND | GND |

避开 GPIO9（BOOT）、GPIO8（板载 LED）、GPIO18/19（USB）。

## 配网

第一次开机没有凭据，会自建热点：

1. 手机连 **`Clock-Setup`**（无密码）
2. 打开 `http://192.168.4.1`
3. 填 2.4GHz 的 SSID 和密码，保存
4. 设备重启后自动连接

凭据存在 NVS 里，不进代码、不进仓库。连不上（密码错、路由器不在）超过 120 秒会重新开热点，方便改。

串口（115200）有两条命令：

```
STATUS      打印状态、IP、当前时间、天气
WIFIRESET   清掉凭据并重启进配网模式
```

## 烧录

CI 每次推送 main 会编译并上传 `merged.bin`（单文件，烧 `0x0`）。

```bash
esptool --chip esp32c3 --port /dev/cu.usbmodem* \
        --before default-reset --after hard-reset \
        write-flash 0x0 merged.bin
```

或者用 flash_download_tool：芯片选 ESP32-C3，`merged.bin` 拖进去，地址 `0x0`。

### ⚠️ 刷 `merged.bin` 会清掉 WiFi 凭据

`merged.bin` 是从 `0x0` 起的连续镜像，覆盖区间包含 `nvs` 分区（`0x9000`，20 KB），
**每次整片刷入都会把 NVS 里的 SSID/密码擦成 `0xFF`**，设备随即回到 `Clock-Setup` 配网模式。

只想换固件、不想重新配网时，只刷应用分区：

```bash
esptool --chip esp32c3 --port /dev/cu.usbmodem* \
        --before default-reset --after hard-reset \
        write-flash 0x10000 firmware.bin      # app0 起始
```

`firmware.bin` 就是 CI 产物里的那个；不碰 `0x9000`，凭据保留。
首次烧录或确实要重置时才用 `merged.bin`。

## 硬件说明

- 4 MB flash，`huge_app` 分区（3 MB APP）。本固件约 900 KB（WiFi + WebServer 占大头），余量充足
- 单缓冲，无 PSRAM。屏幕只在字段变化时局部重绘，SPI 空闲时间足够 WiFi 用
- 不接受 C-to-C 线（克隆板缺 CC 下拉，充电器认不出设备）

## 许可

MIT。屏驱动 `src/lgfx_setup.h` 与 [cyber-aquarium-c3](https://github.com/baggioyfan/cyber-aquarium-c3) 同源，后者基于 mochimochi-man/Aquarium_Espresso_C3 的硬件适配层。
