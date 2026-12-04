// 키 입력 시험: 브라우저 키 이벤트(KeyboardEvent.code) → HID usage → 키맵에서 어느 스위치인지 찾기.
// 펌웨어가 GET_SWITCHES(0x50)를 지원하면 물리 스위치 상태를 직접 읽는다.
import { HOLDTAP_SAME, HOLDTAP_FN } from './keycodes.js';

const usage = {};
// 글자 A~Z = 0x04~0x1D
for (let i = 0; i < 26; i++) usage[`Key${String.fromCharCode(65 + i)}`] = 4 + i;
// 숫자 1~9 = 0x1E~0x26, 0 = 0x27
for (let i = 1; i <= 9; i++) usage[`Digit${i}`] = 0x1d + i;
usage.Digit0 = 0x27;
// F1~F12 = 0x3A~0x45, F13~F24 = 0x68~0x73
for (let i = 1; i <= 12; i++) usage[`F${i}`] = 0x39 + i;
for (let i = 13; i <= 24; i++) usage[`F${i}`] = 0x68 + (i - 13);
// 숫자패드 1~9 = 0x59~0x61, 0 = 0x62
for (let i = 1; i <= 9; i++) usage[`Numpad${i}`] = 0x58 + i;

Object.assign(usage, {
  Enter: 0x28, Escape: 0x29, Backspace: 0x2a, Tab: 0x2b, Space: 0x2c,
  Minus: 0x2d, Equal: 0x2e, BracketLeft: 0x2f, BracketRight: 0x30, Backslash: 0x31,
  Semicolon: 0x33, Quote: 0x34, Backquote: 0x35, Comma: 0x36, Period: 0x37, Slash: 0x38,
  CapsLock: 0x39, PrintScreen: 0x46, ScrollLock: 0x47, Pause: 0x48,
  Insert: 0x49, Home: 0x4a, PageUp: 0x4b, Delete: 0x4c, End: 0x4d, PageDown: 0x4e,
  ArrowRight: 0x4f, ArrowLeft: 0x50, ArrowDown: 0x51, ArrowUp: 0x52,
  NumLock: 0x53, NumpadDivide: 0x54, NumpadMultiply: 0x55, NumpadSubtract: 0x56, NumpadAdd: 0x57,
  NumpadEnter: 0x58, Numpad0: 0x62, NumpadDecimal: 0x63, IntlBackslash: 0x64, ContextMenu: 0x65,
  NumpadEqual: 0x67, Lang1: 0x90, Lang2: 0x91,
  ControlLeft: 0xe0, ShiftLeft: 0xe1, AltLeft: 0xe2, MetaLeft: 0xe3,
  ControlRight: 0xe4, ShiftRight: 0xe5, AltRight: 0xe6, MetaRight: 0xe7,
  // 미디어(Consumer) = 10000 + usage, h70-keycodes.json과 같은 값
  AudioVolumeMute: 10226, AudioVolumeUp: 10233, AudioVolumeDown: 10234,
  MediaTrackNext: 10181, MediaTrackPrevious: 10182, MediaStop: 10183, MediaPlayPause: 10205,
  MediaSelect: 10387, Eject: 10184, LaunchMail: 10394, LaunchApp2: 10402, LaunchApp1: 10404,
  BrowserSearch: 10545, BrowserHome: 10547, BrowserBack: 10548, BrowserForward: 10549,
  BrowserStop: 10550, BrowserRefresh: 10551, BrowserFavorites: 10554,
});

/** KeyboardEvent.code → 키코드 값(HID usage 또는 10000+미디어). 모르면 undefined */
export const CODE_TO_KC = Object.freeze(usage);

/** 키맵 값에서 PC로 나가는 키코드(홀드탭은 짧게 누른 키) */
export function emittedKc(v) {
  if (v >= HOLDTAP_FN && v < HOLDTAP_FN + 256) return v - HOLDTAP_FN;
  if (v >= HOLDTAP_SAME && v < HOLDTAP_SAME + 256) return v - HOLDTAP_SAME;
  return v;
}

/**
 * PC가 받은 키코드를 낸 스위치를 찾는다. 레이어 0에서 찾고, 없으면 레이어 1에서 찾는다.
 * @param {number[][]} keymap [2][71]
 * @param {number} kc
 * @param {Set<number>} [visible] 지금 배열에 있는 fw_index (없으면 모두)
 * @returns {{layer:number, indexes:number[]}}
 */
export function matchKc(keymap, kc, visible) {
  if (!keymap || !kc) return { layer: -1, indexes: [] };
  for (const layer of [0, 1]) {
    const indexes = [];
    keymap[layer].forEach((v, i) => {
      if (v && emittedKc(v) === kc && (!visible || visible.has(i))) indexes.push(i);
    });
    if (indexes.length) return { layer, indexes };
  }
  return { layer: -1, indexes: [] };
}

/**
 * GET_SWITCHES 응답 데이터 (제안):
 *   [0..8]   지금 눌린 스위치 비트맵 (비트 i = fw_index i, 디바운스 뒤 값)
 *   [9..17]  마지막 GET_SWITCHES 뒤로 한 번이라도 눌린 스위치 (읽으면 지움). 폴링 사이의 짧은 누름도 잡는다
 *   [18]     지금 레이어 (0/1)
 */
export function parseSwitches(d, count = 71) {
  const bits = (off) => {
    const out = [];
    for (let i = 0; i < count; i++) if (d[off + (i >> 3)] & (1 << (i & 7))) out.push(i);
    return out;
  };
  return { down: bits(0), pressed: bits(9), layer: d[18] };
}

export function encodeSwitches(downSet, pressedSet = downSet, layer = 0) {
  const out = new Array(19).fill(0);
  for (const i of downSet) out[i >> 3] |= 1 << (i & 7);
  for (const i of pressedSet) out[9 + (i >> 3)] |= 1 << (i & 7);
  out[18] = layer;
  return out;
}
