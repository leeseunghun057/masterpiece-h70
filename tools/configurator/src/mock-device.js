// config-protocol.md v1대로 동작하는 가짜 HID 장치.
// WebHID HIDDevice와 같은 모양(open, sendFeatureReport, receiveFeatureReport, oninputreport 없음)을 흉내 낸다.
import {
  CMD, STATUS, REPORT_ID, REPORT_LEN, KEY_COUNT, LAYERS, KEYMAP_CHUNK,
  DFU_MAGIC, TIMING_LIMITS, DEFAULT_TIMING, encodeInfo, le16, u16,
} from './protocol.js';
import { encodeSwitches } from './keytest.js';

const clone = (o) => JSON.parse(JSON.stringify(o));

export class MockDevice extends EventTarget {
  /**
   * @param {object} opts
   * @param {number[][]} opts.defaultKeymap  펌웨어 기본 키맵 [2][71]
   * @param {boolean} [opts.prefixReportId]  응답 앞에 Report ID를 붙여 33바이트로 줄지 (플랫폼 차이 흉내)
   * @param {number} [opts.saveMs]           SAVE 때 BUSY 유지 시간
   * @param {'full'|'stage1'|'stage2'} [opts.firmware] stage1: ECHO/GET_INFO만, stage2: GET_SWITCHES 없음(15:47 빌드 전 실물 펌웨어)
   * @param {'h70'|'h22'} [opts.board] h22: PID 0x0022, 22키, RGB 명령 없음(status 1), DFU 0x40·0x41 모두 연결 끊김
   */
  constructor({ defaultKeymap, prefixReportId = false, saveMs = 1200, firmware = 'full', board = 'h70', now = () => Date.now() }) {
    super();
    const h22 = board === 'h22';
    this.board = h22 ? 'H22' : 'H70R3';
    this.keyCount = h22 ? 22 : KEY_COUNT;
    this.hasRgb = !h22;
    this.singleMcu = h22;
    this.productName = h22 ? 'H22 (가짜 장치)' : 'H70 REV3 (가짜 장치)';
    this.vendorId = 0x0507;
    this.productId = h22 ? 0x0022 : 0x0507;
    this.opened = false;
    this.isMock = true;
    this.prefixReportId = prefixReportId;
    this.saveMs = saveMs;
    this.firmware = firmware;
    this.now = now;
    this.defaults = {
      keymap: clone(defaultKeymap),
      rgb: { color: 255, bright: 255, max_bright: 255 },
      timing: { ...DEFAULT_TIMING },
    };
    this.flash = null; // 저장값이 없으면 기본값으로 부팅
    this.ram = clone(this.defaults);
    this.dirty = false;
    this.busyUntil = 0;
    this.pending = null;
    this.usbSpeed = h22 ? 'FS' : 'HS';
    this.fsForced = false;
    this.pressed = new Set(); // 흉내 낸 물리 스위치 (fw_index)
    this.latched = new Set(); // 마지막 GET_SWITCHES 뒤로 눌린 적 있는 스위치
    this.layerState = 0;
    this.collections = [{ usagePage: 0xff60, usage: 0x61, featureReports: [{ reportId: REPORT_ID }] }];
  }

  /** 가짜 장치에서 스위치 누름을 흉내 낸다 (키 입력 시험용) */
  simulateSwitch(index, down) {
    if (down) { this.pressed.add(index); this.latched.add(index); } else this.pressed.delete(index);
    // Fn(KC_FN1=5000)이나 Fn 홀드탭(50000+)을 누르고 있으면 레이어 1
    this.layerState = [...this.pressed].some((i) => { const v = this.ram.keymap[0][i]; return v === 5000 || (v >= 50000 && v < 50256); }) ? 1 : 0;
  }

  async open() { this.opened = true; }
  async close() { this.opened = false; }

  async sendFeatureReport(reportId, data) {
    this.#assertOpen();
    if (reportId !== REPORT_ID) throw new DOMException('잘못된 Report ID', 'NotAllowedError');
    const req = new Uint8Array(data.buffer ? data.buffer.slice(data.byteOffset, data.byteOffset + data.byteLength) : data);
    this.pending = this.#handle(req);
  }

  async receiveFeatureReport(reportId) {
    this.#assertOpen();
    if (reportId !== REPORT_ID) throw new DOMException('잘못된 Report ID', 'NotAllowedError');
    let resp = this.pending ?? this.#reply(0xff, STATUS.UNKNOWN_CMD);
    if (this.prefixReportId) {
      const p = new Uint8Array(REPORT_LEN + 1);
      p[0] = REPORT_ID;
      p.set(resp, 1);
      resp = p;
    }
    return new DataView(resp.buffer);
  }

  #assertOpen() {
    if (!this.opened) throw new DOMException('장치가 열려 있지 않습니다', 'InvalidStateError');
  }

  #reply(cmd, status, data = []) {
    const r = new Uint8Array(REPORT_LEN);
    r[0] = cmd;
    r[1] = status;
    r.set(data.slice(0, REPORT_LEN - 2), 2);
    return r;
  }

  #touch() { this.dirty = true; }

  #handle(req) {
    const cmd = req[0];
    const a = req.subarray(1);
    const R = (status, data) => this.#reply(cmd, status, data);

    if (this.now() < this.busyUntil) return R(STATUS.BUSY);
    if (this.firmware === 'stage1' && cmd !== CMD.ECHO && cmd !== CMD.GET_INFO) return R(STATUS.UNKNOWN_CMD);
    if (this.firmware === 'stage2' && cmd === CMD.GET_SWITCHES) return R(STATUS.UNKNOWN_CMD);
    if (!this.hasRgb && (cmd === CMD.GET_RGB || cmd === CMD.SET_RGB)) return R(STATUS.UNKNOWN_CMD);

    switch (cmd) {
      case CMD.ECHO: {
        // 요청 [1..31]을 그대로 돌려준다: resp = [0x00, req1, req2, ...]
        const r = new Uint8Array(REPORT_LEN);
        r[0] = cmd;
        r.set(a.subarray(0, REPORT_LEN - 1), 1);
        return r;
      }
      case CMD.GET_INFO:
        return R(STATUS.OK, encodeInfo({
          proto: 1, fw: '1.0.0', board: this.board, keyCount: this.keyCount, layers: LAYERS,
          usbSpeed: this.usbSpeed, fsForced: this.fsForced,
          cfgSource: this.flash ? 'flash' : 'default', dirty: this.dirty,
        }));
      case CMD.GET_KEYMAP: {
        const [layer, start, count] = a;
        if (!this.#rangeOk(layer, start, count)) return R(STATUS.BAD_ARG);
        const out = [];
        for (let i = 0; i < count; i++) out.push(...le16(this.ram.keymap[layer][start + i]));
        return R(STATUS.OK, out);
      }
      case CMD.SET_KEYMAP: {
        const [layer, start, count] = a;
        if (!this.#rangeOk(layer, start, count)) return R(STATUS.BAD_ARG);
        for (let i = 0; i < count; i++) this.ram.keymap[layer][start + i] = u16(a[3 + i * 2], a[4 + i * 2]);
        this.#touch();
        return R(STATUS.OK);
      }
      case CMD.GET_RGB: {
        const { color, bright, max_bright } = this.ram.rgb;
        return R(STATUS.OK, [color, bright, max_bright]);
      }
      case CMD.SET_RGB:
        this.ram.rgb = { color: a[0], bright: a[1], max_bright: a[2] };
        this.#touch();
        return R(STATUS.OK);
      case CMD.GET_TIMING:
        return R(STATUS.OK, [...le16(this.ram.timing.hold_ms), ...le16(this.ram.timing.debounce_ms)]);
      case CMD.SET_TIMING: {
        const hold = u16(a[0], a[1]);
        const deb = u16(a[2], a[3]);
        const [h0, h1] = TIMING_LIMITS.hold;
        const [d0, d1] = TIMING_LIMITS.debounce;
        if (hold < h0 || hold > h1 || deb < d0 || deb > d1) return R(STATUS.BAD_ARG);
        this.ram.timing = { hold_ms: hold, debounce_ms: deb };
        this.#touch();
        return R(STATUS.OK);
      }
      case CMD.SAVE:
        this.flash = clone(this.ram);
        this.dirty = false;
        this.busyUntil = this.now() + this.saveMs;
        return R(STATUS.BUSY);
      case CMD.LOAD_DEFAULTS:
        this.ram = clone(this.defaults);
        this.#touch();
        return R(STATUS.OK);
      case CMD.RELOAD:
        this.ram = clone(this.flash ?? this.defaults);
        this.dirty = false;
        return R(STATUS.OK);
      case CMD.GET_SWITCHES:
      {
        const r = R(STATUS.OK, encodeSwitches(this.pressed, new Set([...this.pressed, ...this.latched]), this.layerState));
        this.latched.clear();
        return r;
      }
      case CMD.DFU_H723:
      case CMD.DFU_F072: {
        const magic = (a[0] | (a[1] << 8) | (a[2] << 16) | (a[3] << 24)) >>> 0;
        if (magic !== DFU_MAGIC) return R(STATUS.BAD_ARG);
        if (cmd === CMD.DFU_H723 || this.singleMcu) {
          // 응답 뒤 USB가 끊긴다
          setTimeout(() => {
            this.opened = false;
            this.dispatchEvent(new Event('disconnect'));
          }, 50);
        }
        return R(STATUS.OK);
      }
      default:
        return R(STATUS.UNKNOWN_CMD);
    }
  }

  #rangeOk(layer, start, count) {
    return layer < LAYERS && count >= 1 && count <= KEYMAP_CHUNK && start + count <= this.keyCount;
  }
}
