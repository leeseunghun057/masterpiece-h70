# Changelog

## 2026-12-04
- REV3 펌웨어를 최신 소스로 교체: 설정 프로토콜(WebHID), `GET_SWITCHES`, DFU 복귀 수정 포함. `docs/`(프로토콜·키코드·배열·성능 기록)와 `tools/h70cfg.ps1` 추가.
- `rev3/firmware-bin/`에 빌드된 `.bin` 추가(H723, F072). `.elf`는 제외.
- `tools/configurator/` 추가: 키 매핑·RGB·타이밍 설정 웹앱(H70 REV3, H22 지원). 시험 34개 통과.
- 로컬 절대경로 제거(`.cproject` 링커 경로는 `${ProjDirPath}`로, REV3 PCB의 3D 모델 경로는 `${KIPRJMOD}/3dmodels/`로, 문서의 경로·장치 시리얼). 중복 `.launch` 파일 삭제, `*.launch`는 `.gitignore`에 추가.
- 라이선스 추가: MIT(소프트웨어), CERN-OHL-P-2.0(하드웨어).

## 2026-12-02
- 저장소 생성. PCB REV1~3과 펌웨어(`H70`, `H70_REV3`)를 리비전별로 짝지어 업로드.
- CubeIDE 프로젝트 이름을 `H70`, `H70_REV3`으로 통일(`.project`, `.ioc`, `.launch`).
- 빌드 결과물, `.metadata`, KiCad 백업·캐시, STEP 파일은 제외.
