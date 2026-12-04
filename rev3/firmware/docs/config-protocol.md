# H70 REV3 설정 프로토콜 (v1 초안) — 펌웨어 ↔ 키 매핑 웹앱

- 상태: **v1, 펌웨어 구현 완료 (2026-12-03)**. 모든 명령을 Windows HID API로 실물 확인했다(DFU 두 명령 제외). 값을 바꾸면 이 문서와 `proto_ver`를 같이 올린다. 시험 스크립트: `tools/h70cfg.ps1`.
- 담당:
  - 펌웨어 구현: 이 저장소의 `rev3/firmware`
  - 웹앱: 이 저장소의 `tools/configurator`
- 함께 쓰는 자료 (같은 `docs/` 폴더):
  - `h70-rev3-layout.json`: 키 79개의 중심 좌표와 SW·펌웨어 인덱스. REV3 PCB에서 추출했다.
  - `h70-keycodes.json`: 펌웨어 `main.h`의 `KC_*` 168개 이름과 값, 그리고 인코딩 규칙.
  - `rgb-bus-protocol.md`: RGB 동작 (색상 0~254 색상환, 255 흰색, 밝기 0~255).

## 1. 연결 방식
- **WebHID** (Chrome/Edge). 키보드의 기존 HID 인터페이스에 **벤더 컬렉션**을 하나 추가한다.
  - Usage Page `0xFF60`, Usage `0x61`, Collection(Application)
  - Report ID `3`, Usage `0x62`, Report Size 8, Report Count 32, **Feature** (Data, Var, Abs)
- 웹앱 `requestDevice` 필터: `{ vendorId: 0x0507, productId: 0x0507, usagePage: 0xFF60, usage: 0x61 }`
- **먼저 확인할 위험:** 같은 인터페이스에 키보드 컬렉션(보호 대상)이 함께 있다. Chrome은 보호 컬렉션만 막고 벤더 컬렉션은 열어 주는 것으로 알고 있지만, 직접 확인하지는 못했다. 펌웨어 첫 빌드에서 `ECHO` 명령으로 가장 먼저 확인한다. 막히면 별도 HID 인터페이스(복합 장치)로 바꾼다.
- 엔드포인트는 추가하지 않는다. 모든 통신은 제어 전송(SET_REPORT / GET_REPORT, Feature)으로 한다.

## 2. 요청과 응답
```
요청:  sendFeatureReport(3, req)       req[0]=cmd, req[1..31]=인자
응답:  receiveFeatureReport(3) → resp   resp[0]=cmd(되돌림), resp[1]=status, resp[2..31]=데이터
```
- 요청을 보낸 뒤 응답을 읽는다. 한 번에 한 요청만 처리한다.
- **실제 응답 바이트 (2026-12-03 실물 확인):** Windows HID API와 WebHID(Chrome 158) 모두 Report ID를 포함한 **33바이트** `[0x03, cmd, status, data...]`로 받는다. 위 `resp[0..]`는 Report ID를 뺀 위치다.
- `status` 값:

| 값 | 뜻 |
|---|---|
| 0 | OK |
| 1 | 모르는 명령 |
| 2 | 인자 오류 |
| 3 | 처리 중(BUSY), 다시 읽기 |
| 4 | Flash 오류 |

- 여러 바이트 값은 리틀 엔디언이다.

## 3. 명령
| cmd | 이름 | 요청 인자 | 응답 데이터 |
|---|---|---|---|
| `0x00` | ECHO | 아무 바이트 | 요청 `[1..31]`을 그대로 돌려준다 (연결 시험) |
| `0x01` | GET_INFO | — | proto_ver(1), fw_ver(3: major, minor, patch), board(6, ASCII `H70R3\0`), key_count(1)=71, layers(1)=2, usb_speed(1: 0=HS, 1=FS), usb_fs_forced(1), cfg_source(1: 0=기본값, 1=Flash), dirty(1: 저장 안 된 변경 있음) |
| `0x02` | GET_KEYMAP | layer(1), start(1), count(1, ≤13) | count × 키코드(u16) |
| `0x03` | SET_KEYMAP | layer(1), start(1), count(1, ≤13), count × 키코드(u16) | — (RAM에 바로 반영, 저장은 SAVE) |
| `0x10` | GET_RGB | — | color(1), bright(1), max_bright(1) |
| `0x11` | SET_RGB | color(1), bright(1), max_bright(1) | — (바로 반영) |
| `0x20` | GET_TIMING | — | hold_ms(u16), debounce_ms(u16) |
| `0x21` | SET_TIMING | hold_ms(u16, 50~1000), debounce_ms(u16, 1~50) | — |
| `0x30` | SAVE | — | — (Flash에 저장. 끝날 때까지 BUSY) |
| `0x31` | LOAD_DEFAULTS | — | — (RAM을 펌웨어 기본값으로. 저장은 SAVE) |
| `0x32` | RELOAD | — | — (RAM을 Flash 저장값으로) |
| `0x40` | DFU_H723 | magic(4) = `0x44465521` | 응답 뒤 H723이 USB DFU로 들어간다 (키보드 연결이 끊김). 돌아오기: DFU에서 Start/Go(0x08000000), NRST 리셋, 또는 USB 다시 꽂기 (Go는 펌웨어가 스스로 리셋해 받아 줌, 2026-12-03 확인) |
| `0x50` | GET_SWITCHES | — | `[0..8]` 지금 눌린 스위치 비트맵, `[9..17]` 마지막 GET_SWITCHES 뒤로 한 번이라도 눌린 스위치(읽으면 지움), `[18]` 지금 레이어(`LayerState`, 0/1). 비트 i = `fw_index` i (바이트 `i>>3`, 비트 `i&7`), 디바운스 뒤 값. 부팅 직후 무시된 누름도 포함. 펌웨어가 모르면 status 1 (2026-12-03 추가, `proto_ver`는 1 그대로: 웹앱이 status로 판단) |
| `0x41` | DFU_F072 | magic(4) = `0x44465521` | F072가 DFU로 들어간다 (J9 USB로 PC에 잡힘) |

- 레이어는 0과 1. 인덱스(`start`)는 `fw_index` 0~70이다(`h70-rev3-layout.json`).
- 키코드 인코딩은 `h70-keycodes.json`의 `encoding`과 같다.

| 범위 | 뜻 |
|---|---|
| 1~255 | HID 키보드 usage (0xE0~0xE7은 수식키) |
| 5000~ | 특수 기능: `KC_FN1` 5000, `KC_TD0/1` 5001/5002, RGB 5100~5105, `KC_BOOT` 5200, `KC_NRST` 5201, `KC_F072_DFU` 5202 |
| 10000 + usage | 미디어 키 (Consumer) |
| 30000 + kc | 홀드탭: 짧게 누르면 kc, 길게 누르면 같은 자리의 레이어 1 키 |
| 50000 + kc | 홀드탭: 짧게 누르면 kc, 누르는 동안 레이어 1 (Fn) |

- `max_bright`는 밝기 상한이다. 실제로 나가는 밝기는 min(bright, max_bright)이다. 케이블이 나빠 전압이 떨어질 때 쓴다.

## 4. 저장 (펌웨어 쪽)
- **위치:** H723 Flash 마지막 섹터(`0x080E0000`, 128 KB). 펌웨어는 앞쪽 약 28 KB만 쓴다.
- **형식:** 헤더(매직 `H70C`, 버전, 길이, CRC32) + keymap[2][71] u16 + RGB 3바이트 + 타이밍.
  - 부팅할 때 CRC가 맞으면 저장값을 쓰고, 아니면 펌웨어 기본값을 쓴다.
- **SAVE 동작:** 섹터를 지우고 다시 쓴다. 단일 뱅크라 **지우는 동안(1~2초) Flash 접근이 멈춘다.** 그동안 키 입력과 USB 응답도 멈춘다. 그래서 웹앱은 SAVE를 보낸 뒤 BUSY가 풀릴 때까지 GET_INFO를 0.5초 간격으로 다시 시도한다.
- **처리 방식:** 무거운 일(SAVE, DFU)은 USB 인터럽트 안에서 하지 않는다. 가장 낮은 우선순위 인터럽트(PendSV)로 넘겨서 처리한다. 메인 루프(스캔 전용)는 건드리지 않으니 **스캔 성능에 영향이 없다.**

## 5. 웹앱에 바라는 화면 (사용자가 정한 첫 버전 기능)
1. **키 매핑 (레이어 0·1):**
   - 배열 그림에서 키를 누르면 키코드를 고른다. 일반 키, 수식키, 미디어, Fn·레이어, RGB, 홀드탭(기본 키 + 방식) 중에서 고른다.
   - 바꾼 내용은 바로 키보드에 반영하고(SET_KEYMAP), 저장 버튼으로 SAVE를 보낸다.
2. **RGB:** 색상(색상환 + 흰색), 밝기, 최대 밝기 상한을 슬라이더로 조절한다.
3. **타이밍:** 홀드탭 시간(기본 250 ms), 디바운스(기본 20 ms).
4. **상태·도구:**
   - 펌웨어 버전과 USB 속도(HS/FS, FS로 전환됐는지)를 보여 준다.
   - H723 DFU, F072 DFU 버튼을 둔다(확인 대화상자 포함).
   - 기본값으로 되돌리기, 설정을 JSON으로 내보내기·가져오기.
- **배열 그림:** `h70-rev3-layout.json`에는 키 중심만 있고 키캡 폭이 없다(`w_u: null`). 폭을 앱에서 직접 지정하거나 KLE JSON으로 불러오게 한다.
  - 대체 풋프린트(`alternate: true`)는 6.25u 스페이스 배열용이다. 사용자가 7u/6.25u 배열을 고르게 한다.
  - SW71(MX75)은 6.25u에서만 존재한다.

## 6. 진행 순서
1. **펌웨어:** 벤더 컬렉션 + ECHO/GET_INFO만 먼저 넣는다. 웹앱 쪽에서 WebHID 접근이 되는지 확인한다(위험 확인).
2. **웹앱:** 실제 키보드 없이도 개발할 수 있게, 이 문서대로 동작하는 가짜 장치(mock)로 먼저 화면을 만든다.
3. **펌웨어:** 나머지 명령과 Flash 저장을 넣는다.
4. 실물에서 함께 시험한다.
