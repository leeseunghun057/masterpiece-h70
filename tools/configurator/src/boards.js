// 보드별 차이: 장치 식별(PID, GET_INFO board), 배열·기본 키맵 파일, RGB 유무, DFU 버튼 구성.
// 설정 프로토콜과 키코드 인코딩은 모든 보드가 같다 (config-protocol.md v1, H22는 config-protocol-h22.md).
import { FILTER } from './protocol.js';

export const BOARDS = {
  h70: {
    id: 'h70',
    name: 'H70 REV3',
    short: 'H70',
    sub: 'REV3 설정',
    infoBoard: 'H70R3',
    productId: 0x0507,
    keyCount: 71,
    layout: 'data/h70-rev3-layout.json',
    defaults: 'data/default-keymap.json',
    rgb: true,
    // 0x40=H723, 0x41=F072(RGB 컨트롤러)
    dfu: 'dual',
    variants: true,       // 스페이스 7u/6.25u, Caps 1.75u/1.25u
    widthsKnown: false,   // PCB 자료에 키캡 폭이 없어 추정·편집한다
    exportFormat: 'h70-rev3-config',
    hideKeycodes: [],
    legend: {},
    desc: {},
  },
  h22: {
    id: 'h22',
    name: 'H22',
    short: 'H22',
    sub: '넘버패드 설정',
    infoBoard: 'H22',
    productId: 0x0022,
    keyCount: 22,
    layout: 'data/h22-layout.json',
    defaults: 'data/h22-default-keymap.json',
    rgb: false,           // LED 없음: GET_RGB/SET_RGB는 status 1
    dfu: 'single',        // 0x40·0x41 모두 F072를 DFU로 보낸다
    variants: false,
    widthsKnown: true,    // h22-layout.json에 w_u·h_u가 있다
    exportFormat: 'h22-config',
    // RGB 키(5100번대)는 펌웨어가 무시하고, KC_F072_DFU는 KC_BOOT과 같다
    hideKeycodes: ['KC_BRIU', 'KC_BRID', 'KC_RTOG', 'KC_HUEU', 'KC_HUED', 'KC_F072_DFU'],
    legend: { KC_BOOT: 'DFU', KC_NRST: '리셋', KC_F072_DFU: 'DFU' },
    desc: { KC_BOOT: 'F072를 DFU로 보냄', KC_NRST: 'F072 리셋', KC_F072_DFU: 'F072를 DFU로 보냄 (KC_BOOT과 같음)' },
  },
};

export const DEFAULT_BOARD = 'h70';

/** requestDevice 필터: 보드마다 PID 하나, 설정 채널 컬렉션(0xFF60/0x61)만 */
export const FILTERS = Object.values(BOARDS).map((b) => ({ ...FILTER, productId: b.productId }));

export function boardByPid(pid) {
  return Object.values(BOARDS).find((b) => b.productId === pid) ?? null;
}

export function boardByInfo(name) {
  return Object.values(BOARDS).find((b) => b.infoBoard === name) ?? null;
}

/**
 * 보드 고르기: GET_INFO의 board 문자열이 먼저, 없거나 모르면 PID, 그래도 없으면 키 개수, 마지막은 H70.
 * @param {{board?:string, keyCount?:number}|null} info
 * @param {number} [pid]
 */
export function pickBoard(info, pid) {
  return boardByInfo(info?.board)
    ?? boardByPid(pid)
    ?? Object.values(BOARDS).find((b) => b.keyCount === info?.keyCount)
    ?? BOARDS[DEFAULT_BOARD];
}

/** 이 HIDDevice가 지원 보드의 설정 채널인가 */
export function isConfigDevice(d) {
  return d.vendorId === FILTER.vendorId && !!boardByPid(d.productId) && d.collections.some((c) => c.usagePage === FILTER.usagePage);
}
