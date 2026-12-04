// 키코드 이름·표기·분류. 값은 h70-keycodes.json(펌웨어 main.h)에서 온다.
export const HOLDTAP_SAME = 30000; // 짧게=kc, 길게=같은 자리 레이어1 키
export const HOLDTAP_FN = 50000;   // 짧게=kc, 누르는 동안 레이어1
export const MEDIA = 10000;

// 키캡에 찍을 짧은 표기
const LEGEND = {
  KC_ENT: 'Enter', KC_ESC: 'Esc', KC_BSPC: 'Back', KC_TAB: 'Tab', KC_SPC: 'Space',
  KC_MINS: '-', KC_EQL: '=', KC_LBRC: '[', KC_RBRC: ']', KC_BSLS: '\\', KC_SCLN: ';',
  KC_QUOT: "'", KC_GRAVE: '`', KC_COMM: ',', KC_DOT: '.', KC_SLSH: '/', KC_CAPS: 'Caps',
  KC_LANG1: '한/영', KC_LANG2: '한자', KC_NUHS: '#~', KC_NUBS: '\\|', KC_APP: 'Menu',
  KC_INS: 'Ins', KC_HOME: 'Home', KC_PGUP: 'PgUp', KC_DEL: 'Del', KC_END: 'End', KC_PGDN: 'PgDn',
  KC_RGHT: '→', KC_LEFT: '←', KC_DOWN: '↓', KC_UP: '↑', KC_PSCR: 'PrtSc', KC_SCRL: 'ScrLk', KC_PAUS: 'Pause',
  KC_NUM: 'Num', KC_PSLS: 'P/', KC_PAST: 'P*', KC_PMNS: 'P-', KC_PPLS: 'P+', KC_PENT: 'PEnt', KC_PDOT: 'P.', KC_PEQL: 'P=',
  KC_LCTL: 'LCtrl', KC_LSFT: 'LShift', KC_LALT: 'LAlt', KC_LGUI: 'LWin', KC_RCTL: 'RCtrl', KC_RSFT: 'RShift', KC_RALT: 'RAlt', KC_RGUI: 'RWin',
  KC_FN1: 'Fn', KC_TD0: 'TD0', KC_TD1: 'TD1',
  KC_BRIU: '밝게', KC_BRID: '어둡게', KC_RTOG: 'LED 켬/끔', KC_HUEU: '색 +', KC_HUED: '색 −',
  KC_BOOT: 'H723 DFU', KC_NRST: '리셋', KC_F072_DFU: 'F072 DFU',
  KC_MUTE: '음소거', KC_VOLU: '볼륨+', KC_VOLD: '볼륨−', KC_MNXT: '다음곡', KC_MPRV: '이전곡', KC_MSTP: '정지', KC_MPLY: '재생',
  KC_MFFD: '빨리감기', KC_MRWD: '되감기', KC_MSEL: '미디어', KC_EJCT: '꺼내기', KC_MPLA: 'Play', KC_MPAU: 'Pause', KC_MREC: '녹음',
  KC_MRDM: '무작위', KC_MRPT: '반복', KC_MAIL: '메일', KC_CALC: '계산기', KC_MYCM: '내 PC', KC_CPNL: '제어판',
  KC_WSCH: '웹 검색', KC_WHOM: '웹 홈', KC_WBAK: '뒤로', KC_WFWD: '앞으로', KC_WSTP: '중지', KC_WREF: '새로고침', KC_WFAV: '즐겨찾기',
  KC_EXEC: 'Exec', KC_HELP: 'Help', KC_STOP: 'Stop', KC_AGIN: 'Again', KC_UNDO: 'Undo', KC_CUT: 'Cut', KC_COPY: 'Copy', KC_PSTE: 'Paste', KC_FIND: 'Find',
};

// 사용자에게 보여 줄 설명 (특수 기능)
const DESC = {
  KC_FN1: '누르는 동안 레이어 1',
  KC_TD0: '탭댄스 0', KC_TD1: '탭댄스 1',
  KC_BRIU: 'RGB 밝기 +16', KC_BRID: 'RGB 밝기 −16', KC_RTOG: 'RGB 끄기/켜기',
  KC_HUEU: 'RGB 색상 +8', KC_HUED: 'RGB 색상 −8',
  KC_BOOT: 'H723을 DFU로 보냄', KC_NRST: 'H723 리셋', KC_F072_DFU: 'F072(RGB 컨트롤러)를 DFU로 보냄',
};

export class Keycodes {
  constructor(json) {
    this.list = json.keycodes.map((k) => ({ name: k.name, value: k.value }));
    this.byValue = new Map(this.list.map((k) => [k.value, k]));
    this.byName = new Map(this.list.map((k) => [k.name, k]));
    this.setBoard(null);
  }

  /**
   * 보드별 차이(boards.js): 고르기 창에서 숨길 키, 표기·설명 바꾸기.
   * @param {{hideKeycodes?:string[], legend?:object, desc?:object}|null} board
   */
  setBoard(board) {
    this.hidden = new Set(board?.hideKeycodes ?? []);
    this.legendOver = board?.legend ?? {};
    this.descOver = board?.desc ?? {};
  }

  legendOf(name) {
    if (this.legendOver[name]) return this.legendOver[name];
    if (LEGEND[name]) return LEGEND[name];
    return name.replace(/^KC_/, '').replace(/^P(\d)$/, 'P$1');
  }

  descOf(name) { return this.descOver[name] ?? DESC[name] ?? ''; }

  /** 홀드탭 기본 키로 고를 수 있는 키(1~255) */
  get basicKeys() { return this.list.filter((k) => k.value >= 1 && k.value <= 255); }

  /** 값 → { kind, main, sub, title } */
  describe(v) {
    if (!v) return { kind: 'none', main: '', sub: '', title: '없음 (0)' };
    if (v >= HOLDTAP_FN && v < HOLDTAP_FN + 256) {
      const b = this.byValue.get(v - HOLDTAP_FN);
      const l = b ? this.legendOf(b.name) : `#${v - HOLDTAP_FN}`;
      return { kind: 'holdtap', main: l, sub: '길게 Fn', title: `홀드탭: 짧게 ${l}, 누르는 동안 레이어 1` };
    }
    if (v >= HOLDTAP_SAME && v < HOLDTAP_SAME + 256) {
      const b = this.byValue.get(v - HOLDTAP_SAME);
      const l = b ? this.legendOf(b.name) : `#${v - HOLDTAP_SAME}`;
      return { kind: 'holdtap', main: l, sub: '길게 L1', title: `홀드탭: 짧게 ${l}, 길게(홀드탭 시간이 지나면 바로) 레이어 1의 같은 자리 키` };
    }
    const k = this.byValue.get(v);
    if (!k) return { kind: 'raw', main: `${v}`, sub: '?', title: `알 수 없는 값 ${v}` };
    const kind = this.categoryOf(k);
    const off = this.hidden.has(k.name) && kind === 'rgb' ? ' · 이 보드에는 LED가 없어 동작하지 않음' : '';
    return { kind, main: this.legendOf(k.name), sub: '', title: `${k.name} (${v})${this.descOf(k.name) ? ' · ' + this.descOf(k.name) : ''}${off}` };
  }

  categoryOf(k) {
    const v = k.value;
    if (v >= MEDIA && v < HOLDTAP_SAME) return 'media';
    if (v >= 0xe0 && v <= 0xe7) return 'mod';
    if (v >= 5100 && v < 5200) return 'rgb';
    if (v >= 5200 && v < 5300) return 'system';
    if (v >= 5000 && v < 5100) return 'layer';
    return 'basic';
  }

  /** 고르기 창 분류 */
  groups() {
    const by = (pred) => this.list.filter((k) => !this.hidden.has(k.name) && pred(k));
    const basic = by((k) => this.categoryOf(k) === 'basic');
    const isLetter = (k) => /^KC_[A-Z]$/.test(k.name);
    const isDigit = (k) => /^KC_\d$/.test(k.name);
    const isF = (k) => /^KC_F\d+$/.test(k.name);
    const isPad = (k) => /^KC_P(\d|SLS|AST|MNS|PLS|ENT|DOT|EQL)$/.test(k.name) || k.name === 'KC_NUM';
    const isNav = (k) => ['KC_INS', 'KC_HOME', 'KC_PGUP', 'KC_DEL', 'KC_END', 'KC_PGDN', 'KC_RGHT', 'KC_LEFT', 'KC_DOWN', 'KC_UP', 'KC_PSCR', 'KC_SCRL', 'KC_PAUS'].includes(k.name);
    return [
      { id: 'basic', label: '일반', sections: [
        { label: '글자', keys: basic.filter(isLetter) },
        { label: '숫자', keys: basic.filter(isDigit) },
        { label: '기호·편집', keys: basic.filter((k) => !isLetter(k) && !isDigit(k) && !isF(k) && !isPad(k) && !isNav(k)) },
        { label: '이동', keys: basic.filter(isNav) },
        { label: '기능키', keys: basic.filter(isF) },
        { label: '숫자패드', keys: basic.filter(isPad) },
      ] },
      { id: 'mod', label: '수식', sections: [{ label: '수식키', keys: by((k) => this.categoryOf(k) === 'mod') }] },
      { id: 'media', label: '미디어', sections: [{ label: '미디어·앱', keys: by((k) => this.categoryOf(k) === 'media') }] },
      { id: 'layer', label: 'Fn·레이어', sections: [{ label: '레이어', keys: by((k) => this.categoryOf(k) === 'layer') }] },
      (() => {
        const rgb = by((k) => this.categoryOf(k) === 'rgb');
        const sys = { label: '시스템', keys: by((k) => this.categoryOf(k) === 'system') };
        return rgb.length
          ? { id: 'rgb', label: 'RGB·시스템', sections: [{ label: 'RGB', keys: rgb }, sys] }
          : { id: 'rgb', label: '시스템', sections: [sys] };
      })(),
      { id: 'holdtap', label: '홀드탭', sections: [] },
    ];
  }
}
