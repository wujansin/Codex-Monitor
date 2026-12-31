# Test report

測試時間：2027-01-01 03:29:30 +08:00  
工作區：`C:\Project\temp\Codex_Display`  
硬體：Arduino Micro（ATmega32U4）已連接；OLED、WS2812B、Buzzer 外部模組與 USB 電流計未接入/未量測。

## 純軟體建置與測試

執行：

```text
cmake -S Host -B build-ninja -G Ninja -DCODEX_BUILD_TESTS=ON -DCODEX_ENABLE_HID=OFF
cmake --build build-ninja
ctest --test-dir build-ninja --output-on-failure
```

`build-ninja`、`build-warnings` 與 `build-hidapi` 均完成三個測試：

```text
100% tests passed, 0 tests failed out of 3
protocol       PASS
event_adapter  PASS
codex_monitor  PASS
```

`build-warnings` 另使用 `-Wall -Wextra -Wpedantic -Wconversion -Wshadow`，沒有新增 compiler warning。`simulate` 及三個 JSONL fixture replay 也通過，涵蓋 READY、THINKING、CODING、TESTING、COMPLETED、failure 與 approval 映射。

## Firmware 建置與燒錄

- 目標 FQBN：`arduino:avr:micro`，MCU：ATmega32U4。
- Arduino CLI：1.6.0（Arduino IDE 內建）；Arduino AVR Boards：1.8.6。
- 函式庫：U8g2 2.36.19、Adafruit NeoPixel 1.16.0。
- 內建 AVR GCC 受 Windows DLL relocation 影響，使用 AVR-GCC 16.1.0 workaround 完成編譯。
- Flash：22156 / 28672 bytes（77%）。Global SRAM：1234 / 2560 bytes（48%，剩餘 1326 bytes）。
- COM7 觸發 Arduino Micro bootloader；avrdude 於 bootloader COM8 讀到 signature `0x1e9587`（ATmega32U4），寫入 22156 bytes；燒錄後 runtime CDC 為 COM19。

產物：`build-firmware/compiled/CodexMonitor.ino.with_bootloader.hex` 及同目錄 ELF/BIN/EEP 檔案。

## HID descriptor 與實機 Host 測試

Windows PnP/HIDAPI 觀察到 Arduino Micro vendor-defined interface：

```text
VID=0x2341 PID=0x8037
Usage Page=0xFF00 Usage=0x0001 Interface=2
HID capabilities: InputReportByteLength=65, OutputReportByteLength=65, FeatureReportByteLength=0
```

Host 預設同時使用 VID/PID 與 Usage 篩選，避免電腦上另一個同 Usage 的 HID 介面被誤開啟。實機命令結果：

```text
protocol=1.1 firmware=1.1.0 led_count=3
state=DISCONNECTED link_up=1 mute=0 brightness=64 effect=BLINK buzzer_on=0
state=READY link_up=1 mute=0 brightness=64 effect=SOLID buzzer_on=0
stress_requests=1000 passed=1000 elapsed_ms=31593
```

`stress 1000` 在同一 HID handle 上交替送出 `GET_STATUS` 與 `HEARTBEAT`，未發生錯序、遺漏或未預期逾時。HIDAPI write buffer 仍是前置 `0x00` 加 64-byte application report，共 65 bytes；COM port 沒有被用作主要通訊。

## 驗收矩陣

| ID | 狀態 | 證據 / 缺口 |
|---|---|---|
| T01 | 部分 | `buzzer_init()` 先寫 D10 HIGH 再設 OUTPUT，LOW-active 邏輯已編譯；未接 Buzzer，未用電表/示波器量測 HIGH/LOW。 |
| T02 | 未測 | OLED 0x3C、page-buffer 與長文字截斷程式已完成；未接 OLED。 |
| T03 | 未測 | 三顆 WS2812B、GRB 與索引程式已完成；未接 LED 串。 |
| T04 | 已通過 | ATmega32U4 實機被辨識為 vendor-defined HID；GET_VERSION/GET_STATUS 回應正確。 |
| T05 | 已通過 | Protocol vector 驗證 64B/SEQ/XOR；HIDAPI 65B write path 與實機回應成功，HID capabilities 亦為 IN/OUT 65B。 |
| T06 | 部分 | Host/firmware protocol code 與純軟體 bad LEN/XOR 測試完成；尚未對實機送 malformed HID packet 做邊界測試。 |
| T07 | 未測 | 八種狀態、動畫及觸發程式已完成；LED/OLED 實機顯示未測。 |
| T08 | 部分 | SHORT/DOUBLE/LONG/MUTE/取消的 LOW-active 非阻塞程式已完成；未接 Buzzer 做聲學/電氣量測。 |
| T09 | 部分 | session cache、同狀態不重播與 heartbeat 邏輯已完成；1000 筆 status/heartbeat 通過，但未接 Buzzer 量測提示音。 |
| T10 | 部分 | MCU 5 秒 timeout 與 Host 1/2/4/5 秒退避重連 code 已完成；未實際拔線再插回。 |
| T11 | 部分 | 同一 HID handle 的 1000/1000 request/response 已通過；外部 LED/OLED/Buzzer 未接，故同步動畫壓測未宣稱完整通過。 |
| T12 | 已通過純軟體 | success/failure/approval fixture、JSONL adapter 與 monitor tests PASS。 |
| T13 | 未測 | USB suspend/reset 後負載輸出與 USB 峰值電流未量測。 |
| T14 | 已通過 | Host 三套 build tests PASS；Firmware AVR 編譯、Flash/SRAM 摘要、core/library 版本已記錄。 |
| T15 | 部分 | Host cleanup、Ctrl+C cleanup 與重連 code 已完成；尚未做實際 USB disconnect/reconnect。 |

## 未完成實機項目

### 主板指示燈、3% 燈條與 OLED 大字

新版將 D13 在 sketch 啟動後閃兩次並關閉，使用 `Build-Firmware.ps1` 強制引入標頭以停用 Arduino Micro 核心的 USB RX/TX 活動燈。Bootloader 階段燈光仍由 bootloader 控制。WS2812B 上限設為 8/255（約 3.14%），OLED 狀態改用 9×18 粗體。編譯成功，Flash 26764 bytes（93%），靜態 SRAM 1273 bytes。產物位於 `build-firmware/quiet-oled-compiled/`，已由 COM19 → COM8 燒錄，avrdude 使用 `-V` 未讀回比對。HID 回報亮度 8、連線正常，背景監控已重連。畫面與燈光仍需目視確認。

### Codex 桌面會話整合

已新增 `Tools/Watch-CodexSession.ps1`，可追蹤指定 thread 本機事件並透過 Host 發送狀態與心跳。事件映射測試、Host CTest 3/3 與 HID 短測通過。持續心跳實測中狀態曾回到 DISCONNECTED，發現主循環在處理 HID 前取時間，可能造成無號時間差下溢。已調整為處理 HID 後取時間，編譯成功（Flash 22232 bytes、靜態 SRAM 1268 bytes），由 COM19 → COM8 燒錄。八次間隔 800 ms 的心跳後回報 READY、link_up=1。啟動目前 thread 背景監控後，超過五秒回讀 CODING、link_up=1、effect=CHASE。

### Buzzer 改接 D8

依最新接線需求將 `BUZZER_PIN` 改為 D8（PB4），LOW 有效、HIGH 靜音。ATmega32U4 編譯成功，Flash 22266 bytes、靜態 SRAM 1268 bytes。`build-firmware/d8-compiled/` 已由 COM19 → COM8 bootloader 燒錄，avrdude 回報寫入成功（`-V` 未讀回比對）。重啟後 HID 回報 `led_count=8`、`brightness=16`、`buzzer_on=0`。D8 電位與開機短鳴尚未量測，先前實機紀錄使用 D10。

### 低亮度調整

已送出 SET_LED_BRIGHTNESS 16，GET_STATUS 回報 `brightness=16`。將韌體 `LED_MAX_BRIGHTNESS` 改為 16 並編譯成功，Flash 22266 bytes、靜態 SRAM 1268 bytes，產物位於 `build-firmware/low-brightness-compiled/`。已由 COM19 → COM8 bootloader 燒錄，avrdude 回報寫入成功（使用 `-V`，未讀回比對）。重啟後 HID 回報 `led_count=8`、`brightness=16`。

### 八顆 WS2812B 調整

依最新硬體資訊將數量改為八顆。ATmega32U4 編譯成功，Flash 22266 bytes、靜態 SRAM 1268 bytes。Host 警告建置與 HIDAPI 建置各 3/3 測試通過，包含 24-byte RGB payload 封包測試。新版產物位於 `build-firmware/eight-led-compiled/`，已經 COM19 → COM8 bootloader → COM19 燒錄。avrdude 回報寫入 22266 bytes，使用 `-V` 未執行 flash 讀回比對。HID GET_VERSION 回報 `protocol=1.1 firmware=1.1.0 led_count=8`，GET_STATUS 正常。八顆 LED 實際顏色及電流尚未量測。上方 `led_count=3` 與 1000 筆實機結果屬於先前版本。

### 開機短鳴與閃光修正

原版在 USB configured 後立即顯示 DISCONNECTED 紅色慢閃。新版在首次有效 HID 命令前保持 LED 熄滅，USB configured 後等待 5 秒仍未收到命令才啟動斷線燈效。新版 ATmega32U4 編譯成功，Flash 22244 bytes，靜態 SRAM 1238 bytes。產物位於 `build-firmware/startup-compiled/`，已由 COM19 觸發 COM8 bootloader 燒錄，signature `0x1e9587`，avrdude 回報寫入 22244 bytes。上傳後 COM19、HID GET_VERSION 與 GET_STATUS 回應正常。上傳工具使用 `-V`，未執行 flash 讀回比對。尚未量測開機波形。原版與新版均無開機提示音；reset/bootloader 階段 D10 的電位需以實測確認。

- 接上 SSD1306 OLED、三顆 WS2812B 與 LOW-active Buzzer，量測 D10 reset/靜音/發聲電位、OLED 畫面、RGB/GRB 順序及提示音時序。
- 實測 USB suspend/reset、拔線重連、峰值電流與外部負載同步運作。
- Visual Studio 2022 generator 在本環境因 Windows SDK/MSBuild `GetLatestSDKTargetPlatformVersion` 錯誤未能 configure；Ninja/MinGW Host build 與 HIDAPI x64 實機 build 已成功。
