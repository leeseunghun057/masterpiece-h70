import { test } from 'node:test';
import assert from 'node:assert/strict';
import { readFileSync } from 'node:fs';
import { normalizeResponse, buildRequest, parseInfo, CMD, STATUS } from '../src/protocol.js';
import { MockDevice } from '../src/mock-device.js';
import { H70, ProtocolError } from '../src/device.js';
import { Keycodes } from '../src/keycodes.js';
import { visibleKeys, unusedIndexes, parseKle, parseKleText, matchKle } from '../src/layout.js';

const json = (p) => JSON.parse(readFileSync(new URL(p, import.meta.url), 'utf8'));
const defaults = json('../data/default-keymap.json').keymap;
const layout = json('../data/h70-rev3-layout.json');
const kcJson = json('../data/h70-keycodes.json');

const makeDev = async (opts = {}) => {
  const mock = new MockDevice({ defaultKeymap: defaults, saveMs: 120, ...opts });
  const dev = new H70(mock);
  await dev.open();
  return { mock, dev };
};

test('응답 정규화: Report ID가 앞에 붙은 33바이트를 떼어 낸다', () => {
  const raw = new Uint8Array(33); raw[0] = 3; raw[1] = 0x01; raw[2] = 0; raw[3] = 1;
  const { bytes, hadReportId } = normalizeResponse(raw, 0x01);
  assert.equal(hadReportId, true);
  assert.equal(bytes.length, 32);
  assert.deepEqual([...bytes.subarray(0, 3)], [1, 0, 1]);
});

test('응답 정규화: 32바이트 그대로면 건드리지 않는다', () => {
  const raw = new Uint8Array(32); raw[0] = 0x01;
  assert.equal(normalizeResponse(raw, 0x01).hadReportId, false);
});

test('응답 정규화: SET_KEYMAP(cmd=3) 응답은 Report ID로 착각하지 않는다', () => {
  const raw = new Uint8Array(32); raw[0] = 3; raw[1] = 0;
  assert.equal(normalizeResponse(raw, 0x03).hadReportId, false);
});

test('요청은 32바이트, 첫 바이트가 cmd', () => {
  const r = buildRequest(0x11, [1, 2, 3]);
  assert.equal(r.length, 32);
  assert.deepEqual([...r.subarray(0, 4)], [0x11, 1, 2, 3]);
});

for (const prefixReportId of [false, true]) {
  test(`ECHO·GET_INFO 왕복 (Report ID 앞붙임=${prefixReportId})`, async () => {
    const { dev } = await makeDev({ prefixReportId });
    const e = await dev.echo([0xa5, 0x5a, 0x12, 0x34]);
    assert.equal(e.ok, true);
    const info = await dev.getInfo();
    assert.equal(info.board, 'H70R3');
    assert.equal(info.keyCount, 71);
    assert.equal(info.layers, 2);
    assert.equal(info.fw, '1.0.0');
    assert.equal(dev.reportIdPrefixSeen, prefixReportId);
  });
}

test('GET_INFO 바이트 배치가 펌웨어(main.c Cfg_Handle)와 같다', () => {
  const d = [1, 1, 0, 0, ...'H70R3'.split('').map((c) => c.charCodeAt(0)), 0, 71, 2, 1, 1, 0, 0];
  const i = parseInfo(d);
  assert.deepEqual(i, { proto: 1, fw: '1.0.0', board: 'H70R3', keyCount: 71, layers: 2, usbSpeed: 'FS', fsForced: true, cfgSource: 'default', dirty: false });
});

test('키맵 읽기·쓰기 (13개씩 나눠서)', async () => {
  const { dev } = await makeDev();
  const km = await dev.getKeymap();
  assert.deepEqual(km, defaults);
  await dev.setKey(1, 70, 10226);
  const km2 = await dev.getKeymap();
  assert.equal(km2[1][70], 10226);
  const info = await dev.getInfo();
  assert.equal(info.dirty, true);
});

test('범위 밖 키맵 요청은 인자 오류', async () => {
  const { dev } = await makeDev();
  await assert.rejects(dev.request(CMD.GET_KEYMAP, [0, 65, 13]), (e) => e instanceof ProtocolError && e.status === STATUS.BAD_ARG);
});

test('RGB·타이밍 설정, 타이밍 범위 검사', async () => {
  const { dev } = await makeDev();
  await dev.setRgb({ color: 40, bright: 128, max_bright: 200 });
  assert.deepEqual(await dev.getRgb(), { color: 40, bright: 128, max_bright: 200 });
  assert.deepEqual(await dev.getTiming(), { hold_ms: 250, debounce_ms: 20 });
  await dev.setTiming({ hold_ms: 300, debounce_ms: 5 });
  assert.deepEqual(await dev.getTiming(), { hold_ms: 300, debounce_ms: 5 });
  await assert.rejects(dev.setTiming({ hold_ms: 20, debounce_ms: 5 }), ProtocolError);
});

test('SAVE는 BUSY가 풀릴 때까지 기다리고, 기본값 복원·RELOAD가 동작한다', async () => {
  const { dev } = await makeDev();
  await dev.setRgb({ color: 10, bright: 20, max_bright: 30 });
  const info = await dev.save({ interval: 50 });
  assert.equal(info.dirty, false);
  assert.equal(info.cfgSource, 'flash');
  await dev.loadDefaults();
  assert.equal((await dev.getRgb()).color, 255);
  await dev.reload();
  assert.equal((await dev.getRgb()).color, 10);
});

test('DFU는 magic이 맞아야 하고, H723 DFU 뒤 연결이 끊긴다', async () => {
  const { mock, dev } = await makeDev();
  await assert.rejects(dev.request(CMD.DFU_F072, [0, 0, 0, 0]), ProtocolError);
  await dev.dfuF072();
  const gone = new Promise((r) => mock.addEventListener('disconnect', r, { once: true }));
  await dev.dfuH723();
  await gone;
  assert.equal(mock.opened, false);
});

test('1단계 펌웨어 흉내: 키맵 등은 null로 읽힌다', async () => {
  const { dev } = await makeDev({ firmware: 'stage1' });
  const all = await dev.readAll();
  assert.equal(all.info.board, 'H70R3');
  assert.equal(all.keymap, null);
  assert.equal(all.rgb, null);
});

test('키코드 표기', () => {
  const kc = new Keycodes(kcJson);
  assert.equal(kc.describe(0).kind, 'none');
  assert.equal(kc.describe(4).main, 'A');
  assert.equal(kc.describe(30030).sub, '길게 L1');
  assert.equal(kc.describe(50230).main, 'RAlt');
  assert.equal(kc.describe(10226).kind, 'media');
  assert.equal(kc.describe(5000).kind, 'layer');
  const all = kc.groups().flatMap((g) => g.sections.flatMap((s) => s.keys));
  assert.equal(all.length, kcJson.keycodes.length, '모든 키코드가 어느 분류엔가 들어간다');
});

test('배열: 7u는 70키(SW71 없음), 6.25u는 71키', () => {
  const v7 = visibleKeys(layout.keys, { bottom: '7u', caps: '1.75u' });
  const v6 = visibleKeys(layout.keys, { bottom: '6.25u', caps: '1.75u' });
  assert.equal(v7.length, 70);
  assert.equal(v6.length, 71);
  assert.deepEqual(unusedIndexes(layout.keys, { bottom: '7u', caps: '1.75u' }), [70]);
  assert.equal(new Set(v6.map((k) => k.fw_index)).size, 71);
  const space = v7.find((k) => k.ref === 'MX64');
  assert.equal(space.w, 7);
});

test('배열 행 폭이 맞는다 (주 블록 15u)', () => {
  for (const bottom of ['7u', '6.25u']) {
    const v = visibleKeys(layout.keys, { bottom, caps: '1.75u' });
    for (const y of [0.5, 1.5, 2.5, 3.5, 4.5]) {
      const row = v.filter((k) => k.cy_u === y && k.cx_u < 15);
      const right = Math.max(...row.map((k) => k.cx_u + k.w / 2));
      const left = Math.min(...row.map((k) => k.cx_u - k.w / 2));
      assert.equal(left, 0, `${bottom} 행 ${y} 왼쪽`);
      assert.equal(right, 15, `${bottom} 행 ${y} 오른쪽`);
    }
  }
});

test('KLE Raw data 읽기와 PCB 키 짝짓기', () => {
  const raw = '["Esc","1","2"],\n[{w:1.5},"Tab","Q"]';
  const rows = parseKleText(raw);
  assert.equal(rows.length, 2);
  const keys = parseKle(rows);
  assert.equal(keys[3].w, 1.5);
  assert.equal(keys[3].cx, 0.75);
  const m = matchKle(keys, layout.keys);
  assert.equal(m.matched, 5);
  assert.equal(m.widths.MX18, 1.5);
});

test('KLE 다운로드 JSON(메타데이터 포함)도 읽는다', () => {
  const rows = parseKleText('[{"name":"H70"},["Esc"],[{"w":2},"Back"]]');
  assert.equal(rows.length, 2);
});
