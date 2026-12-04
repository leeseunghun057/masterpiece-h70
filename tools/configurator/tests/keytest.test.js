import { test } from 'node:test';
import assert from 'node:assert/strict';
import { readFileSync } from 'node:fs';
import { CODE_TO_KC, matchKc, emittedKc, parseSwitches, encodeSwitches } from '../src/keytest.js';
import { MockDevice } from '../src/mock-device.js';
import { H70, ProtocolError } from '../src/device.js';

const json = (p) => JSON.parse(readFileSync(new URL(p, import.meta.url), 'utf8'));
const defaults = json('../data/default-keymap.json').keymap;
const kcJson = json('../data/h70-keycodes.json');

test('브라우저 키 코드 표가 펌웨어 키코드 값과 같다', () => {
  const byName = Object.fromEntries(kcJson.keycodes.map((k) => [k.name, k.value]));
  const pairs = {
    KeyA: 'KC_A', KeyZ: 'KC_Z', Digit1: 'KC_1', Digit0: 'KC_0', Enter: 'KC_ENT', Escape: 'KC_ESC',
    Backquote: 'KC_GRAVE', F1: 'KC_F1', F12: 'KC_F12', F13: 'KC_F13', F24: 'KC_F24', Insert: 'KC_INS',
    ArrowUp: 'KC_UP', Numpad0: 'KC_P0', Numpad9: 'KC_P9', NumpadEqual: 'KC_PEQL', Lang1: 'KC_LANG1',
    ControlLeft: 'KC_LCTL', MetaRight: 'KC_RGUI', AltRight: 'KC_RALT', ContextMenu: 'KC_APP', IntlBackslash: 'KC_NUBS',
    AudioVolumeMute: 'KC_MUTE', MediaTrackNext: 'KC_MNXT', BrowserForward: 'KC_WFWD', LaunchApp2: 'KC_CALC',
  };
  for (const [code, name] of Object.entries(pairs)) assert.equal(CODE_TO_KC[code], byName[name], `${code} ↔ ${name}`);
});

test('홀드탭은 짧게 누른 키로 나간다', () => {
  assert.equal(emittedKc(30030), 30);
  assert.equal(emittedKc(50230), 230);
  assert.equal(emittedKc(41), 41);
});

test('키 입력 → 스위치 찾기: 레이어 0 우선, 없으면 레이어 1', () => {
  assert.deepEqual(matchKc(defaults, CODE_TO_KC.Escape), { layer: 0, indexes: [0] });
  assert.deepEqual(matchKc(defaults, CODE_TO_KC.Digit1), { layer: 0, indexes: [1] }); // 홀드탭 30030
  assert.deepEqual(matchKc(defaults, CODE_TO_KC.AltRight), { layer: 0, indexes: [34, 64] }); // Fn 홀드탭 + RAlt
  assert.deepEqual(matchKc(defaults, CODE_TO_KC.F1), { layer: 1, indexes: [1] });
  assert.deepEqual(matchKc(defaults, CODE_TO_KC.AltRight, new Set([64])), { layer: 0, indexes: [64] });
  assert.deepEqual(matchKc(defaults, 0x68), { layer: -1, indexes: [] });
});

test('스위치 비트맵 왕복', () => {
  const d = encodeSwitches(new Set([0, 7, 8, 70]), new Set([0, 7, 8, 9, 70]), 1);
  assert.equal(d.length, 19);
  assert.deepEqual(parseSwitches(d), { down: [0, 7, 8, 70], pressed: [0, 7, 8, 9, 70], layer: 1 });
});

test('mock GET_SWITCHES: 누름 흉내와 Fn 레이어', async () => {
  const mock = new MockDevice({ defaultKeymap: defaults });
  const dev = new H70(mock);
  await dev.open();
  assert.deepEqual(await dev.getSwitches(), { down: [], pressed: [], layer: 0 });
  mock.simulateSwitch(70, true); // SW71 = KC_FN1
  mock.simulateSwitch(21, true);
  assert.deepEqual(await dev.getSwitches(), { down: [21, 70], pressed: [21, 70], layer: 1 });
  mock.simulateSwitch(70, false);
  assert.deepEqual(await dev.getSwitches(), { down: [21], pressed: [21], layer: 0 });
  // 읽기 사이에 눌렀다 뗀 키도 한 번은 잡힌다
  mock.simulateSwitch(5, true);
  mock.simulateSwitch(5, false);
  assert.deepEqual(await dev.getSwitches(), { down: [21], pressed: [5, 21], layer: 0 });
  assert.deepEqual(await dev.getSwitches(), { down: [21], pressed: [21], layer: 0 });
});

test('15:47 빌드 전 펌웨어(stage2)는 GET_SWITCHES를 모른다', async () => {
  const dev = new H70(new MockDevice({ defaultKeymap: defaults, firmware: 'stage2' }));
  await dev.open();
  await assert.rejects(dev.getSwitches(), (e) => e instanceof ProtocolError && e.status === 1);
});
