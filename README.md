# MasterPiece H70

키보드 **MasterPiece H70**의 PCB(KiCad)와 펌웨어(STM32CubeIDE)를 리비전별로 짝지어 둔 저장소.

- **MCU**: STM32H723ZGT6
- **USB**: 외장 USB High-Speed PHY(USB3300) 사용 (REV3 기준)
- **스위치**: MX·Alps 겸용 풋프린트 79개 (REV3 기준)
- **조명**: WS2812B RGB LED (REV3 기준)

## 리비전별 짝

| 리비전 | PCB | 펌웨어 |
|---|---|---|
| REV1 | [`rev1-2/pcb-rev1`](rev1-2/pcb-rev1) | [`rev1-2/firmware`](rev1-2/firmware) (`H70`) |
| REV2 | [`rev1-2/pcb-rev2`](rev1-2/pcb-rev2) | [`rev1-2/firmware`](rev1-2/firmware) (`H70`) |
| REV3 | [`rev3/pcb`](rev3/pcb) | [`rev3/firmware`](rev3/firmware) (`H70_REV3`) |

REV1과 REV2는 같은 펌웨어(`H70`)를 쓰고, REV3만 `H70_REV3`을 쓴다.

## 폴더 구성

```
rev1-2/pcb-rev1, pcb-rev2   REV1·REV2 PCB (KiCad)
rev1-2/firmware             REV1·REV2 펌웨어 (H70)
rev3/pcb                    REV3 PCB (KiCad)
rev3/firmware               REV3 펌웨어 (H70_REV3) + docs/(설정 프로토콜 등) + tools/
rev3/firmware-bin           REV3 빌드된 .bin (H723 메인 MCU, F072)
tools/configurator          키 매핑·RGB·타이밍 설정 웹앱 (WebHID)
```

| 경로 | 내용 |
|---|---|
| `pcb-*` | KiCad 프로젝트 `MasterPiece.kicad_pro`와 제작 파일 `production/`. REV2·REV3는 BOM(`bom.xls`) 포함 |
| `firmware` | STM32CubeIDE 프로젝트. `.ioc`에서 핀·클록 설정을 볼 수 있다 |

## 키 매핑 웹앱

`tools/configurator`는 REV3 펌웨어의 설정 프로토콜(`rev3/firmware/docs/config-protocol.md`)로 키 매핑·RGB·타이밍을 바꾸는 정적 웹앱이다. Chrome/Edge(WebHID)에서 돈다. 설치 없이 `start.bat`(Windows) 또는 `python serve.py`로 로컬 서버를 켜서 쓴다. 자세한 내용은 [tools/configurator/README.md](tools/configurator/README.md). 가짜 장치로 시작하면 키보드 없이도 화면을 볼 수 있다.

![키 매핑 화면](tools/configurator/docs/real-device-2026-12-03.jpg)

## 사용법

- **PCB**: KiCad에서 `MasterPiece.kicad_pro`를 연다.
- **펌웨어**: STM32CubeIDE에서 *File → Import → Existing Projects into Workspace*로 `firmware` 폴더를 가져온다.

`rev3/firmware-bin`의 `.bin`은 REV3 펌웨어를 빌드한 결과다(2026-12-03 빌드). 최신 소스와 맞는지 확신이 필요하면 소스를 직접 빌드한다.

빌드 결과물(`.elf` 포함), 워크스페이스, KiCad 백업·캐시, STEP 파일은 올리지 않았다. KiCad에서 다시 내보낼 수 있다.

변경 내역은 [CHANGELOG.md](CHANGELOG.md).

## 라이선스
- 소프트웨어(펌웨어 자체 코드, 웹앱, 문서): [MIT](LICENSE)
- 하드웨어(KiCad PCB·회로도): [CERN-OHL-P-2.0](LICENSE-HARDWARE.txt)
- `Drivers/`, `Middlewares/` 아래 ST HAL·CMSIS·USB 라이브러리는 각 폴더의 `LICENSE.txt`를 따른다.
