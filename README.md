# Codex Monitor V1.1.2

本專案依據 [`設計說明.md`](設計說明.md) 從零實作 Arduino Micro 韌體、Windows C Host、Codex CLI JSONL 狀態轉換器、離線模擬與測試。

整體系統分層、模組責任及事件與 HID 資料流請見 [專案架構說明](Documents/Architecture.md)。

Codex Monitor 是以 Arduino Micro 製作的 Codex AI Agent 實體監視器。Windows 主機將工作狀態透過 USB HID 傳給裝置，OLED 顯示狀態與文字，LED 顯示動畫，蜂鳴器提示完成、錯誤及等待核准。

## 硬體需求與電路接法

準備 Arduino Micro（ATmega32U4、5V）、SSD1306 128×64 I2C OLED、八顆 WS2812B、低電位有效的主動式 Buzzer 模組、USB 資料線及 330 Ω 電阻。裸 WS2812B 建議每顆配置 100 nF 去耦電容。Buzzer 輸入若無內建上拉，可在確認輸入耐壓後加 10 kΩ 上拉。

| Arduino Micro | 連接位置 |
|---|---|
| D2 | OLED SDA |
| D3 | OLED SCL |
| D6 | 經 330 Ω 電阻接第一顆 WS2812B DIN，各顆 DOUT 串接下一顆 DIN |
| D8 | Buzzer IN，LOW 發聲、HIGH 靜音 |
| 5V | 相容模組的 VCC／VDD，LED 電源並聯 |
| GND | 所有模組共地 |
| Micro USB | 連接 Windows 主機，供電與 HID 通訊 |

```text
Arduino Micro             OLED
  D2 -------------------- SDA
  D3 -------------------- SCL
  D6 --[330 Ω]-- DIN #0 -- DOUT → DIN #1 → … → DIN #7
  D8 -------------------- Buzzer IN (LOW = ON)
  5V / GND -------------- 各相容模組的電源／共地
```

請斷電接線，確認 OLED 的供電及 I2C 上拉電壓符合模組規格。D8 僅接相容的控制輸入，勿直接驅動大電流蜂鳴器。八顆 LED 的峰值電流需實測，若使用外部 5V 電源應共地並避免回灌 USB。韌體限制亮度為 `8/255`。接線與量測注意事項見 [Hardware.md](Documents/Hardware.md)。

## 快速設定與使用

1. 安裝 Arduino CLI、Arduino AVR Boards、U8g2 與 Adafruit NeoPixel。依下方「Firmware 建置與燒錄」安裝套件，使用 `Tools/Build-Firmware.ps1` 建置以套用 USB 活動燈設定，再以實際 COM 埠燒錄。
2. 安裝 CMake、C 編譯器及 HIDAPI，依下方「Windows Host 建置」建置。使用桌面啟動器時，將含 HIDAPI 的執行檔建置於 `build-hidapi/codex_monitor.exe`，或在腳本指定 `-HostExe`。
3. 接上裝置後執行 `codex_monitor.exe list`、`version`、`status` 確認 HID 連線。手動執行 `set-state CODING` 可測試狀態。
4. 雙擊 `Start-CodexMonitor.bat` 即可背景追蹤最新的本機 Codex 主會話。日誌位於 `build-hidapi/watch-launch.*.log`。也可使用 `monitor --prompt "..."` 啟動並監控 Codex CLI，或以 `replay` 離線測試。詳細命令見下方「Host CLI」與「Codex JSONL 監控與離線測試」。

目前已完成可檢視與可建置的原始碼、Host 純軟體測試、離線 replay，以及 Arduino Micro（ATmega32U4）的實機燒錄與 HID 往返驗證。Arduino Micro 已連接；OLED、WS2812B、Buzzer 外部模組尚未做電氣/光學量測，因此不宣稱相關硬體驗收全部通過。

## 重要硬體不變條件

最新韌體已編譯至 `build-firmware/chinese-oled-compiled/`。主板 D13 指示燈在 sketch 啟動後亮 150 ms、滅 150 ms，重複兩次後保持熄滅。Arduino Micro 的 USB RX/TX 活動燈也已在此建置中停用。Bootloader 執行期間的燈光由 bootloader 控制，仍可能在 sketch 啟動前閃爍。

WS2812B 上限為 `8/255`，約 3.14%。OLED 狀態名稱採 22×22 繁體中文點陣字形，顯示已斷線、就緒、思考中、撰寫程式、測試中、等待核准、已完成、發生錯誤、已中止。標頭、詳細文字、時間與 USB/MUTE 資訊維持原格式。字形存於 Flash，產生方式見 `Tools/Generate-OledChinese.py`，授權見 `Documents/NotoSansTC-OFL.txt`。V1.1.2 產物位於 `build-firmware/v1.1.2-compiled/`。裝置先前已燒錄 `aborted-oled-compiled`，HID 回報 `brightness=8`。請使用 `Tools/Build-Firmware.ps1` 建置，以套用 USB 活動燈停用設定。一般 Arduino IDE 建置若未加入強制標頭，RX/TX 燈仍可能隨 USB 流量閃爍。

- D2 = OLED SDA、D3 = OLED SCL。
- D6 = 八顆 WS2812B 串接 DIN，傳輸格式為 `NEO_GRB + NEO_KHZ800`。實際硬體數量依最新確認由設計說明的三顆調整為八顆。
- D8 = LOW Active Buzzer：`LOW` 發聲，`HIGH` 靜音。
- `setup()` 第一個動作是先把 D8 latch 設為 `HIGH`，再切換為 `OUTPUT`。
- 開機 LED 在 USB configured 後先保持熄滅，收到有效 HID 命令即恢復顯示；5 秒仍無命令則顯示 DISCONNECTED 紅色慢閃。D8 在 reset/bootloader 階段可能為高阻抗，若仍短鳴，請依模組輸入電壓規格確認外部上拉（設計建議 10 kΩ）。
- HID 應用封包固定 64 bytes；Windows HIDAPI write buffer 為前置 `0x00` 加上 64-byte report，共 65 bytes。這個前置 byte 不屬於應用封包，也不參與 XOR。

## LED 燈號與狀態

D6 控制八顆 WS2812B。韌體亮度上限為 `8/255`，約 3.14%。自動狀態燈效如下。

| Codex 狀態 | OLED 顯示 | LED 顏色 | 燈效 |
|---|---|---|---|
| DISCONNECTED | 已斷線 | 紅色 | 亮 500 ms、滅 500 ms |
| READY | 就緒 | 藍色 | 八顆恆亮 |
| THINKING | 思考中 | 紫色 | 呼吸燈，約 2 秒一循環 |
| CODING | 撰寫程式 | 綠色 | 跑馬燈，每顆 200 ms |
| TESTING | 測試中 | 青色 | 跑馬燈，每顆 100 ms |
| WAIT_APPROVAL | 等待核准 | 黃色 | 亮 300 ms、滅 300 ms |
| COMPLETED | 已完成 | 綠色 | 八顆恆亮 |
| ERROR | 發生錯誤 | 紅色 | 亮 150 ms、滅 150 ms |
| ABORTED | 已中止 | 橙色 | 八顆恆亮 |

USB 未配置或暫停時，燈條會熄滅。USB 配置完成後，收到有效 HID 命令即可顯示狀態；若未收到命令，最多等待 5 秒後顯示已斷線燈效。

Host 可手動設定 `OFF`、`SOLID`、`BLINK`、`BREATHING`、`CHASE`、`RAINBOW`、`ALTERNATE`，也可逐顆設定 RGB。收到狀態命令後會恢復對應狀態燈效。

### Arduino Micro 主板燈

| LED | 行為 |
|---|---|
| D13 | Sketch 啟動後亮 150 ms、滅 150 ms，重複兩次後熄滅 |
| RX / TX | 使用 `Tools/Build-Firmware.ps1` 建置時停用 USB 活動閃燈 |
| 電源燈 | 通電時由主板硬體控制 |

主板沒有持續運作的心跳閃燈。Bootloader 可能在 sketch 啟動前短暫閃燈。

## 目錄

```text
Firmware/CodexMonitor/
  CodexMonitor.ino       Arduino 入口
  config.h               腳位、大小、版本與 timeout
  usb_hid.*              AVR PluggableUSB vendor HID descriptor
  protocol.*             64-byte 封包、XOR、命令 dispatch、重送快取
  state_machine.*        九種狀態、heartbeat、斷線與提示音觸發
  oled.*                 U8g2 SSD1306 page-buffer 顯示
  ws2812.*               八顆 LED 的非阻塞動畫與亮度限制
  buzzer.*               LOW-active、非阻塞短鳴/雙鳴/長鳴
Host/
  CMakeLists.txt         Host 與測試建置
  main.c                 Windows CLI
  usb_hid.*              HIDAPI 篩選、65-byte write、回應讀取/重試
  process_runner.*       Windows CreateProcessW + 分離 stdout/stderr
  event_adapter.*        Codex JSONL 事件轉換
  codex_monitor.*        狀態映射、heartbeat 與 elapsed time
  protocol.*             Host 端協定封裝/驗證
Tests/
  test_protocol.c
  test_event_adapter.c
  test_monitor.c
  fixtures/*.jsonl
Documents/
  Hardware.md
  Protocol.md
  TestReport.md
```

## HID descriptor 與依賴決策

設計說明推薦先嘗試 HID-Project RawHID，但其 RawHID 預設 descriptor 的 Usage Page/Usage 為 `0xFFC0/0x0C00`，不直接符合本案 `0xFF00/0x01`；其輸出端點配置也不能在本程式中無條件保證雙 interrupt IN/OUT。因此韌體使用 Arduino AVR Core 的 `PluggableUSBModule` 自行產生 descriptor：

- HID class `0x03`、subclass/protocol `0/0`。
- Vendor Usage Page `0xFF00`、Usage `0x01`。
- 無 Report ID。
- 64-byte interrupt IN 與 64-byte interrupt OUT，interval 10 ms。
- 不啟用 Keyboard/Mouse。

這個取捨保留了設計文件的線上協定，並將 descriptor 的關鍵值直接固定在 [`usb_hid.cpp`](Firmware/CodexMonitor/usb_hid.cpp)。本次實機 Arduino Micro descriptor 為 VID/PID `0x2341/0x8037`；Host 預設同時套用該 VID/PID、Usage Page/Usage，避免電腦上其他同 Usage 的 HID 被誤開啟，仍可用 `--vid`、`--pid` 或 `--path` 覆寫。

## Firmware 建置與燒錄

需要：Arduino Micro（ATmega32U4，`arduino:avr:micro`）、Arduino AVR Boards、U8g2、Adafruit NeoPixel。韌體使用 Arduino AVR Core 的 PluggableUSB，不需要 HID-Project。

使用 Arduino CLI 的可重現命令如下：

```powershell
arduino-cli core update-index
arduino-cli core install arduino:avr
arduino-cli lib install "U8g2"
arduino-cli lib install "Adafruit NeoPixel"
arduino-cli compile --fqbn arduino:avr:micro Firmware/CodexMonitor
arduino-cli upload -p COM<n> --fqbn arduino:avr:micro Firmware/CodexMonitor
```

本次使用 Arduino IDE 內建 `arduino-cli 1.6.0`、Arduino AVR Boards `1.8.6`、U8g2 `2.36.19`、Adafruit NeoPixel `1.16.0`，目標為 `arduino:avr:micro`（ATmega32U4）。內建 AVR GCC 在本機遇到 Windows DLL relocation 問題，改用相容的 AVR-GCC `16.1.0` 完成編譯；產物位於 `build-firmware/compiled/`，Flash 使用 22156/28672 bytes（77%），全域 SRAM 使用 1234/2560 bytes（48%）。韌體已由 COM7 觸發 bootloader 上傳，avrdude 讀到 ATmega32U4 signature `0x1e9587` 並寫入 22156 bytes；上傳後執行介面為 COM19。燒錄保留 Arduino Micro bootloader；COM 只用於燒錄/診斷，主要通訊仍是 HID。

開機 LED 等待修正版已編譯至 `build-firmware/startup-compiled/`，Flash 22244 bytes、靜態 SRAM 1238 bytes。已由 COM19 觸發 bootloader（COM8）燒錄，執行介面回到 COM19，HID 版本及狀態回應正常。開機瞬間的聲光仍需目視與電氣量測確認。

八顆 WS2812B 版本已編譯至 `build-firmware/eight-led-compiled/`，Flash 22266 bytes、靜態 SRAM 1268 bytes。已由 COM19 觸發 COM8 bootloader 燒錄，HID 回報 `led_count=8`。八顆 LED 的實際顏色與供電仍需量測。

低亮度版本將韌體上限調為 `16/255`（約 6.25%），產物位於 `build-firmware/low-brightness-compiled/`。已透過 COM19 → COM8 bootloader 燒錄，重啟後 HID 回報 `led_count=8`、`brightness=16`。

Buzzer 改接 D8 的版本已編譯並燒錄，產物位於 `build-firmware/d8-compiled/`。重啟後 HID 回報正常。請在斷電時將模組 I/O 從 D10 移至 D8。

## Windows Host 建置

需要 Visual Studio 2022 x64、CMake 3.21+、HIDAPI。cJSON 若可由 CMake 找到則會啟用；找不到時，離線 replay 會使用同樣有界限的 fallback parser，方便純軟體測試。Windows 裝置命令仍需要 HIDAPI。

### Visual Studio 2022

```powershell
cmake -S Host -B build-vs -G "Visual Studio 17 2022" -A x64 `
  -DCODEX_BUILD_TESTS=ON -DCODEX_ENABLE_HID=ON
cmake --build build-vs --config Release
ctest --test-dir build-vs -C Release --output-on-failure
```

### Ninja / MinGW 離線測試

```powershell
cmake -S Host -B build-ninja -G Ninja `
  -DCODEX_BUILD_TESTS=ON -DCODEX_ENABLE_HID=OFF
cmake --build build-ninja
ctest --test-dir build-ninja --output-on-failure
```

本次已使用 Ninja/MinGW 完成 Host、三個測試執行檔與離線模擬；Visual Studio generator 在本環境因 Windows SDK/MSBuild 的 `GetLatestSDKTargetPlatformVersion` 錯誤未能 configure，詳見 [`Documents/TestReport.md`](Documents/TestReport.md)。另以 HIDAPI 0.16.0 Windows x64 library 建立 `build-hidapi`，並完成實機命令測試；Windows Host 以 HIDAPI 作為唯一 HID 傳輸實作。

## Host CLI

先列出符合本機 Arduino Micro VID/PID 與 vendor HID usage 的介面：

```powershell
.\build-hidapi\codex_monitor.exe list
.\build-hidapi\codex_monitor.exe list --vid 0x2341 --pid 0x8037
```

本專案預設搜尋 `vid=0x2341`、`pid=0x8037`、`usage_page=0xFF00`、`usage=0x0001`。這是本次 Arduino Micro 實機 descriptor 的值；若換用合法分配的其他 VID/PID，必須用命令列覆寫，不可誤開啟其他 HID。

常用命令：

```powershell
.\codex_monitor.exe version
.\codex_monitor.exe status
.\codex_monitor.exe set-state CODING
.\codex_monitor.exe text detail "Editing main.c"
.\codex_monitor.exe text time "00:02:35"
.\codex_monitor.exe rgb 0 255 0 0
.\codex_monitor.exe rgb 7 0 0 255
.\codex_monitor.exe effect CHASE 0 255 0 64 20 0
.\codex_monitor.exe brightness 64
.\codex_monitor.exe beep double
.\codex_monitor.exe mute 1
.\codex_monitor.exe stress 1000
```

`stress [COUNT]` 在同一 HID handle 上交替送出 `GET_STATUS`/`HEARTBEAT`，用於 request/response 壓測；本次實機 `stress 1000` 結果為 1000/1000 通過。

HID 選擇參數可附加於任何裝置命令：`--vid`、`--pid`、`--usage-page`、`--usage`、`--path`。

`rgb` 索引為 0～7。`led-all` 依序接受八組 RGB（24 個數值）。原本 9-byte `SET_LED_ALL` 仍可使用，會設定前三顆並熄滅其餘五顆。完整協定見 Documents/Protocol.md。

## Codex JSONL 監控與離線測試

Windows Host 可啟動 `codex exec --json` 或 replay JSONL。Windows Host 以 `CreateProcessW` 啟動，stdout/stderr 使用分離 pipe，stderr 由獨立讀取執行緒排空並保留診斷輸出，不用 shell 串接使用者輸入。另有下述本機桌面會話橋接模式，兩種模式皆不會代替使用者核准命令。

### 追蹤 Codex 桌面會話

可雙擊專案根目錄的 `Start-CodexMonitor.bat` 啟動背景監控。若已有監控程序，啟動檔會顯示其 PID 並保留現有程序，避免重複控制 HID。新啟動的程序會自動追蹤最新對話，日誌位於 `build-hidapi/watch-launch.out.log` 與 `build-hidapi/watch-launch.err.log`。重新開機後可再次雙擊啟動。
可雙擊 `Stop-CodexMonitor.bat` 停止本專案的背景監控。停止後約五秒，OLED 會顯示「已斷線」。

若現有程序為固定對話模式，請先停止該 PID，再執行啟動檔以使用自動模式。可在 PowerShell 執行 `Stop-Process -Id <PID>` 停止監控。

`Tools/Watch-CodexSession.ps1` 預設自動追蹤本機 `.codex/sessions` 中最近開始任務的主對話，每兩秒檢查一次。開啟新對話或續用舊對話時會自動切換。子代理紀錄會被略過，其他對話後續寫入工具輸出不會搶走監控。此模式涵蓋本機所有 Codex 專案。腳本每秒送出 HEARTBEAT，只輸出選取的紀錄檔名及狀態名稱，不會輸出會話內容。桌面紀錄格式可能隨 Codex 版本變動，事件映射屬於推導結果。

```powershell
cmake --build build-hidapi
.\Tools\Watch-CodexSession.ps1 -FollowLatest
```

不帶參數也會自動追蹤。若要固定監控某一個對話，可改用
`.\Tools\Watch-CodexSession.ps1 -ThreadId <UUID>` 或傳入 `-SessionFile <JSONL 路徑>`。
監控程式需要持續執行。重新開機後請重新啟動監控程式。

先燒錄 `build-firmware/codex-integration-compiled/CodexMonitor.ino.hex`，其中修正 HID 處理後時間戳記過舊可能造成的誤斷線。以 Ctrl+C 停止前景監控。`-NoDevice -DurationSeconds 3` 可測試事件映射。若另有背景監控，請先停止該程序以避免多個 Host 同時控制裝置。

離線模擬不需要 Codex、HID 裝置或 API key：

```powershell
.\build-ninja\codex_monitor.exe simulate
.\build-ninja\codex_monitor.exe replay Tests/fixtures/codex_success.jsonl
.\build-ninja\codex_monitor.exe replay Tests/fixtures/codex_failure.jsonl
.\build-ninja\codex_monitor.exe replay Tests/fixtures/approval_simulated.jsonl
```

連接實機並啟動 Codex CLI：

```powershell
.\build-vs\Release\codex_monitor.exe monitor `
  --prompt "Analyze main.c" --codex codex.exe
```

事件映射如下。`turn.started`→THINKING，`file_change`→CODING，含 test/pytest/ctest/cargo test 等命令→TESTING，`approval`→WAIT_APPROVAL，成功 `turn.completed`→COMPLETED，`turn.aborted` 或桌面 `turn_aborted`→ABORTED，`turn.failed` 或頂層 `error`→ERROR。中止顯示「已中止」、橙色恆亮且不鳴叫。普通工具命令的非零 exit code 不直接宣稱整個 turn 失敗，最後以 turn 終態為準。HID 斷線以 1、2、4、5 秒退避重試。重連後重新 GET_VERSION、同步目前狀態與文字，再恢復 heartbeat。

## 驗收與已知限制

Host 協定、事件 parser、狀態映射、離線模擬、Windows vendor-defined HID enumeration、實機 GET_VERSION/GET_STATUS/SET_STATE/SET_TEXT，以及同一連線 1000 筆 HID 往返均已驗證。以下仍需要接上外部模組與儀器：D8 高/低電位實測、OLED 0x3C、WS2812 GRB 方向、USB suspend/reset 後功耗、5 秒拔線重連、LED/OLED/Buzzer 同步時序與 USB 峰值電流；SRAM/Flash map 已記錄編譯摘要，但尚未做額外電流量測。

Arduino AVR Core 的 USB suspend flag 由 `USBDevice.isSuspended()` 讀取，但 Arduino Core 本身並不替 sketch 自動關閉外部負載；本程式在 loop 中停掉 Buzzer 與 WS2812 輸出，仍需實機量測。OLED 初始化失敗時未有硬體錯誤回傳機制，HID 仍可處理命令；需要在實機加上診斷紀錄後再宣稱通過。

## Codex 開發指令（複製自設計說明）

請先閱讀本設計說明及現有 repository（若有），列出開發計畫、依賴版本及硬體假設。依第 10 節順序實作 MCU 韌體、Windows C Host 軟體與測試，優先完成可重現的 USB HID 通訊與手動狀態控制，再串接 Codex 事件。每個功能應可獨立測試，提供完整 README、建置步驟及驗收記錄。遇到函式庫限制時先確認實際 descriptor 與 API 版本，說明必要修改，不要任意改動硬體腳位或通訊協定。

目前硬體配置為 D8 Buzzer LOW 發聲、HIGH 靜音，D6 控制八顆 WS2812B，OLED I2C D2/D3，Host 與 MCU 採 USB HID 雙向 64 Bytes Report。D8 為最新腳位調整，取代原設計文件的 D10。
