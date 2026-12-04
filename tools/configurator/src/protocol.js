// H70 REV3 설정 프로토콜 v1 (config-protocol.md 기준)
// 요청: sendFeatureReport(3, req[32])  req[0]=cmd
// 응답: receiveFeatureReport(3) → [cmd, status, data...]

export const REPORT_ID = 3;
export const REPORT_LEN = 32;
export const FILTER = { vendorId: 0x0507, productId: 0x0507, usagePage: 0xff60, usage: 0x61 };

export const CMD = {
  ECHO: 0x00,
  GET_INFO: 0x01,
  GET_KEYMAP: 0x02,
  SET_KEYMAP: 0x03,
  GET_RGB: 0x10,
  SET_RGB: 0x11,
  GET_TIMING: 0x20,
  SET_TIMING: 0x21,
  SAVE: 0x30,
  LOAD_DEFAULTS: 0x31,
  RELOAD: 0x32,
  DFU_H723: 0x40,
  DFU_F072: 0x41,
  // 물리 스위치 상태 (2026-12-03 펌웨어 15:47 빌드부터). 응답 [0..8] 지금 눌림, [9..17] 지난 읽기 뒤 눌린 적 있음, [18] 레이어
  GET_SWITCHES: 0x50,
};

export const STATUS = { OK: 0, UNKNOWN_CMD: 1, BAD_ARG: 2, BUSY: 3, FLASH_ERR: 4 };
export const STATUS_TEXT = {
  0: '정상',
  1: '펌웨어가 모르는 명령',
  2: '인자 오류',
  3: '처리 중',
  4: 'Flash 오류',
};

export const DFU_MAGIC = 0x44465521;
export const KEY_COUNT = 71; // H70 기본값. 실제 값은 GET_INFO key_count (H22는 22)
export const LAYERS = 2;
export const KEYMAP_CHUNK = 13;
export const TIMING_LIMITS = { hold: [50, 1000], debounce: [1, 50] };
export const DEFAULT_TIMING = { hold_ms: 250, debounce_ms: 20 };

export function buildRequest(cmd, args = []) {
  if (args.length > REPORT_LEN - 1) throw new Error(`인자가 ${REPORT_LEN - 1}바이트를 넘습니다`);
  const req = new Uint8Array(REPORT_LEN);
  req[0] = cmd;
  req.set(args, 1);
  return req;
}

/**
 * receiveFeatureReport 결과를 [cmd, status, data...] 32바이트로 맞춘다.
 * 플랫폼에 따라 Report ID(3)가 앞에 붙어 33바이트로 올 수 있다.
 * 반환: { bytes, hadReportId }
 */
export function normalizeResponse(raw, expectedCmd) {
  const u8 = raw instanceof Uint8Array ? raw : new Uint8Array(raw.buffer, raw.byteOffset, raw.byteLength);
  if (u8.length > REPORT_LEN && u8[0] === REPORT_ID) {
    return { bytes: u8.slice(1, 1 + REPORT_LEN), hadReportId: true };
  }
  // 32바이트인데 앞이 Report ID이고 그 다음이 cmd인 경우 (마지막 1바이트가 잘림)
  if (u8.length === REPORT_LEN && u8[0] === REPORT_ID && expectedCmd !== REPORT_ID && u8[1] === expectedCmd) {
    const out = new Uint8Array(REPORT_LEN);
    out.set(u8.slice(1));
    return { bytes: out, hadReportId: true };
  }
  const out = new Uint8Array(REPORT_LEN);
  out.set(u8.slice(0, REPORT_LEN));
  return { bytes: out, hadReportId: false };
}

export function parseResponse(bytes) {
  return { cmd: bytes[0], status: bytes[1], data: bytes.slice(2) };
}

export const u16 = (lo, hi) => lo | (hi << 8);
export const le16 = (v) => [v & 0xff, (v >> 8) & 0xff];
export const le32 = (v) => [v & 0xff, (v >>> 8) & 0xff, (v >>> 16) & 0xff, (v >>> 24) & 0xff];

export function parseInfo(d) {
  let board = '';
  for (let i = 4; i < 10 && d[i]; i++) board += String.fromCharCode(d[i]);
  return {
    proto: d[0],
    fw: `${d[1]}.${d[2]}.${d[3]}`,
    board,
    keyCount: d[10],
    layers: d[11],
    usbSpeed: d[12] === 0 ? 'HS' : 'FS',
    fsForced: d[13] === 1,
    cfgSource: d[14] === 1 ? 'flash' : 'default',
    dirty: d[15] === 1,
  };
}

export function encodeInfo(i) {
  const board = [...(i.board ?? 'H70R3').slice(0, 6)].map((c) => c.charCodeAt(0));
  const b = new Array(6).fill(0);
  board.forEach((c, k) => (b[k] = c));
  const [maj, min, pat] = i.fw.split('.').map(Number);
  return [i.proto, maj, min, pat, ...b, i.keyCount, i.layers, i.usbSpeed === 'HS' ? 0 : 1, i.fsForced ? 1 : 0, i.cfgSource === 'flash' ? 1 : 0, i.dirty ? 1 : 0];
}

export function parseKeycodes(d, count) {
  const out = [];
  for (let i = 0; i < count; i++) out.push(u16(d[i * 2], d[i * 2 + 1]));
  return out;
}

export const hexdump = (u8) => Array.from(u8, (b) => b.toString(16).padStart(2, '0')).join(' ');
