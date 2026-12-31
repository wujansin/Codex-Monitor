# Codex Monitor 專案架構

## 1. 系統目的

Codex Monitor 將 Codex 工作事件轉為桌面上的實體聲光與文字提示。Windows 端負責取得事件、判讀工作狀態並透過 USB HID 傳送命令。Arduino Micro 韌體負責接收命令、維護裝置狀態及驅動 OLED、八顆 WS2812B 與低電位有效的 Buzzer。

裝置不執行 AI 模型，也不代替使用者核准操作。主機傳送狀態與參數，LED 動畫及提示音的時序由韌體自行產生。

## 2. 整體架構

```mermaid
flowchart TD
    A[Codex CLI JSONL] --> B[Host process_runner]
    B --> C[Host event_adapter]
    D[JSONL fixture] --> C
    C --> E[Host codex_monitor]
    F[本機 Codex session JSONL] --> G[Watch-CodexSession.ps1]
    G --> H[Host CLI set-state / heartbeat]
    E --> I[Host protocol + usb_hid]
    H --> I
    J[Host 手動 CLI 命令] --> I
    I <-->|USB HID 64-byte report| K[Firmware usb_hid]
    K --> L[Firmware protocol]
    L --> M[Firmware state_machine]
    L --> N[外設控制]
    M --> N
    N --> O[OLED / I2C]
    N --> P[WS2812B / D6]
    N --> Q[Buzzer / D8]
```

系統分成事件來源、主機控制、USB 傳輸、韌體及外設五個部分。桌面會話追蹤與 CLI JSONL 解析是兩條獨立路徑，最終共用 HID 命令格式。離線模擬可將主機輸出導向文字記錄，無須裝置或 Codex。

## 3. 目錄與模組責任

| 位置 | 責任 |
|---|---|
| `Firmware/CodexMonitor/` | Arduino sketch、USB HID 介面、命令處理、狀態機與外設驅動。 |
| `Host/` | C11 Windows CLI、HIDAPI 傳輸、協定封裝、事件轉換及 Codex 子程序管理。 |
| `Tools/` | 韌體建置、中文字形產生、桌面會話追蹤與啟動腳本。 |
| `Tests/` | 協定、事件映射、監控邏輯的 C 測試，PowerShell 追蹤測試及 JSONL 範例。 |
| `Documents/` | 硬體接線、協定、測試紀錄與本文件。 |
| `build*` | 各工具鏈的建置產物與日誌，建置時可重新產生。 |
| `Start-CodexMonitor.bat` | Windows 桌面監控啟動入口，呼叫 PowerShell 啟動器。 |
| `README.md`、`設計說明.md` | 操作及建置指南、原始工程規格。硬體配置以現行程式設定與 README 為準。 |

### Host

| 模組 | 責任 |
|---|---|
| `main.c` | 解析 CLI 參數，選擇手動命令、模擬、重播或監控流程，管理 HID 生命週期。 |
| `protocol.c/.h` | 建立與驗證 64-byte 封包、解碼回應及提供命令名稱。 |
| `usb_hid.c/.h` | 以 VID/PID、Usage 或 path 篩選裝置，透過 HIDAPI 交換報告及重試。 |
| `event_adapter.c/.h` | 將 JSONL 轉成事件，辨識測試命令；可使用 cJSON，並提供有界限的欄位擷取備援。 |
| `codex_monitor.c/.h` | 將事件映射成裝置狀態，管理摘要、經過時間、heartbeat 與重連狀態。以傳送函式介面支援實機與模擬。 |
| `process_runner.c/.h` | Windows 上以 `CreateProcessW` 啟動 `codex exec --json`，分別讀取 stdout 與 stderr。 |
| `config.h`、`CMakeLists.txt` | 主機端協定常數、裝置預設值、相依套件與測試目標。 |

### Firmware

| 模組 | 責任 |
|---|---|
| `CodexMonitor.ino` | 初始化外設並執行主迴圈；先將 Buzzer 設為靜音，另管理板載 LED 開機提示。 |
| `usb_hid.cpp/.h` | 透過 AVR PluggableUSB 註冊 vendor HID descriptor，處理 IN/OUT report 與 USB 狀態。 |
| `protocol.cpp/.h` | 驗證長度、XOR、參數，分派命令並產生回應；快取上一筆成功命令以避免重送造成重複作用。 |
| `state_machine.cpp/.h` | 保存工作狀態與連線時間，協調外設、靜音及斷線處理。 |
| `oled.cpp/.h`、`oled_zh.h` | 使用 U8g2 page buffer 繪製 SSD1306 畫面，包含繁體中文狀態字形、摘要、時間及連線資訊。 |
| `ws2812.cpp/.h` | 使用 Adafruit NeoPixel 管理狀態動畫、手動燈效與亮度限制。 |
| `buzzer.cpp/.h` | 以非阻塞計時控制短鳴、雙鳴、長鳴與靜音。 |
| `config.h`、`quiet_usb_leds.h` | 腳位、版本、大小與逾時設定，以及建置時停用 USB RX/TX 活動燈的設定。 |

## 4. 事件與資料流

### CLI 監控與離線重播

1. `monitor --prompt` 由 Host 啟動 Codex，讀取 stdout 的 JSONL。stderr 由獨立執行緒排空並提供診斷輸出。
2. `event_adapter` 將識別到的事件轉成 `CodexEvent`；未知事件不改變狀態。
3. `codex_monitor` 更新狀態及文字，透過傳送函式產生 HID 命令，並定期送出 heartbeat。
4. 韌體驗證封包後執行命令，回傳同一序號的結果。外設依韌體內部計時更新。
5. `simulate` 與 `replay` 可使用記錄輸出代替 HID，供無裝置環境驗證映射。

| 事件或條件 | 顯示狀態 |
|---|---|
| `turn.started` | THINKING |
| `file_change` | CODING |
| `command_execution` 且命令符合測試關鍵字 | TESTING |
| 其他 `command_execution` | CODING |
| 可辨識的 approval 事件 | WAIT_APPROVAL |
| `turn.completed` | COMPLETED，若事件標示失敗則為 ERROR |
| `turn.failed` 或頂層 `error` | ERROR |
| `turn.aborted` 或桌面 `turn_aborted` | ABORTED |

測試命令以關鍵字推導，可能誤判；一般工具的非零退出碼不直接代表整個 turn 失敗。`THINKING` 表示工作開始，無法取得模型內部思考。非互動 CLI 不保證提供核准事件。

### 桌面會話追蹤

`Start-CodexMonitor.bat` 呼叫 `Tools/Start-CodexMonitor.ps1`。啟動器檢查既有 watcher，避免重複啟動，再於背景執行 `Watch-CodexSession.ps1` 並將輸出寫入 `build-hidapi` 日誌。

Watcher 預設依最近的 `task_started` 時間選取主會話，略過子代理，每兩秒重新搜尋。這也支援續用較早建立的對話。沒有任務開始事件時以檔名建立時間排序。也可用 `-ThreadId` 或 `-SessionFile` 固定來源。腳本增量讀取本機 JSONL，保留尚未完整寫入的行，僅將事件種類及命令分類轉為狀態。它透過呼叫 Host CLI 的 `set-state` 與 `heartbeat` 命令控制裝置，每次呼叫使用各自的程序與 HID 連線。`-NoDevice` 可測試映射。此路徑依賴本機 session 紀錄格式，格式變動可能影響辨識；不會將會話內容輸出至日誌。

腳本先由既有紀錄重建目前進行中的工作，再追蹤新增事件。沒有進行中的工作時顯示 READY。追蹤期間每秒嘗試送出 heartbeat，傳送失敗時會重新嘗試同步狀態。CLI 監控路徑則由同一個 Host 程序維護連線，並以最長五秒的退避間隔處理重連。

## 5. USB HID 與協定邊界

韌體使用 Usage Page `0xFF00`、Usage `0x0001`，提供無 Report ID 的 64-byte interrupt IN/OUT report。原型的 Arduino Micro 預設 VID/PID 為 `0x2341/0x8037`，Host 同時依 Usage 篩選，亦可用 CLI 選項覆寫。USB CDC COM 埠供燒錄與診斷使用。

| Offset | 長度 | 內容 |
|---|---:|---|
| 0 | 1 | CMD |
| 1 | 1 | SEQ，循環序號 |
| 2 | 1 | LEN，DATA 有效長度 0～60 |
| 3～62 | 60 | DATA，未使用部分填 0 |
| 63 | 1 | 前 63 bytes 的 XOR |

HIDAPI 寫入緩衝區在 report 前加 `0x00`，共 65 bytes。該前綴不屬於應用封包。回應 CMD 為 `0x80`，DATA 開頭為原始 CMD 與狀態碼，後續為結果。Host 驗證序號、原始命令及封包內容；傳輸失敗時可用相同封包重試一次。XOR 僅提供簡單錯誤檢查。

主要命令分為查詢（版本、狀態）、狀態與文字更新、LED/蜂鳴器/OLED 手動控制，以及 heartbeat。韌體對完全相同的上一筆成功請求回傳快取結果，避免重複鳴叫。欄位及狀態碼詳見 [Protocol.md](Protocol.md)。

## 6. 韌體執行與硬體

`setup()` 先將 D8 輸出 latch 設為 HIGH，再設為輸出，接著初始化 HID、OLED、LED、狀態機及協定。`loop()` 先處理 HID，再取目前時間並更新狀態機、提示音、LED 和 OLED。各模組以 `millis()` 時間差推進，避免以長時間阻塞等待影響通訊。

| 硬體 | 接線與設定 |
|---|---|
| Arduino Micro | ATmega32U4，原生 USB；目標 `arduino:avr:micro`。 |
| SSD1306 OLED | D2 SDA、D3 SCL，128×64，預設 I2C `0x3C`。 |
| WS2812B | D6 接第一顆 DIN，八顆串接，GRB／800 kHz；目前亮度上限 `8/255`。 |
| Buzzer | D8，LOW 發聲、HIGH 靜音。重置及 bootloader 期間腳位可能為高阻抗。 |

狀態機支援 DISCONNECTED、READY、THINKING、CODING、TESTING、WAIT_APPROVAL、COMPLETED、ERROR、ABORTED。USB 配置完成後開機雙鳴，每聲 100 ms、間隔 100 ms。等待核准使用雙鳴，完成與錯誤各長鳴 500 ms。中止不鳴叫。開機與完成提示會先播完，重送相同狀態不重播。有效命令更新連線時間，超過約五秒未收到命令則清除任務文字並進入斷線狀態。USB 未配置或暫停時關閉 LED 輸出及 Buzzer，開機枚舉後另有 LED 等待機制。

| 狀態 | LED 效果 | 自動提示音 |
|---|---|---|
| DISCONNECTED | 紅色慢閃 | 無 |
| READY | 藍色恆亮 | 無 |
| THINKING | 紫色呼吸 | 無 |
| CODING | 綠色流水 | 無 |
| TESTING | 青色流水 | 無 |
| WAIT_APPROVAL | 黃色閃爍 | 雙鳴 |
| COMPLETED | 綠色恆亮 | 長鳴 500 ms |
| ERROR | 紅色快閃 | 長鳴 |
| ABORTED | 橙色恆亮 | 無 |

手動 LED 命令可覆寫狀態燈效。收到 `SET_STATE` 後恢復狀態燈效，靜音設定則控制 Buzzer。OLED 的中文狀態名稱使用 Flash 中的點陣字形，`SET_TEXT` 的詳細文字及時間欄位接受可列印 ASCII。

外設電壓、供電能力、I2C 上拉及 Buzzer 輸入規格須依實物確認。接線與電氣驗證事項見 [Hardware.md](Hardware.md)。

## 7. 建置、測試與維護

Host 使用 CMake，HIDAPI 與 cJSON 依建置環境偵測。沒有 HIDAPI 時仍可建置離線模式，裝置命令會回報不可用。韌體使用 Arduino AVR Core、U8g2 與 Adafruit NeoPixel。使用 `Tools/Build-Firmware.ps1` 可套用 USB 活動燈設定。完整安裝與燒錄步驟見 [README](../README.md)。

離線測試範例

```powershell
cmake -S Host -B build-ninja -G Ninja -DCODEX_BUILD_TESTS=ON -DCODEX_ENABLE_HID=OFF
cmake --build build-ninja
ctest --test-dir build-ninja --output-on-failure
.\build-ninja\codex_monitor.exe replay Tests/fixtures/codex_success.jsonl
```

`Tests/test_protocol.c`、`test_event_adapter.c`、`test_monitor.c` 分別驗證封包、事件與狀態處理；PowerShell 測試涵蓋會話追蹤。實機驗證需另外檢查 HID 往返、拔插、OLED 顯示、LED 顏色、Buzzer 電位及 USB 電流。既有測試結果與尚未量測項目見 [TestReport.md](TestReport.md)。

修改協定時，應同步檢查 Host 與 Firmware 的常數、命令列舉、編解碼、回應與測試向量。修改腳位、亮度或狀態行為時，更新韌體設定、接線文件及測試。桌面事件格式變更時，需同時檢查 PowerShell 映射與測試；CLI JSONL 映射則由 Host adapter 維護。

原始設計說明與部分歷史紀錄仍保留三顆 LED、D10 或亮度上限 64 等舊設定。本文件依現行 `Firmware/CodexMonitor/config.h` 描述八顆 LED、D8 與上限 8；調整硬體時也應核對各份文件的版本。CLI 事件摘要可能包含命令或路徑，使用實機顯示時應留意內容。桌面 watcher 僅傳送狀態名稱。
