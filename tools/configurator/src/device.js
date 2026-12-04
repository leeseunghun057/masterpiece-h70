// 실제 HIDDevice 또는 MockDevice 위에서 명령을 주고받는 층.
import { parseSwitches } from './keytest.js';
import {
  CMD, STATUS, STATUS_TEXT, REPORT_ID, KEY_COUNT, KEYMAP_CHUNK, DFU_MAGIC,
  buildRequest, normalizeResponse, parseResponse, parseInfo, parseKeycodes, le16, le32, u16, hexdump,
} from './protocol.js';

export class ProtocolError extends Error {
  constructor(cmd, status) {
    super(`명령 0x${cmd.toString(16).padStart(2, '0')}: ${STATUS_TEXT[status] ?? `status ${status}`}`);
    this.cmd = cmd;
    this.status = status;
  }
}

const sleep = (ms) => new Promise((r) => setTimeout(r, ms));

export class H70 {
  /**
   * @param {HIDDevice|import('./mock-device.js').MockDevice} hid
   * @param {(entry:object)=>void} [log]
   */
  constructor(hid, log = () => {}) {
    this.hid = hid;
    this.log = log;
    this.queue = Promise.resolve();
    this.reportIdPrefixSeen = null; // 실제 장치에서 응답 첫 바이트가 Report ID였는지
    this.rawLength = null;
    this.keyCount = KEY_COUNT; // GET_INFO를 읽으면 그 key_count로 바뀐다
  }

  get isMock() { return !!this.hid.isMock; }

  async open() {
    if (!this.hid.opened) await this.hid.open();
  }

  /** 한 번에 한 요청만: 큐로 직렬화한다 */
  request(cmd, args = [], { allowBusy = false } = {}) {
    const run = async () => {
      const req = buildRequest(cmd, args);
      await this.hid.sendFeatureReport(REPORT_ID, req);
      const dv = await this.hid.receiveFeatureReport(REPORT_ID);
      const raw = new Uint8Array(dv.buffer, dv.byteOffset, dv.byteLength);
      const { bytes, hadReportId } = normalizeResponse(raw, cmd);
      this.reportIdPrefixSeen = hadReportId;
      this.rawLength = raw.length;
      const resp = parseResponse(bytes);
      this.log({ cmd, req: hexdump(req.subarray(0, 8)), raw: hexdump(raw.subarray(0, 12)), rawLength: raw.length, hadReportId, status: resp.status });
      if (resp.cmd !== cmd) throw new Error(`응답 cmd가 다릅니다: 보낸 0x${cmd.toString(16)}, 받은 0x${resp.cmd.toString(16)}`);
      if (cmd === CMD.ECHO) return resp; // ECHO는 status 자리까지 데이터
      if (resp.status === STATUS.BUSY && allowBusy) return resp;
      if (resp.status !== STATUS.OK) throw new ProtocolError(cmd, resp.status);
      return resp;
    };
    const p = this.queue.then(run, run);
    this.queue = p.catch(() => {});
    return p;
  }

  /** ECHO로 왕복 시험. 돌려받은 바이트가 같으면 true */
  async echo(payload = [0xa5, 0x5a, 0x12, 0x34]) {
    const r = await this.request(CMD.ECHO, payload);
    const back = [r.status, ...r.data].slice(0, payload.length); // resp[1..]
    return { ok: payload.every((b, i) => b === back[i]), sent: payload, back };
  }

  async getInfo() {
    const r = await this.request(CMD.GET_INFO);
    return this.#noteInfo(parseInfo(r.data));
  }

  #noteInfo(info) {
    if (info.keyCount > 0) this.keyCount = info.keyCount;
    return info;
  }

  async getKeymap() {
    const map = [[], []];
    for (let layer = 0; layer < 2; layer++) {
      for (let start = 0; start < this.keyCount; start += KEYMAP_CHUNK) {
        const count = Math.min(KEYMAP_CHUNK, this.keyCount - start);
        const r = await this.request(CMD.GET_KEYMAP, [layer, start, count]);
        map[layer].push(...parseKeycodes(r.data, count));
      }
    }
    return map;
  }

  async setKey(layer, index, kc) {
    await this.request(CMD.SET_KEYMAP, [layer, index, 1, ...le16(kc)]);
  }

  async setKeymap(map) {
    for (let layer = 0; layer < 2; layer++) {
      for (let start = 0; start < this.keyCount; start += KEYMAP_CHUNK) {
        const count = Math.min(KEYMAP_CHUNK, this.keyCount - start);
        const body = map[layer].slice(start, start + count).flatMap(le16);
        await this.request(CMD.SET_KEYMAP, [layer, start, count, ...body]);
      }
    }
  }

  async getRgb() {
    const d = (await this.request(CMD.GET_RGB)).data;
    return { color: d[0], bright: d[1], max_bright: d[2] };
  }

  async setRgb({ color, bright, max_bright }) {
    await this.request(CMD.SET_RGB, [color, bright, max_bright]);
  }

  async getTiming() {
    const d = (await this.request(CMD.GET_TIMING)).data;
    return { hold_ms: u16(d[0], d[1]), debounce_ms: u16(d[2], d[3]) };
  }

  async setTiming({ hold_ms, debounce_ms }) {
    await this.request(CMD.SET_TIMING, [...le16(hold_ms), ...le16(debounce_ms)]);
  }

  /**
   * SAVE: Flash를 지우는 1~2초 동안 장치가 응답하지 않거나 BUSY를 준다.
   * BUSY가 풀릴 때까지 GET_INFO를 0.5초 간격으로 다시 시도한다.
   */
  async save({ interval = 500, timeout = 10000 } = {}) {
    await this.request(CMD.SAVE, [], { allowBusy: true }).catch((e) => {
      if (e instanceof ProtocolError) throw e; // 전송 오류(멈춤)는 계속 진행
    });
    const t0 = Date.now();
    while (Date.now() - t0 < timeout) {
      await sleep(interval);
      try {
        const r = await this.request(CMD.GET_INFO, [], { allowBusy: true });
        if (r.status === STATUS.OK) return this.#noteInfo(parseInfo(r.data));
      } catch (e) {
        if (e instanceof ProtocolError && e.status !== STATUS.BUSY) throw e;
      }
    }
    throw new Error('저장이 10초 안에 끝나지 않았습니다');
  }

  /** 물리 스위치 상태 { down: fw_index[], layer }. 펌웨어가 모르면 ProtocolError(status 1) */
  async getSwitches() {
    return parseSwitches((await this.request(CMD.GET_SWITCHES)).data, this.keyCount);
  }

  loadDefaults() { return this.request(CMD.LOAD_DEFAULTS); }
  reload() { return this.request(CMD.RELOAD); }
  dfuH723() { return this.request(CMD.DFU_H723, le32(DFU_MAGIC)); }
  dfuF072() { return this.request(CMD.DFU_F072, le32(DFU_MAGIC)); }
  /** H22처럼 MCU가 하나인 보드: 0x40·0x41 모두 같은 동작이라 0x40을 쓴다 */
  dfu() { return this.dfuH723(); }

  /** 장치에서 설정 전체를 읽는다. 지원하지 않는 명령은 null로 둔다(1단계 펌웨어). */
  async readAll() {
    const info = await this.getInfo();
    const tryGet = async (fn) => {
      try { return await fn(); } catch (e) {
        if (e instanceof ProtocolError && e.status === STATUS.UNKNOWN_CMD) return null;
        throw e;
      }
    };
    const keymap = await tryGet(() => this.getKeymap());
    const rgb = await tryGet(() => this.getRgb());
    const timing = await tryGet(() => this.getTiming());
    return { info, keymap, rgb, timing };
  }
}
