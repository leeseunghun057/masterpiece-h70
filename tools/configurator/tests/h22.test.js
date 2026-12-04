import { test } from 'node:test';
import assert from 'node:assert/strict';
import { readFileSync } from 'node:fs';
import { CMD, STATUS } from '../src/protocol.js';
import { MockDevice } from '../src/mock-device.js';
import { H70, ProtocolError } from '../src/device.js';
import { Keycodes } from '../src/keycodes.js';
import { visibleKeys, plateExtent } from '../src/layout.js';
import { BOARDS, FILTERS, pickBoard, isConfigDevice } from '../src/boards.js';

const json = (p) => JSON.parse(readFileSync(new URL(p, import.meta.url), 'utf8'));
const h22Defaults = json('../data/h22-default-keymap.json').keymap;
const h22Layout = json('../data/h22-layout.json');
const h70Layout = json('../data/h70-rev3-layout.json');
const kcJson = json('../data/h70-keycodes.json');

const makeH22 = async (opts = {}) => {
  const mock = new MockDevice({ defaultKeymap: h22Defaults, saveMs: 80, board: 'h22', ...opts });
  const dev = new H70(mock);
  await dev.open();
  return { mock, dev };
};

test('장치 필터: H70(PID 0x0507)과 H22(PID 0x0022) 둘 다, 설정 채널 컬렉션만', () => {
  assert.deepEqual(FILTERS.map((f) => f.productId).sort((a, b) => a - b), [0x0022, 0x0507]);
  for (const f of FILTERS) {
    assert.equal(f.vendorId, 0x0507);
    assert.equal(f.usagePage, 0xff60);
    assert.equal(f.usage, 0x61);
  }
  const col = [{ usagePage: 0xff60, usage: 0x61 }];
  assert.equal(isConfigDevice({ vendorId: 0x0507, productId: 0x0022, collections: col }), true);
  assert.equal(isConfigDevice({ vendorId: 0x0507, productId: 0x0022, collections: [{ usagePage: 1, usage: 6 }] }), false);
  assert.equal(isConfigDevice({ vendorId: 0x0507, productId: 0x1234, collections: col }), false);
});

test('보드 고르기: GET_INFO board가 먼저, 그다음 PID, 키 개수', () => {
  assert.equal(pickBoard({ board: 'H22' }, 0x0507).id, 'h22');
  assert.equal(pickBoard({ board: 'H70R3' }, 0x0022).id, 'h70');
  assert.equal(pickBoard({ board: '' }, 0x0022).id, 'h22');
  assert.equal(pickBoard({ board: '', keyCount: 22 }).id, 'h22');
  assert.equal(pickBoard(null).id, 'h70');
});

test('H22 mock: GET_INFO는 board=H22, 22키, 2레이어, FS', async () => {
  const { mock, dev } = await makeH22();
  assert.equal(mock.productId, 0x0022);
  assert.equal((await dev.echo()).ok, true);
  const info = await dev.getInfo();
  assert.equal(info.board, 'H22');
  assert.equal(info.keyCount, 22);
  assert.equal(info.layers, 2);
  assert.equal(info.usbSpeed, 'FS');
  assert.equal(dev.keyCount, 22);
});

test('H22: readAll은 키맵 22개×2, RGB는 null(status 1), 타이밍은 읽힌다', async () => {
  const { dev } = await makeH22();
  const all = await dev.readAll();
  assert.equal(all.keymap.length, 2);
  assert.equal(all.keymap[0].length, 22);
  assert.deepEqual(all.keymap, h22Defaults);
  assert.equal(all.rgb, null);
  assert.deepEqual(all.timing, { hold_ms: 250, debounce_ms: 20 });
  await assert.rejects(dev.setRgb({ color: 1, bright: 1, max_bright: 1 }), (e) => e instanceof ProtocolError && e.status === STATUS.UNKNOWN_CMD);
});

test('H22: 키 바꾸고 SAVE → RELOAD 뒤에도 남는다, 범위 밖은 인자 오류', async () => {
  const { dev } = await makeH22();
  await dev.readAll();
  await dev.setKey(0, 21, 4);
  const info = await dev.save({ interval: 30 });
  assert.equal(info.cfgSource, 'flash');
  await dev.loadDefaults();
  assert.equal((await dev.getKeymap())[0][21], 5000);
  await dev.reload();
  assert.equal((await dev.getKeymap())[0][21], 4);
  await assert.rejects(dev.request(CMD.GET_KEYMAP, [0, 13, 10]), (e) => e instanceof ProtocolError && e.status === STATUS.BAD_ARG);
  // 전체 쓰기도 22개 기준으로 나눠 보낸다
  await dev.setKeymap(h22Defaults);
  assert.deepEqual(await dev.getKeymap(), h22Defaults);
});

test('H22: 스위치 상태는 22개 비트만 읽는다', async () => {
  const { mock, dev } = await makeH22();
  await dev.getInfo();
  mock.simulateSwitch(21, true); // Fn
  mock.simulateSwitch(0, true);
  const sw = await dev.getSwitches();
  assert.deepEqual(sw.down, [0, 21]);
  assert.equal(sw.layer, 1);
});

test('H22: DFU는 0x40·0x41 모두 연결이 끊긴다', async () => {
  for (const which of ['dfu', 'dfuF072']) {
    const { mock, dev } = await makeH22();
    const gone = new Promise((r) => mock.addEventListener('disconnect', r, { once: true }));
    await dev[which]();
    await gone;
    assert.equal(mock.opened, false, which);
  }
});

test('H22 배열: 22키, 세로 2u(MX6·MX15)와 가로 2u(MX21), 키끼리 겹치지 않는다', () => {
  const keys = visibleKeys(h22Layout.keys, { bottom: '7u', caps: '1.75u' });
  assert.equal(keys.length, 22);
  assert.deepEqual(keys.map((k) => k.fw_index), [...Array(22).keys()]);
  const by = Object.fromEntries(keys.map((k) => [k.ref, k]));
  assert.equal(by.MX6.h, 2);
  assert.equal(by.MX15.h, 2);
  assert.equal(by.MX21.w, 2);
  assert.equal(by.MX14.w, 1, 'H70 추정 폭(MX14=2u)이 H22에 섞이지 않는다');
  const box = (k) => [k.cx_u - k.w / 2, k.cy_u - k.h / 2, k.cx_u + k.w / 2, k.cy_u + k.h / 2];
  for (let i = 0; i < keys.length; i++) {
    for (let j = i + 1; j < keys.length; j++) {
      const [a0, a1, a2, a3] = box(keys[i]);
      const [b0, b1, b2, b3] = box(keys[j]);
      const overlap = a0 < b2 - 1e-9 && b0 < a2 - 1e-9 && a1 < b3 - 1e-9 && b1 < a3 - 1e-9;
      assert.equal(overlap, false, `${keys[i].ref}와 ${keys[j].ref}가 겹침`);
    }
  }
  assert.deepEqual(plateExtent(keys), { w: 5.25, h: 5 });
});

test('H70 배열 범위는 그대로 18.25u × 5u', () => {
  const keys = visibleKeys(h70Layout.keys, { bottom: '7u', caps: '1.75u' });
  assert.deepEqual(plateExtent(keys), { w: 18.25, h: 5 });
  assert.ok(keys.every((k) => k.h === 1));
});

test('H22 키코드: RGB 키와 F072 DFU를 숨기고 KC_BOOT은 DFU로 표기', () => {
  const kc = new Keycodes(kcJson);
  kc.setBoard(BOARDS.h22);
  const all = kc.groups().flatMap((g) => g.sections.flatMap((s) => s.keys.map((k) => k.name)));
  for (const n of BOARDS.h22.hideKeycodes) assert.equal(all.includes(n), false, n);
  assert.ok(all.includes('KC_BOOT'));
  assert.equal(kc.groups().find((g) => g.id === 'rgb').label, '시스템');
  assert.equal(kc.describe(5200).main, 'DFU');
  assert.match(kc.describe(5100).title, /LED가 없어/);
  // H70으로 돌아가면 원래대로
  kc.setBoard(BOARDS.h70);
  assert.equal(kc.describe(5200).main, 'H723 DFU');
  assert.equal(kc.groups().flatMap((g) => g.sections.flatMap((s) => s.keys)).length, kcJson.keycodes.length);
});
