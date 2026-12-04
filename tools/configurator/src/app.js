import { DEFAULT_TIMING, TIMING_LIMITS, STATUS } from './protocol.js';
import { BOARDS, DEFAULT_BOARD, FILTERS, pickBoard, isConfigDevice } from './boards.js';
import { MockDevice } from './mock-device.js';
import { H70, ProtocolError } from './device.js';
import { Keycodes, HOLDTAP_SAME, HOLDTAP_FN } from './keycodes.js';
import { CODE_TO_KC, matchKc } from './keytest.js';
import { visibleKeys, unusedIndexes, parseKle, parseKleText, matchKle, plateExtent, DEFAULT_WIDTHS } from './layout.js';

const $ = (s) => document.querySelector(s);
const $$ = (s) => [...document.querySelectorAll(s)];
const load = (p) => fetch(p).then((r) => r.json());

// 보드마다 배열·기본 키맵 (boards.js). 키코드 표는 모든 보드가 같다.
const kcJson = await load('data/h70-keycodes.json');
const boardData = Object.fromEntries(await Promise.all(Object.values(BOARDS).map(async (b) => {
  const [layout, defaults] = await Promise.all([load(b.layout), load(b.defaults)]);
  return [b.id, { layout, defaults }];
})));
const KC = new Keycodes(kcJson);

const store = {
  get: (k, d) => { try { return JSON.parse(localStorage.getItem(k)) ?? d; } catch { return d; } },
  set: (k, v) => localStorage.setItem(k, JSON.stringify(v)),
};

const state = {
  board: BOARDS[DEFAULT_BOARD],
  dev: null,
  info: null,
  keymap: null,        // [2][키 개수] 장치 RAM 값
  savedKeymap: null,   // 마지막으로 읽거나 저장한 값 (바뀐 키 표시용)
  rgb: null,
  timing: null,
  layer: 0,
  selected: null,      // fw_index
  view: 'keymap',
  pickerTab: 'basic',
  variant: store.get('h70.variant', { bottom: '7u', caps: '1.75u' }),
  widths: {},
  log: [],
  // 키 입력 시험
  kt: { mode: 'pc', hw: null, seen: new Set(), down: new Set(), byCode: new Map(), layer: 0, last: '' },
};

/* ---------------- 보드 ---------------- */
const widthsKey = () => `${state.board.id}.widths`;
const layoutKeys = () => boardData[state.board.id].layout.keys;
const shownKeys = () => visibleKeys(layoutKeys(), state.variant, state.widths);

function setBoard(board) {
  const changed = state.board !== board;
  state.board = board;
  KC.setBoard(board);
  state.widths = board.widthsKnown ? {} : store.get(widthsKey(), {});
  if (changed) {
    state.selected = null;
    if (state.view === 'rgb' && !board.rgb) state.view = 'keymap';
    addLog(`보드: ${board.name}`);
  }
}

/* ---------------- 공통 ---------------- */
let toastTimer;
function toast(msg, err = false) {
  const t = $('#toast');
  t.textContent = msg;
  t.classList.toggle('err', err);
  t.classList.add('show');
  clearTimeout(toastTimer);
  toastTimer = setTimeout(() => t.classList.remove('show'), err ? 5000 : 2200);
}

function errText(e) {
  if (e instanceof ProtocolError) return e.message;
  if (e?.name === 'NotAllowedError') return `브라우저가 접근을 막았습니다 (${e.message})`;
  return e?.message ?? String(e);
}

async function guard(fn, okMsg) {
  try {
    const r = await fn();
    if (okMsg) toast(okMsg);
    return r ?? true; // 실패만 undefined

  } catch (e) {
    console.error(e);
    addLog(`오류: ${errText(e)}`, true);
    toast(errText(e), true);
    return undefined;
  }
}

const CMD_NAME = { 0: 'ECHO', 1: 'GET_INFO', 2: 'GET_KEYMAP', 3: 'SET_KEYMAP', 0x10: 'GET_RGB', 0x11: 'SET_RGB', 0x20: 'GET_TIMING', 0x21: 'SET_TIMING', 0x30: 'SAVE', 0x31: 'LOAD_DEFAULTS', 0x32: 'RELOAD', 0x40: 'DFU_H723', 0x41: 'DFU_F072', 0x50: 'GET_SWITCHES' };
function addLog(text, err = false) {
  const time = new Date().toTimeString().slice(0, 8);
  state.log.unshift({ text: `${time}  ${text}`, err });
  state.log.length = Math.min(state.log.length, 200);
  renderLog();
}
function protoLog(e) {
  // 키 입력 시험의 스위치 상태 읽기(33 ms마다)는 정상일 때 기록하지 않는다
  if (e.cmd === 0x50 && e.status === 0) return;
  const name = CMD_NAME[e.cmd] ?? `0x${e.cmd.toString(16)}`;
  addLog(`${name.padEnd(13)} 보냄 [${e.req} …]  받음 ${e.rawLength}B [${e.raw} …]${e.hadReportId ? '  (앞 바이트=Report ID 3)' : ''}  ${e.cmd === 0 ? '(ECHO: status 자리도 데이터)' : `status=${e.status}`}`, e.status !== 0 && e.status !== 3 && e.cmd !== 0);
}

/* ---------------- 연결 ---------------- */
async function connectReal() {
  if (!('hid' in navigator)) { toast('이 브라우저는 WebHID를 지원하지 않습니다', true); return; }
  let devices;
  try {
    // 전에 허용한 장치가 있으면 선택 창 없이 바로 연다
    // 허용한 장치가 여러 보드(H70과 H22를 같이 꽂음)면 어느 것인지 몰라 선택 창을 띄운다
    const granted = (await navigator.hid.getDevices()).filter(isConfigDevice);
    const oneBoard = granted.length && new Set(granted.map((d) => d.productId)).size === 1;
    if (oneBoard) addLog(`이미 허용한 장치 ${granted.length}개를 씁니다 (선택 창 생략)`);
    devices = oneBoard ? granted : await navigator.hid.requestDevice({ filters: FILTERS });
  } catch (e) {
    toast(errText(e), true);
    addLog(`requestDevice 실패: ${e.name} ${e.message}`, true);
    return;
  }
  if (!devices.length) { addLog('장치 선택 취소'); return; }
  devices.forEach((d, i) => addLog(`찾은 장치 ${i}: ${d.productName} VID ${hex4(d.vendorId)} PID ${hex4(d.productId)} 컬렉션 ${d.collections.map((c) => `${hex4(c.usagePage)}/${hex4(c.usage)} feat[${(c.featureReports ?? []).map((r) => r.reportId).join(',')}]`).join(' ')}`));
  const hid = devices.find(isConfigDevice) ?? devices[0];
  await attach(hid);
}
const hex4 = (n) => `0x${n.toString(16).padStart(4, '0')}`;

async function connectMock() {
  // ?board=h22 : H22 넘버패드, ?fw=stage1 : ECHO/GET_INFO만, ?fw=stage2 : GET_SWITCHES 없음(15:47 빌드 전 실물 펌웨어), ?rid=1 : 응답 앞에 Report ID를 붙임
  const q = new URLSearchParams(location.search);
  const board = BOARDS[q.get('board')] ?? BOARDS[DEFAULT_BOARD];
  const mock = new MockDevice({
    board: board.id,
    defaultKeymap: boardData[board.id].defaults.keymap,
    firmware: ['stage1', 'stage2'].includes(q.get('fw')) ? q.get('fw') : 'full',
    prefixReportId: q.get('rid') === '1',
  });
  await attach(mock);
}

async function attach(hid) {
  await disconnect(true);
  const dev = new H70(hid, protoLog);
  try {
    await dev.open();
  } catch (e) {
    addLog(`open() 실패: ${e.name} ${e.message}`, true);
    toast(`장치를 열지 못했습니다: ${errText(e)}`, true);
    return;
  }
  addLog(`열림: ${hid.productName}${hid.isMock ? '' : ' (실제 장치)'} PID ${hex4(hid.productId)}`);
  setBoard(pickBoard(null, hid.productId));
  state.dev = dev;
  const onGone = () => { addLog('장치 연결이 끊겼습니다'); disconnect(true); toast('키보드 연결이 끊겼습니다'); };
  if (hid.isMock) hid.addEventListener('disconnect', onGone, { once: true });
  else state.realGone = onGone;

  const echo = await guard(() => dev.echo());
  if (echo) addLog(`ECHO ${echo.ok ? '일치' : '불일치'}: 보냄 ${echo.sent.map(h2).join(' ')} / 받음 ${echo.back.map(h2).join(' ')}`, !echo.ok);
  await refreshAll();
  // PID와 GET_INFO board가 다르면 GET_INFO를 따른다
  if (state.info) {
    const b = pickBoard(state.info, hid.productId);
    if (b !== state.board) { addLog(`GET_INFO board=${state.info.board}: ${b.name} 배열로 바꿉니다`); setBoard(b); }
  }
  render();
}
const h2 = (b) => b.toString(16).padStart(2, '0');

async function disconnect(silent = false) {
  const dev = state.dev;
  state.dev = null;
  Object.assign(state, { info: null, keymap: null, savedKeymap: null, rgb: null, timing: null, selected: null });
  state.kt = { mode: 'pc', hw: null, seen: new Set(), down: new Set(), byCode: new Map(), layer: 0, last: '' };
  if (dev) { try { await dev.hid.close(); } catch { /* 이미 끊김 */ } }
  if (!silent) addLog('연결을 끊었습니다');
  render();
}

if ('hid' in navigator) {
  navigator.hid.addEventListener('disconnect', (e) => {
    if (state.dev && e.device === state.dev.hid) state.realGone?.();
  });
}

async function refreshAll() {
  const all = await guard(() => state.dev.readAll());
  if (!all) return;
  state.info = all.info;
  state.keymap = all.keymap;
  state.savedKeymap = all.keymap && (all.info.dirty ? state.savedKeymap ?? clone(all.keymap) : clone(all.keymap));
  state.rgb = all.rgb;
  state.timing = all.timing;
}
async function refreshInfo() {
  const info = await guard(() => state.dev.getInfo());
  if (info) state.info = info;
  renderChrome();
}
const clone = (o) => JSON.parse(JSON.stringify(o));

/* ---------------- 화면 그리기 ---------------- */
function render() {
  renderChrome();
  renderPlate();
  renderKeyInfo();
  renderPicker();
  renderRgb();
  renderTiming();
  renderTools();
  if (state.dev) renderKeytest();
}

function renderChrome() {
  const on = !!state.dev;
  const b = state.board;
  $('#mark-name').textContent = b.short;
  $('#mark-rev').textContent = b.sub;
  document.title = `${b.name} 설정`;
  $('.rail-item[data-view="rgb"]').hidden = !b.rgb;
  $('#seg-bottom').hidden = $('#seg-caps').hidden = !b.variants;
  $('#empty').hidden = on;
  $('#btn-disconnect').hidden = !on;
  $('#btn-save').disabled = !on || !state.keymap;
  const conn = $('#conn');
  conn.classList.toggle('on', on);
  if (on && state.info) {
    const i = state.info;
    const usb = i.usbSpeed === 'HS' ? 'USB HS (480 Mbps)' : `USB FS (12 Mbps)${i.fsForced ? ', HS 실패로 전환됨' : ''}`;
    conn.textContent = `${state.dev.isMock ? '가짜 장치' : '연결됨'} — ${i.board} 펌웨어 ${i.fw} · ${usb}`;
  } else conn.textContent = on ? '연결됨 (정보 없음)' : '연결 안 됨';
  $('#dirty').hidden = !(on && state.info?.dirty);
  $$('.rail-item').forEach((b) => { if (b.dataset.view === state.view) b.setAttribute('aria-current', 'page'); else b.removeAttribute('aria-current'); });
  for (const v of ['keymap', 'rgb', 'timing', 'keytest', 'tools']) $(`#view-${v}`).hidden = !on || state.view !== v;
  $('#km-unsupported').hidden = !!state.keymap;
  $('#rgb-unsupported').hidden = !!state.rgb;
  $('#timing-unsupported').hidden = !!state.timing;
  setRadio('[data-layer]', 'layer', String(state.layer));
  setRadio('[data-bottom]', 'bottom', state.variant.bottom);
  setRadio('[data-caps]', 'caps', state.variant.caps);
  setRadio('[data-ktmode]', 'ktmode', state.kt.mode);
}
function setRadio(sel, key, val) {
  $$(sel).forEach((b) => b.setAttribute('aria-checked', String(b.dataset[key] === val)));
}

/** 배열 그림의 키 요소를 만든다. 화면 폭에 맞춰 1u 크기를 정한다 (34~56 px). 더 좁으면 가로로 스크롤한다. */
function layoutPlate(plate, tag = 'button') {
  plate.replaceChildren();
  const pad = 12, gap = 4;
  const keys = shownKeys();
  const ext = plateExtent(keys);
  const avail = plate.parentElement.clientWidth - 2 * pad - 4;
  // 작은 보드(H22 5.25u)는 키를 조금 더 크게 그린다
  const maxU = ext.w < 10 ? 64 : 56;
  const u = Math.max(34, Math.min(maxU, Math.floor(avail / ext.w)));
  plate.style.setProperty('--u', `${u}px`);
  plate.style.setProperty('--pw', ext.w);
  plate.style.setProperty('--ph', ext.h);
  plate.style.fontSize = u < 44 ? '11px' : '';
  return keys.map((k) => {
    const el = document.createElement(tag);
    el.className = 'key';
    el.style.left = `${pad + (k.cx_u - k.w / 2) * u + gap / 2}px`;
    el.style.top = `${pad + (k.cy_u - k.h / 2) * u + gap / 2}px`;
    el.style.width = `${k.w * u - gap}px`;
    el.style.height = `${k.h * u - gap}px`;
    el.dataset.index = k.fw_index;
    plate.append(el);
    return { k, el };
  });
}

function renderPlate() {
  for (const { k, el } of layoutPlate($('#plate'))) {
    el.setAttribute('role', 'gridcell');
    el.setAttribute('aria-selected', String(state.selected === k.fw_index));
    const v = state.keymap?.[state.layer][k.fw_index];
    if (v !== undefined) {
      const d = KC.describe(v);
      el.classList.add(`k-${d.kind}`);
      if (d.kind === 'none') el.classList.add('none');
      el.innerHTML = `<span>${esc(d.main || '—')}</span>${d.sub ? `<span class="sub">${esc(d.sub)}</span>` : ''}`;
      el.title = `${k.ref} · SW${k.sw} · ${d.title}`;
      el.setAttribute('aria-label', `${k.ref} ${d.title}`);
      if (state.savedKeymap && state.savedKeymap[state.layer][k.fw_index] !== v) el.classList.add('changed');
    } else {
      el.innerHTML = `<span class="sub">${k.ref}</span>`;
      el.title = `${k.ref} · SW${k.sw}`;
      el.setAttribute('aria-label', k.ref);
    }
  }
}
const esc = (s) => String(s).replace(/[&<>"]/g, (c) => ({ '&': '&amp;', '<': '&lt;', '>': '&gt;', '"': '&quot;' }[c]));

/* ---------------- 키 입력 시험 ---------------- */
function testKeys() { return shownKeys(); }

function renderKeytest() {
  const kt = state.kt;
  const keys = layoutPlate($('#plate-test'), 'div');
  for (const { k, el } of keys) {
    const i = k.fw_index;
    // 스위치 상태 모드에서 Fn을 누르고 있으면 레이어 1 표기를 보여 준다
    const layer = kt.mode === 'hw' ? kt.layer : 0;
    const v = state.keymap?.[layer][i];
    const d = v !== undefined ? KC.describe(v) : null;
    el.innerHTML = d ? `<span>${esc(d.main || '—')}</span>${layer ? '<span class="sub">L1</span>' : ''}` : `<span class="sub">${k.ref}</span>`;
    el.classList.toggle('seen', kt.seen.has(i));
    el.classList.toggle('down', kt.down.has(i));
    el.classList.toggle('l1', layer === 1);
    el.title = `${k.ref} · SW${k.sw}`;
  }
  const seen = keys.filter(({ k }) => kt.seen.has(k.fw_index)).length;
  $('#kt-seen').textContent = seen;
  $('#kt-total').textContent = keys.length;
  $('#kt-last').innerHTML = kt.last || '키보드의 키를 하나씩 눌러 보세요.';
  $('#kt-hw-unsupported').hidden = kt.hw !== false;
  $('[data-ktmode="hw"]').disabled = kt.hw === false;
  $('#kt-note').textContent = kt.mode === 'pc'
    ? 'PC가 받은 키를 키맵과 맞춰 표시합니다. Fn·레이어·RGB·DFU 키처럼 PC로 나가지 않는 키와, Win·Alt+Tab처럼 운영체제가 먼저 가져가는 조합은 여기서 잡히지 않습니다. 같은 키코드가 두 자리에 있으면 둘 다 켜집니다.'
    : '키보드가 읽은 스위치 상태를 1초에 약 30번 직접 읽습니다. 디바운스를 거친 값이고, Fn을 누르고 있으면 레이어 1 표기로 바뀝니다.';
}

function ktActive() { return !!state.dev && state.view === 'keytest'; }

function ktKey(e, down) {
  if (!ktActive()) return;
  if (document.querySelector('dialog[open]') || e.target.closest?.('input, textarea, select')) return;
  if (state.kt.mode !== 'pc') {
    // 스위치 상태 모드: 실물은 폴링으로만 본다. 가짜 장치는 PC 입력을 스위치 누름으로 흉내 낸다.
    if (!state.dev.isMock) return;
    e.preventDefault();
    if (down && e.repeat) return;
    const m = down ? matchKc(state.keymap, CODE_TO_KC[e.code], new Set(testKeys().map((k) => k.fw_index))) : null;
    simulateMock(e.code, down, m?.indexes);
    return;
  }
  e.preventDefault();
  const kt = state.kt;
  if (!down) {
    for (const i of kt.byCode.get(e.code) ?? []) kt.down.delete(i);
    kt.byCode.delete(e.code);
    if (state.dev.isMock) simulateMock(e.code, false);
    renderKeytest();
    return;
  }
  if (e.repeat) return;
  const kc = CODE_TO_KC[e.code];
  const keys = testKeys();
  const m = matchKc(state.keymap, kc, new Set(keys.map((k) => k.fw_index)));
  kt.byCode.set(e.code, m.indexes);
  for (const i of m.indexes) { kt.down.add(i); kt.seen.add(i); }
  const where = m.indexes.map((i) => keys.find((k) => k.fw_index === i)?.ref ?? `#${i}`);
  const kcName = kc !== undefined ? (KC.byValue.get(kc)?.name ?? kc) : '모르는 키';
  kt.last = `<b>${esc(e.code)}</b> → ${esc(kcName)}${m.indexes.length ? ` → <b>${esc(where.join(', '))}</b>${m.layer === 1 ? ' (레이어 1)' : ''}` : ' → 키맵에 없음'}`;
  if (state.dev.isMock) simulateMock(e.code, true, m.indexes);
  renderKeytest();
}

// 가짜 장치: PC 입력을 스위치 누름으로 흉내 내 스위치 상태 모드도 시험할 수 있게 한다
const mockByCode = new Map();
function simulateMock(code, down, indexes = []) {
  const hid = state.dev.hid;
  if (down) { mockByCode.set(code, indexes); indexes.forEach((i) => hid.simulateSwitch(i, true)); return; }
  (mockByCode.get(code) ?? []).forEach((i) => hid.simulateSwitch(i, false));
  mockByCode.set(code, []);
}

let ktTimer = null;
async function ktPoll() {
  if (!ktActive() || state.kt.mode !== 'hw') { ktTimer = null; return; }
  const kt = state.kt;
  try {
    const sw = await state.dev.getSwitches();
    const prev = [...kt.down].join();
    const seenBefore = kt.seen.size;
    kt.down = new Set(sw.down);
    sw.pressed.forEach((i) => kt.seen.add(i));
    if (prev !== [...kt.down].join() || kt.layer !== sw.layer || kt.seen.size !== seenBefore) {
      kt.layer = sw.layer;
      const hit = new Set([...sw.down, ...sw.pressed]);
      if (hit.size) {
        const refs = testKeys().filter((k) => hit.has(k.fw_index)).map((k) => `${k.ref}(SW${k.sw})`);
        kt.last = `눌림: <b>${esc(refs.join(', '))}</b>${sw.layer ? ' · 레이어 1' : ''}`;
      }
      renderKeytest();
    }
  } catch (e) {
    if (e instanceof ProtocolError && e.status === STATUS.UNKNOWN_CMD) {
      kt.hw = false; kt.mode = 'pc'; renderChrome(); renderKeytest(); ktTimer = null; return;
    }
    addLog(`스위치 상태 읽기 실패: ${errText(e)}`, true);
  }
  ktTimer = setTimeout(ktPoll, 33);
}

async function enterKeytest() {
  const kt = state.kt;
  if (kt.hw === null && state.dev) {
    try { await state.dev.getSwitches(); kt.hw = true; kt.mode = 'hw'; }
    catch (e) { kt.hw = false; kt.mode = 'pc'; if (!(e instanceof ProtocolError)) addLog(`스위치 상태 확인 실패: ${errText(e)}`, true); }
  }
  renderChrome();
  renderKeytest();
  if (kt.mode === 'hw' && !ktTimer) ktPoll();
}

function selectedKey() {
  return shownKeys().find((k) => k.fw_index === state.selected);
}

function renderKeyInfo() {
  const box = $('#keyinfo');
  const k = selectedKey();
  if (!k && state.board.widthsKnown) {
    box.innerHTML = '<p class="hint">배열에서 키를 고르세요.</p>';
    return;
  }
  if (!k) {
    box.innerHTML = `<p class="hint">배열에서 키를 고르세요.</p>
      <div class="row"><button class="btn ghost small" id="kle-open">KLE로 키캡 폭 불러오기</button>
      <button class="btn ghost small" id="w-reset-all">폭 모두 기본값</button></div>
      <p class="note">PCB 자료에는 키캡 폭이 없어 키 중심 간격으로 추정했습니다. 키를 골라 고치거나 KLE로 불러옵니다.</p>`;
    return;
  }
  const v = state.keymap?.[state.layer][k.fw_index];
  const d = v !== undefined ? KC.describe(v) : null;
  box.innerHTML = `
    <p class="hint">레이어 ${state.layer} · ${esc(k.ref)}</p>
    <p class="big">${d ? esc(d.main || '없음') : esc(k.ref)}</p>
    ${d ? `<p class="hint">${esc(d.title)}</p>` : ''}
    <dl>
      <dt>스위치</dt><dd>SW${k.sw} (펌웨어 인덱스 ${k.fw_index})</dd>
      <dt>키코드 값</dt><dd>${v ?? '—'}</dd>
      ${k.alternate ? '<dt>풋프린트</dt><dd>대체 배열용</dd>' : ''}
      ${state.board.widthsKnown ? `<dt>키캡</dt><dd>${k.h > 1 ? `세로 ${k.h}u` : `${k.w}u`}</dd>` : ''}
    </dl>
    ${state.board.widthsKnown ? `<div class="row">
      <button class="btn ghost small" id="kc-clear" ${state.keymap ? '' : 'disabled'}>키 비우기 (0)</button>
    </div>` : `<div class="row">
      <label for="w-in" class="hint">키캡 폭</label>
      <input type="number" id="w-in" min="1" max="10" step="0.25" value="${k.w}"> <span class="hint">u</span>
      <button class="btn ghost small" id="w-reset">기본값 ${DEFAULT_WIDTHS[k.ref] ?? 1}u</button>
    </div>
    <div class="row">
      <button class="btn ghost small" id="kc-clear" ${state.keymap ? '' : 'disabled'}>키 비우기 (0)</button>
      <button class="btn ghost small" id="kle-open">KLE 불러오기</button>
    </div>`}`;
}

function renderPicker() {
  const tabs = $('#picker-tabs');
  const groups = KC.groups();
  tabs.innerHTML = groups.map((g) => `<button role="tab" data-tab="${g.id}" aria-selected="${g.id === state.pickerTab}">${g.label}</button>`).join('');
  const body = $('#picker-body');
  const cur = state.selected != null ? state.keymap?.[state.layer][state.selected] : undefined;
  const disabled = state.selected == null || !state.keymap;
  if (state.pickerTab === 'holdtap') {
    const isHT = cur >= HOLDTAP_SAME && cur < HOLDTAP_SAME + 256 ? HOLDTAP_SAME : cur >= HOLDTAP_FN && cur < HOLDTAP_FN + 256 ? HOLDTAP_FN : 0;
    const base = isHT ? cur - isHT : (cur >= 1 && cur <= 255 ? cur : 4);
    body.innerHTML = `
      <div class="ht">
        <label>짧게 눌렀을 때 키
          <select id="ht-base" ${disabled ? 'disabled' : ''}>${KC.basicKeys.map((k) => `<option value="${k.value}" ${k.value === base ? 'selected' : ''}>${esc(KC.legendOf(k.name))} — ${k.name}</option>`).join('')}</select>
        </label>
        <div class="modes" role="radiogroup" aria-label="길게 눌렀을 때">
          <label><input type="radio" name="ht-mode" value="${HOLDTAP_SAME}" ${isHT !== HOLDTAP_FN ? 'checked' : ''} ${disabled ? 'disabled' : ''}> 길게: 홀드탭 시간이 지나면 떼기 전에 레이어 1의 같은 자리 키를 한 번 보냄</label>
          <label><input type="radio" name="ht-mode" value="${HOLDTAP_FN}" ${isHT === HOLDTAP_FN ? 'checked' : ''} ${disabled ? 'disabled' : ''}> 길게: 누르는 동안 레이어 1 (Fn)</label>
        </div>
        <div><button class="btn solid" id="ht-apply" ${disabled ? 'disabled' : ''}>홀드탭 적용</button></div>
        <p class="note">길게의 기준 시간은 타이밍의 홀드탭 시간(지금 ${state.timing?.hold_ms ?? DEFAULT_TIMING.hold_ms} ms)입니다.</p>
      </div>`;
    return;
  }
  const g = groups.find((x) => x.id === state.pickerTab);
  body.innerHTML = g.sections.map((s) => `
    <h4>${s.label}</h4>
    <div class="kc-grid">${s.keys.map((k) => {
      const desc = KC.descOf(k.name);
      return `<button class="kc ${desc ? 'wide' : ''}" data-kc="${k.value}" aria-pressed="${cur === k.value}" title="${k.name} (${k.value})" ${disabled ? 'disabled' : ''}>${esc(KC.legendOf(k.name))}${desc ? `<small>${esc(desc)}</small>` : ''}</button>`;
    }).join('')}</div>`).join('');
}

function renderRgb() {
  const r = state.rgb;
  const dis = !r;
  for (const id of ['#rgb-hue', '#rgb-bright', '#rgb-max', '#rgb-white']) $(id).disabled = dis;
  const rgb = r ?? { color: 255, bright: 0, max_bright: 255 };
  const white = rgb.color === 255;
  if (!white) $('#rgb-hue').value = rgb.color;
  $('#rgb-hue').classList.toggle('off', white);
  $('#rgb-hue-out').textContent = white ? '흰색' : rgb.color;
  $('#rgb-white').setAttribute('aria-pressed', String(white));
  $('#rgb-bright').value = rgb.bright;
  $('#rgb-bright-out').textContent = rgb.bright;
  $('#rgb-max').value = rgb.max_bright;
  $('#rgb-max-out').textContent = rgb.max_bright;
  const eff = Math.min(rgb.bright, rgb.max_bright);
  $('#rgb-effective').textContent = r ? `실제 밝기 ${eff} / 255${eff === 0 ? ' (꺼짐)' : ''}` : '';
  const bar = $('#lightbar');
  bar.style.setProperty('--lc', white ? '#ffffff' : `hsl(${(rgb.color * 360) / 255} 100% 55%)`);
  bar.style.setProperty('--la', String(eff === 0 ? 0.04 : 0.15 + (0.85 * eff) / 255));
}

function renderTiming() {
  const t = state.timing ?? DEFAULT_TIMING;
  for (const id of ['#t-hold', '#t-hold-n', '#t-deb', '#t-deb-n', '#t-default']) $(id).disabled = !state.timing;
  $('#t-hold').value = $('#t-hold-n').value = t.hold_ms;
  $('#t-deb').value = $('#t-deb-n').value = t.debounce_ms;
}

function renderTools() {
  const i = state.info;
  const rows = i ? [
    ['장치', state.dev.isMock ? '가짜 장치 (mock)' : state.dev.hid.productName || state.board.name],
    ['보드', i.board],
    ['펌웨어', i.fw],
    ['프로토콜', `v${i.proto}`],
    ['USB 속도', i.usbSpeed === 'HS' ? 'HS (480 Mbps)' : 'FS (12 Mbps)'],
    ['HS → FS 전환', i.fsForced ? '전환됨 (HS 연결 실패)' : '아니오'],
    ['키·레이어', `${i.keyCount}키 · ${i.layers}레이어`],
    ['설정 출처', i.cfgSource === 'flash' ? '저장된 설정 (Flash)' : '펌웨어 기본값'],
    ['저장 안 된 변경', i.dirty ? '있음' : '없음'],
    ['응답 첫 바이트', state.dev.reportIdPrefixSeen == null ? '—' : state.dev.reportIdPrefixSeen ? `Report ID(3) 포함, ${state.dev.rawLength}B` : `cmd부터, ${state.dev.rawLength}B`],
  ] : [];
  $('#info').innerHTML = rows.map(([a, b]) => `<dt>${a}</dt><dd>${esc(b)}</dd>`).join('');
  const on = !!state.dev;
  for (const id of ['#btn-echo', '#btn-defaults', '#btn-reload', '#btn-export', '#btn-dfu-h723', '#btn-dfu-f072']) $(id).disabled = !on;
  $('#file-import').disabled = !on;
  const single = state.board.dfu === 'single';
  $('#btn-dfu-h723').textContent = single ? `${state.board.short}를 DFU로 보내기` : 'H723을 DFU로 보내기';
  $('#btn-dfu-f072').hidden = single;
  $('#dfu-note').textContent = single
    ? `키보드(STM32F072) 연결이 끊기고 DFU 장치(STM32 BOOTLOADER)로 잡힙니다. 펌웨어를 올린 뒤 USB를 다시 꽂으면 키보드로 돌아옵니다.`
    : 'H723은 키보드 연결이 끊기고 DFU 장치(STM32 BOOTLOADER)로 잡힙니다. STM32CubeProgrammer의 Start(0x08000000)나 USB 다시 꽂기로 돌아옵니다. F072는 J9 USB로 따로 잡힙니다.';
}

function renderLog() {
  $('#log').innerHTML = state.log.map((l) => `<li class="${l.err ? 'err' : ''}">${esc(l.text)}</li>`).join('');
}

/* ---------------- 동작 ---------------- */
async function setKey(kc) {
  if (state.selected == null || !state.keymap) return;
  const layer = state.layer, idx = state.selected;
  const ok = await guard(() => state.dev.setKey(layer, idx, kc));
  if (ok === undefined) return;
  state.keymap[layer][idx] = kc;
  await refreshInfo();
  renderPlate(); renderKeyInfo(); renderPicker();
}

let rgbTimer;
function pushRgb(patch) {
  if (!state.rgb) return;
  Object.assign(state.rgb, patch);
  renderRgb();
  clearTimeout(rgbTimer);
  // 슬라이더를 끄는 동안 명령이 쌓이지 않게 60 ms 모아서 보낸다
  rgbTimer = setTimeout(async () => { await guard(() => state.dev.setRgb(state.rgb)); refreshInfo(); }, 60);
}

let timingTimer;
function pushTiming(patch) {
  if (!state.timing) return;
  const t = { ...state.timing, ...patch };
  const clamp = (v, [a, b]) => Math.min(b, Math.max(a, Math.round(v) || a));
  t.hold_ms = clamp(t.hold_ms, TIMING_LIMITS.hold);
  t.debounce_ms = clamp(t.debounce_ms, TIMING_LIMITS.debounce);
  state.timing = t;
  renderTiming();
  clearTimeout(timingTimer);
  timingTimer = setTimeout(async () => { await guard(() => state.dev.setTiming(state.timing)); refreshInfo(); }, 150);
}

async function save() {
  const btn = $('#btn-save');
  btn.disabled = true;
  btn.textContent = '저장 중…';
  const info = await guard(() => state.dev.save(), '키보드에 저장했습니다');
  btn.textContent = '키보드에 저장';
  if (info) {
    state.info = info;
    state.savedKeymap = clone(state.keymap);
  }
  render();
}

function confirmDialog(title, body, okLabel) {
  const dlg = $('#confirm');
  $('#confirm-title').textContent = title;
  $('#confirm-body').textContent = body;
  $('#confirm-ok').textContent = okLabel;
  dlg.returnValue = '';
  dlg.showModal();
  return new Promise((res) => dlg.addEventListener('close', () => res(dlg.returnValue === 'ok'), { once: true }));
}

function exportJson() {
  const data = {
    format: state.board.exportFormat,
    version: 1,
    exported: new Date().toISOString(),
    firmware: state.info?.fw,
    keymap: state.keymap,
    rgb: state.rgb,
    timing: state.timing,
    layout: { variant: state.variant, widths: state.widths },
  };
  const blob = new Blob([JSON.stringify(data, null, 1)], { type: 'application/json' });
  const a = document.createElement('a');
  a.href = URL.createObjectURL(blob);
  a.download = `${state.board.exportFormat}-${new Date().toISOString().slice(0, 10)}.json`;
  a.click();
  URL.revokeObjectURL(a.href);
  toast('설정 파일을 내보냈습니다');
}

function validKeymap(km) {
  return Array.isArray(km) && km.length === 2 && km.every((l) => Array.isArray(l) && l.length === state.board.keyCount && l.every((v) => Number.isInteger(v) && v >= 0 && v <= 0xffff));
}

async function importJson(file) {
  let data;
  try { data = JSON.parse(await file.text()); } catch { toast('JSON 파일을 읽지 못했습니다', true); return; }
  if (data.format !== state.board.exportFormat) { toast(`${state.board.name} 설정 파일이 아닙니다`, true); return; }
  const parts = [];
  if (data.layout?.variant) { state.variant = data.layout.variant; store.set('h70.variant', state.variant); }
  if (data.layout?.widths && !state.board.widthsKnown) { state.widths = data.layout.widths; store.set(widthsKey(), state.widths); }
  if (data.keymap && state.keymap) {
    if (!validKeymap(data.keymap)) { toast(`키맵 형식이 맞지 않습니다 (2 × ${state.board.keyCount}개)`, true); return; }
    if (await guard(() => state.dev.setKeymap(data.keymap)) !== undefined) { state.keymap = clone(data.keymap); parts.push('키맵'); }
  }
  if (data.rgb && state.rgb) {
    const r = { color: data.rgb.color & 255, bright: data.rgb.bright & 255, max_bright: data.rgb.max_bright & 255 };
    if (await guard(() => state.dev.setRgb(r)) !== undefined) { state.rgb = r; parts.push('RGB'); }
  }
  if (data.timing && state.timing) {
    if (await guard(() => state.dev.setTiming(data.timing)) !== undefined) { state.timing = { ...data.timing }; parts.push('타이밍'); }
  }
  await refreshInfo();
  render();
  toast(parts.length ? `${parts.join('·')}을 가져왔습니다. 저장해야 남습니다.` : '배열 설정만 가져왔습니다');
}

/* ---------------- 이벤트 ---------------- */
$('#btn-connect').addEventListener('click', connectReal);
$('#btn-mock').addEventListener('click', connectMock);
$('#btn-disconnect').addEventListener('click', () => disconnect());
$('#btn-save').addEventListener('click', save);
$('#nohid').hidden = 'hid' in navigator;

$$('.rail-item').forEach((b) => b.addEventListener('click', () => {
  state.view = b.dataset.view;
  renderChrome();
  // 숨겨진 동안 그린 배열은 폭을 0으로 재서 1u가 최소값(34 px)이 된다: 보일 때 다시 그린다
  if (state.view === 'keymap') renderPlate();
  if (state.view === 'keytest') enterKeytest();
}));
$$('[data-ktmode]').forEach((b) => b.addEventListener('click', () => {
  if (b.disabled) return;
  state.kt.mode = b.dataset.ktmode;
  state.kt.down.clear();
  state.kt.layer = 0;
  renderChrome();
  renderKeytest();
  if (state.kt.mode === 'hw' && !ktTimer) ktPoll();
}));
$('#kt-clear').addEventListener('click', (e) => {
  const kt = state.kt;
  kt.seen.clear(); kt.down.clear(); kt.byCode.clear(); kt.last = '';
  e.currentTarget.blur();
  renderKeytest();
});
window.addEventListener('keydown', (e) => ktKey(e, true));
window.addEventListener('keyup', (e) => ktKey(e, false));
window.addEventListener('blur', () => { state.kt.down.clear(); state.kt.byCode.clear(); if (ktActive()) renderKeytest(); });
$$('[data-layer]').forEach((b) => b.addEventListener('click', () => { state.layer = +b.dataset.layer; render(); }));
$$('[data-bottom]').forEach((b) => b.addEventListener('click', () => {
  state.variant = { ...state.variant, bottom: b.dataset.bottom };
  store.set('h70.variant', state.variant);
  if (unusedIndexes(layoutKeys(), state.variant).includes(state.selected)) state.selected = null;
  render();
}));
$$('[data-caps]').forEach((b) => b.addEventListener('click', () => {
  state.variant = { ...state.variant, caps: b.dataset.caps };
  store.set('h70.variant', state.variant);
  render();
}));

$('#plate').addEventListener('click', (e) => {
  const k = e.target.closest('.key');
  if (!k) return;
  state.selected = +k.dataset.index;
  renderPlate(); renderKeyInfo(); renderPicker();
});
// 화살표로 배열 안에서 이동
$('#plate').addEventListener('keydown', (e) => {
  if (!['ArrowLeft', 'ArrowRight', 'ArrowUp', 'ArrowDown'].includes(e.key) || state.selected == null) return;
  const keys = shownKeys();
  const cur = keys.find((k) => k.fw_index === state.selected);
  const dir = { ArrowLeft: [-1, 0], ArrowRight: [1, 0], ArrowUp: [0, -1], ArrowDown: [0, 1] }[e.key];
  let best = null, bd = Infinity;
  for (const k of keys) {
    const dx = k.cx_u - cur.cx_u, dy = k.cy_u - cur.cy_u;
    if (dx * dir[0] + dy * dir[1] <= 0.1) continue;
    const d = Math.abs(dx * dir[1]) * 3 + Math.abs(dy * dir[0]) * 3 + Math.hypot(dx, dy);
    if (d < bd) { bd = d; best = k; }
  }
  if (!best) return;
  e.preventDefault();
  state.selected = best.fw_index;
  renderPlate(); renderKeyInfo(); renderPicker();
  $(`#plate .key[data-index="${best.fw_index}"]`)?.focus();
});

$('#keyinfo').addEventListener('click', (e) => {
  const id = e.target.id;
  if (id === 'kc-clear') setKey(0);
  if (id === 'kle-open') { $('#kle-out').textContent = ''; $('#kle').showModal(); }
  if (id === 'w-reset-all') { state.widths = {}; store.set(widthsKey(), {}); renderPlate(); toast('키캡 폭을 기본값으로 되돌렸습니다'); }
  if (id === 'w-reset') {
    const k = selectedKey();
    delete state.widths[k.ref];
    store.set(widthsKey(), state.widths);
    renderPlate(); renderKeyInfo();
  }
});
$('#keyinfo').addEventListener('change', (e) => {
  if (e.target.id !== 'w-in') return;
  const w = Math.round(parseFloat(e.target.value) * 4) / 4;
  if (!(w >= 1 && w <= 10)) return;
  state.widths[selectedKey().ref] = w;
  store.set(widthsKey(), state.widths);
  renderPlate();
});

$('#picker-tabs').addEventListener('click', (e) => {
  const t = e.target.closest('[data-tab]');
  if (!t) return;
  state.pickerTab = t.dataset.tab;
  renderPicker();
});
$('#picker-body').addEventListener('click', (e) => {
  const b = e.target.closest('[data-kc]');
  if (b) { setKey(+b.dataset.kc); return; }
  if (e.target.id === 'ht-apply') {
    const base = +$('#ht-base').value;
    const mode = +$('input[name=ht-mode]:checked').value;
    setKey(mode + base);
  }
});

$('#rgb-hue').addEventListener('input', (e) => pushRgb({ color: +e.target.value }));
$('#rgb-white').addEventListener('click', () => pushRgb({ color: state.rgb.color === 255 ? +$('#rgb-hue').value : 255 }));
$('#rgb-bright').addEventListener('input', (e) => pushRgb({ bright: +e.target.value }));
$('#rgb-max').addEventListener('input', (e) => pushRgb({ max_bright: +e.target.value }));

$('#t-hold').addEventListener('input', (e) => pushTiming({ hold_ms: +e.target.value }));
$('#t-hold-n').addEventListener('change', (e) => pushTiming({ hold_ms: +e.target.value }));
$('#t-deb').addEventListener('input', (e) => pushTiming({ debounce_ms: +e.target.value }));
$('#t-deb-n').addEventListener('change', (e) => pushTiming({ debounce_ms: +e.target.value }));
$('#t-default').addEventListener('click', () => pushTiming({ ...DEFAULT_TIMING }));

$('#btn-echo').addEventListener('click', async () => {
  const payload = Array.from(crypto.getRandomValues(new Uint8Array(8)));
  const r = await guard(() => state.dev.echo(payload));
  if (!r) return;
  const msg = `ECHO ${r.ok ? '일치' : '불일치'} — 보냄 ${r.sent.map(h2).join(' ')} / 받음 ${r.back.map(h2).join(' ')}`;
  $('#echo-out').textContent = msg;
  addLog(msg, !r.ok);
  renderTools();
});
$('#btn-defaults').addEventListener('click', async () => {
  if (!(await confirmDialog('펌웨어 기본값으로 되돌릴까요?', '키맵, RGB, 타이밍이 펌웨어 기본값으로 바뀝니다. 저장하기 전에는 저장된 설정을 다시 읽어 되돌릴 수 있습니다.', '되돌리기'))) return;
  if (await guard(() => state.dev.loadDefaults()) === undefined) return;
  await refreshAll();
  render();
  toast('기본값으로 되돌렸습니다. 저장해야 남습니다.');
});
$('#btn-reload').addEventListener('click', async () => {
  if (await guard(() => state.dev.reload()) === undefined) return;
  await refreshAll();
  state.savedKeymap = state.keymap && clone(state.keymap);
  render();
  toast('저장된 설정을 다시 읽었습니다');
});
$('#btn-export').addEventListener('click', exportJson);
$('#file-import').addEventListener('change', (e) => { const f = e.target.files[0]; e.target.value = ''; if (f) importJson(f); });

$('#btn-dfu-h723').addEventListener('click', async () => {
  const single = state.board.dfu === 'single';
  const ok = single
    ? await confirmDialog(`${state.board.short}를 DFU로 보낼까요?`, '키보드가 펌웨어 업데이트 모드로 들어가 연결이 끊깁니다. STM32CubeProgrammer(USB)로 펌웨어를 올린 뒤 USB를 다시 꽂으면 키보드로 돌아옵니다.', 'DFU로 보내기')
    : await confirmDialog('H723을 DFU로 보낼까요?', '키보드가 펌웨어 업데이트 모드로 들어가 연결이 끊깁니다. 펌웨어를 올린 뒤 STM32CubeProgrammer에서 Start(0x08000000)를 누르거나 USB를 다시 꽂으면 키보드로 돌아옵니다.', 'DFU로 보내기');
  if (!ok) return;
  if (state.info?.dirty && !(await confirmDialog('저장 안 된 변경이 있습니다', 'DFU로 들어가면 저장하지 않은 변경은 사라집니다. 그래도 진행할까요?', '그래도 진행'))) return;
  if (single) await guard(() => state.dev.dfu(), `${state.board.short}가 DFU로 들어갑니다`);
  else await guard(() => state.dev.dfuH723(), 'H723이 DFU로 들어갑니다');
});
$('#btn-dfu-f072').addEventListener('click', async () => {
  if (!(await confirmDialog('F072(RGB 컨트롤러)를 DFU로 보낼까요?', 'RGB가 꺼지고 F072가 J9 USB로 STM32 BOOTLOADER로 잡힙니다. 키보드 연결은 유지됩니다.', 'DFU로 보내기'))) return;
  await guard(() => state.dev.dfuF072(), 'F072가 DFU로 들어갑니다');
});

// KLE
$('#kle-file').addEventListener('change', async (e) => {
  const f = e.target.files[0];
  if (f) $('#kle-text').value = await f.text();
});
$('#kle-apply').addEventListener('click', (e) => {
  e.preventDefault();
  try {
    const keys = parseKle(parseKleText($('#kle-text').value));
    const pcb = visibleKeys(layoutKeys(), state.variant).concat(layoutKeys().filter((k) => k.alternate));
    const m = matchKle(keys, pcb);
    Object.assign(state.widths, m.widths);
    store.set(widthsKey(), state.widths);
    $('#kle-out').textContent = `KLE 키 ${m.total}개 중 ${m.matched}개의 폭을 가져왔습니다.`;
    renderPlate(); renderKeyInfo();
  } catch (err) {
    $('#kle-out').textContent = `읽지 못했습니다: ${err.message}`;
  }
});

let resizeTimer;
window.addEventListener('resize', () => { clearTimeout(resizeTimer); resizeTimer = setTimeout(() => { renderPlate(); if (state.dev) renderKeytest(); }, 80); });

// 개발·시험용: 콘솔에서 상태 보기
window.h70 = { state };
setBoard(BOARDS[new URLSearchParams(location.search).get('board')] ?? BOARDS[DEFAULT_BOARD]);
render();
renderLog();
