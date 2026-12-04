# MasterPiece 키보드 설정 웹앱 (WebHID) — H70 REV3, H22

MasterPiece H70 REV3와 H22(22키 넘버패드)의 키 매핑·RGB·타이밍·키 입력 시험·상태/DFU를 브라우저(Chrome/Edge)에서 바꾸는 웹앱. 설치 없이 정적 파일만으로 돈다. 폴더 이름은 처음 만든 보드를 따라 `h70-configurator` 그대로 둔다.

- 규격: 저장소의 `rev3/firmware/docs/config-protocol.md` (v1). H22(22키 넘버패드)는 이 저장소에 포함되지 않는다.
- `data/`의 `h70-rev3-layout.json`, `h70-keycodes.json`은 H70 `docs/`에서, `h22-layout.json`, `h22-default-keymap.json`은 `docs/`에서 복사한 사본이다. 원본이 바뀌면 다시 복사한다(사본을 고치지 않는다).
- `data/default-keymap.json`은 H70 펌웨어 `Core/Inc/main.h`의 기본 키맵을 읽어 만든 값으로, 가짜 장치(mock)의 기본값에만 쓴다.

## 보드
| | H70 REV3 | H22 |
|---|---|---|
| VID / PID | 0x0507 / 0x0507 | 0x0507 / 0x0022 |
| GET_INFO board | `H70R3` | `H22` |
| 키 | 71 (배열 선택 7u/6.25u, Caps) | 22 (세로 2u 2개, 가로 2u 1개) |
| RGB | 있음 | 없음: GET_RGB status 1 → RGB 메뉴와 RGB 키코드 숨김 |
| DFU | H723(0x40)·F072(0x41) 버튼 둘 | 버튼 하나(0x40, 0x41도 같은 동작) |

장치 선택 창은 두 PID를 모두 받는다. 연결하면 PID로 먼저 고르고 GET_INFO의 board(없으면 key_count)로 확정한다. 보드 정의는 `src/boards.js` 한곳에 있다. 허용한 장치가 두 보드에 걸쳐 있으면 선택 창을 다시 띄운다.

## 실행
WebHID는 보안 출처(localhost 또는 https)에서만 된다.

**`start.bat`을 더블클릭**하면 로컬 서버(`serve.py`, 포트 8770)를 작은 창으로 켜고 Chrome(없으면 Edge)으로 `http://localhost:8770/`를 연다. 서버가 이미 켜져 있으면 브라우저만 연다. 서버를 끄려면 작업 표시줄의 "H70 설정 서버" 창을 닫는다. 파일이 있는 폴더를 그대로 열므로 작업본과 Project 승격본 어디서든 쓸 수 있다.

손으로 켤 때:
```powershell
python serve.py
```
`serve.py`는 `python -m http.server`와 같지만 캐시를 꺼서(`Cache-Control: no-store`) 웹앱을 고친 뒤에도 강력 새로고침 없이 새 파일이 열린다. 127.0.0.1에만 연다.

열린 화면에서 **키보드 연결**(처음 한 번은 장치 선택 창에서 키보드 고르기) 또는 **가짜 장치로 시작**.

가짜 장치 옵션(주소 뒤에 붙임):
- `?board=h22`: H22 넘버패드 장치 (RGB 없음, 22키)
- `?fw=stage1`: ECHO·GET_INFO만 되는 장치(펌웨어 1단계)
- `?fw=stage2`: GET_SWITCHES(키 입력 시험의 스위치 상태)만 없는 장치(15:47 빌드 전 펌웨어와 같음)
- `?rid=1`: 응답 앞에 Report ID(3)를 붙여 33바이트로 주는 장치

## 시험
```powershell
node --test tests/*.test.js
```
프로토콜 정규화, mock 장치의 모든 명령, SAVE BUSY 대기, DFU, 키코드 분류, 배열(7u/6.25u) 폭, KLE 읽기, H22(필터·보드 고르기·22키 키맵·RGB 없음·DFU·세로 2u 배열 겹침 없음·키코드 숨김)를 확인한다.

## 구조
| 파일 | 하는 일 |
|---|---|
| `src/boards.js` | 보드 정의(PID, GET_INFO board, 배열·기본값 파일, RGB 유무, DFU 구성, 숨길 키코드), 장치 필터, 보드 고르기 |
| `src/protocol.js` | 명령 번호, 요청 32바이트 만들기, 응답 정규화(Report ID 앞붙임 처리), GET_INFO 해석 |
| `src/device.js` | HIDDevice(실물·mock) 위에서 명령 주고받기, 요청 직렬화, SAVE 대기, 지원 안 하는 명령은 null |
| `src/mock-device.js` | 규격대로 동작하는 가짜 장치 |
| `src/keycodes.js` | 키코드 표기·분류, 홀드탭(30000+/50000+) 해석 |
| `src/keytest.js` | 키 입력 시험: 브라우저 키 코드 → 키코드 표, 키맵에서 스위치 찾기, GET_SWITCHES 비트맵 해석 |
| `src/layout.js` | 배열 선택, 키캡 폭·높이(H22는 `w_u`·`h_u`, H70은 중심 간격으로 추정), 배열 범위, KLE 읽기·짝짓기 |
| `src/app.js` | 화면 |

## 키 입력 시험
- **스위치 상태**: 펌웨어의 GET_SWITCHES(0x50, 펌웨어 2026-12-03 15:47 빌드부터)로 물리 스위치를 33 ms마다 읽는다. Fn·RGB·시스템 키도 보인다. 펌웨어가 지원하지 않으면 꺼진다. `[9..17]` 래치는 먼저 읽은 쪽이 지우므로, 다른 도구와 동시에 읽으면 짧은 누름이 한쪽에만 보인다.
- **PC가 받은 입력**: 브라우저 키 이벤트를 키맵과 맞춰 표시한다. PC로 나가지 않는 키와 운영체제가 가져가는 조합(Win, Alt+Tab)은 잡히지 않는다.
- 가짜 장치에서는 PC 입력을 스위치 누름으로 흉내 내므로 두 방식 모두 시험할 수 있다.

## 알려진 점
- H22 실물(2026-12-03): Chrome WebHID로 열림(0xFF60 컬렉션, 응답 33바이트 Report ID 포함), ECHO·GET_INFO·키맵·타이밍·SAVE(0.14 s)·RELOAD·GET_SWITCHES 확인. 화면: `docs/h22-real-device-2026-12-03.png`.
- H70은 키캡 폭이 PCB 자료에 없어 중심 간격으로 추정했다(`layout.js`의 `DEFAULT_WIDTHS`). 키를 골라 고치거나 KLE로 불러오면 브라우저(localStorage)에 남는다.
- MX80(Caps 1.25u 대체 풋프린트)은 6.25u 스페이스와 따로 고르게 했다.
- Claude 데스크톱 앱의 내장 브라우저는 WebHID 선택 창을 띄우지 못한다(빈 목록). 실물 시험은 Chrome에서 한다.
- `python -m http.server`로 열면 웹앱을 고친 뒤 브라우저가 예전 모듈 파일을 쓸 수 있다(Ctrl+Shift+R 필요). `serve.py`/`start.bat`은 캐시를 꺼서 이 문제가 없다.
