# USB HID protocol record

## HID interface

韌體直接使用 Arduino AVR Core `PluggableUSBModule` 產生單一 vendor-defined HID interface：

- Usage Page `0xFF00`、Usage `0x01`
- Class `0x03`、Subclass `0`、Protocol `0`
- no Report ID
- interrupt IN 64 bytes、interrupt OUT 64 bytes、10 ms interval

HIDAPI 的應用層 write buffer 是 65 bytes：`buffer[0] = 0`，`buffer[1..64]` 才是下表的 64-byte report。Host 會接受 64-byte read，也會在實際 API 回傳 65 bytes 且第一 byte 為 0 時去除前綴；任何其他長度視為錯誤。

## Report layout

| Offset | Bytes | Field |
|---:|---:|---|
| 0 | 1 | CMD |
| 1 | 1 | SEQ |
| 2 | 1 | LEN，0..60 |
| 3..62 | 60 | DATA；未使用部分清 0 |
| 63 | 1 | XOR of byte 0..62 |

韌體先驗證 report size、LEN、XOR，再做命令副作用。短 report 直接丟棄；完整但格式錯誤的 report 回覆 `CMD=0x80`、原始 SEQ、`DATA[0]=原始 CMD`、`DATA[1]=status`。錯誤封包不更新 heartbeat。正常命令在 USB session 內快取 request/response；完全相同重送只回覆快取，不重播 Buzzer。不同 bytes 即使 SEQ 相同也會執行為新命令。

## Command summary

| CMD | DATA | 成功結果 |
|---:|---|---|
| 01 | GET_VERSION | proto major/minor, fw major/minor/patch, led count |
| 02 | SET_STATE(state 0..8) | none |
| 03 | SET_TEXT(line 0/1, printable ASCII) | none |
| 04 | SET_LED_RGB(index,R,G,B) | none |
| 05 | SET_BUZZER(pattern 0..3) | none |
| 06 | GET_STATUS | state, link, mute, brightness, effect, buzzer_on |
| 07 | CLEAR_DISPLAY | none |
| 08 | SET_LED_BRIGHTNESS(request) | effective brightness, max 64 |
| 09 | HEARTBEAT | current state |
| 0A | SET_LED_EFFECT(effect,R,G,B,brightness,speed,repeat) | none |
| 0B | SET_LED_ALL, 24 RGB bytes for 8 pixels; 9 bytes sets first 3 and turns remaining 5 off | none |
| 0C | SET_OLED_CONTRAST(0..255) | none |
| 0D | SET_MUTE(0/1) | none |

Status codes：`00 OK`、`01 ERR_UNKNOWN_CMD`、`02 ERR_BAD_LENGTH`、`03 ERR_BAD_XOR`、`04 ERR_BAD_PARAM`、`05 ERR_BUSY`、`06 ERR_INTERNAL`。

八顆版本的 SET_LED_RGB 索引為 0～7。SET_LED_ALL 的 24 bytes 依序為 R0,G0,B0 到 R7,G7,B7；為相容原協定，9 bytes 會設定前三顆並熄滅其餘五顆。HID report 仍固定 64 bytes。

## State/animation rules implemented

狀態 `0x08 ABORTED` 表示任務中止，OLED 顯示「已中止」，LED 橙色恆亮且不自動鳴叫。`0x07 ERROR` 仍使用紅色快閃與長鳴。

開機 LED 在 USB configured 後保持熄滅，直到收到第一筆有效命令，或等待 5000 ms 後顯示 DISCONNECTED 紅色慢閃。這段等待避免開機枚舉時出現短暫紅光。

初始狀態為 DISCONNECTED。Host 任一有效命令更新 `last_host_ms`；超過 5000 ms 沒有有效命令，狀態回到 DISCONNECTED、清除文字、取消提示音與 manual LED effect。相同狀態不重播 Buzzer、不重置動畫；如果該狀態是從 manual LED override 恢復，會重啟該狀態動畫。所有時間差使用 `uint32_t` 無號減法。

Buzzer 是非阻塞狀態機：SHORT `LOW 100 ms`、DOUBLE `LOW 100 / HIGH 100 / LOW 100 ms`、LONG `LOW 500 ms`；任何取消、mute、suspend、disconnect 都恢復 D8 `HIGH`。
USB 配置完成後播放一次 DOUBLE。COMPLETED 與 ERROR 播放 LONG。開機及完成提示不因一般狀態切換而截斷，靜音或 USB 暫停仍會立即取消。

HostLink 的重連退避為 1、2、4、5 秒上限；重新取得介面後，CodexMonitor 先送 GET_VERSION，再送目前期望狀態與兩行文字，之後恢復每秒 HEARTBEAT。每次只保留一個同步 HID request/response，避免 monitor 與 heartbeat 共用 handle 時交錯。
