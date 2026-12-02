# MasterPiece H70

H70 키보드의 PCB(KiCad)와 펌웨어(STM32H723ZGT6, STM32CubeIDE)를 리비전별로 짝지어 둔 저장소.

| 리비전 | PCB | 펌웨어 (CubeIDE 프로젝트) |
|---|---|---|
| REV1 | [`rev1-2/pcb-rev1`](rev1-2/pcb-rev1) | [`rev1-2/firmware`](rev1-2/firmware) — `H70` |
| REV2 | [`rev1-2/pcb-rev2`](rev1-2/pcb-rev2) | [`rev1-2/firmware`](rev1-2/firmware) — `H70` |
| REV3 | [`rev3/pcb`](rev3/pcb) | [`rev3/firmware`](rev3/firmware) — `H70_REV3` |

REV1과 REV2는 같은 펌웨어(`H70`)를 쓰고, REV3만 따로 `H70_REV3`을 쓴다.

## 구성
- `pcb-*`: KiCad 프로젝트(`MasterPiece.kicad_pro`)와 `production/`(제작 파일). REV2·REV3에는 BOM(`bom.xls`) 포함.
- `firmware`: STM32CubeIDE 프로젝트. IDE에서 *Import → Existing Projects into Workspace*로 열고, `.ioc`로 핀·클록 설정을 확인한다.

## 올리지 않는 것
빌드 결과물(`Debug/`, `Release/`), IDE 워크스페이스(`.metadata`), KiCad 백업·캐시, STEP 파일(KiCad에서 다시 내보낼 수 있음).
