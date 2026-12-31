# Hardware / wiring record

## 實機紀錄

本次使用 Arduino Micro（MCU：ATmega32U4），韌體由 COM7 進入 bootloader 後燒錄，runtime CDC 重新枚舉為 COM19。Windows HID 介面實測為 VID/PID `0x2341/0x8037`、Usage Page/Usage `0xFF00/0x0001`、Interface 2；COM 僅用於燒錄與診斷，Host 主要透過 HID 通訊。OLED、WS2812B、Buzzer 外部模組尚未接入，因此 D10 電氣、OLED 畫面及 LED 顏色仍待實機量測。

## FACT：設計文件明確指定

| Arduino Micro | 功能 | 注意事項 |
|---|---|---|
| D2 / PD1 | SSD1306 SDA | Hardware I2C |
| D3 / PD0 | SSD1306 SCL | Hardware I2C |
| D6 / PD7 | WS2812B DIN | 第一顆前串 330 ohm |
| D8 / PB4 | Buzzer I/O | **LOW = ON，HIGH = OFF** |
| D4 / PD4 | Reserved | 本版未使用 |
| 5V | VCC | 依模組規格確認 |
| GND | 共地 | OLED、LED、Buzzer 共地 |
| Micro USB | HID + 供電 | 不以 CDC COM 作主通訊 |

OLED 預設 7-bit 位址為 `0x3C`，可接受 `0x3D` 的設計變體；程式使用 `OLED_I2C_ADDR << 1` 傳給 U8g2，符合 U8g2 的 8-bit address API。SSD1306 的 VCC/I2C 上拉電壓仍須依實物模組確認，3.3V-only 模組不可直接接 5V。

WS2812B 使用 `Adafruit_NeoPixel` 的 `NEO_GRB + NEO_KHZ800`，八顆索引 0～7 依串接方向排列。以每顆全白 60 mA 保守估算共 480 mA，Arduino/OLED/Buzzer 另計。亮度限制為 64/255，實際電流需量測並確認 USB 供電能力；必要時使用足額外部 5V 電源與共地，避免回灌 USB。八顆的資料傳輸約 240 µs。

## Buzzer safety invariant

Reset 與 bootloader 執行期間，sketch 尚不能保證 D8 為輸出。若上電短鳴，先量測 D8/I/O；確認模組輸入允許的電壓後，可使用 10 kΩ 上拉維持靜音。韌體不會在開機時主動播放提示音。

韌體的 `buzzer_init()` 先執行：

```cpp
digitalWrite(BUZZER_PIN, BUZZER_OFF); // HIGH
pinMode(BUZZER_PIN, OUTPUT);
```

輸出表固定為：

| D8 | 結果 |
|---|---|
| HIGH | OFF / 靜音 |
| LOW | ON / 發聲 |

這是 LOW-active 模組的邏輯，不能替換成高有效 NPN 低側開關而不修改硬體規格。若實物是兩腳 Buzzer 或 IN 不相容 5V，必須先確認電流、驅動電路與上拉，不能直接把大電流負載接 GPIO。

## UNKNOWN / 待實機確認

- OLED 實際 VCC、I2C pull-up 及是否需要 level shifter。
- Buzzer 模組是否內建 10k pull-up、輸入閾值與最大電流。
- 裸 WS2812B 是否已含 100 nF 去耦、資料串接方向與 330 ohm 實裝位置。
- USB Configuration Descriptor 的 bMaxPower 與實測峰值電流。
- reset、USB suspend/resume、拔插時 D8 是否在示波器上始終保持靜音。
