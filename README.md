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

| 경로 | 내용 |
|---|---|
| `pcb-*` | KiCad 프로젝트 `MasterPiece.kicad_pro`와 제작 파일 `production/`. REV2·REV3는 BOM(`bom.xls`) 포함 |
| `firmware` | STM32CubeIDE 프로젝트. `.ioc`에서 핀·클록 설정을 볼 수 있다 |

## 사용법

- **PCB**: KiCad에서 `MasterPiece.kicad_pro`를 연다.
- **펌웨어**: STM32CubeIDE에서 *File → Import → Existing Projects into Workspace*로 `firmware` 폴더를 가져온다.

빌드 결과물, 워크스페이스, KiCad 백업·캐시, STEP 파일은 올리지 않았다. KiCad에서 다시 내보낼 수 있다.

변경 내역은 [CHANGELOG.md](CHANGELOG.md).
