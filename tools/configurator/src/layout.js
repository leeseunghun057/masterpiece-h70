// 키 배열: <보드>-layout.json(키 중심) + 키캡 폭·높이 + 배열 선택(H70: 7u/6.25u, Caps)
// H70은 키캡 폭이 PCB 자료에 없어서(w_u: null) 키 중심 간격으로 추정한 기본값을 두고, 편집이나 KLE로 덮어쓴다.
// H22는 w_u·h_u가 들어 있다(MX6·MX15 세로 2u, MX21 가로 2u).

// 중심 좌표에서 추정한 기본 폭 (u). 적지 않은 키는 1u.
export const DEFAULT_WIDTHS = {
  MX14: 2, MX18: 1.5, MX31: 1.5, MX35: 1.75, MX80: 1.25, MX47: 2.25,
  MX48: 2.25, MX59: 2.75,
  MX61: 1.5, MX62: 1, MX63: 1.5, MX64: 7, MX65: 1.5, MX66: 1, MX67: 1.5,
  MX71: 1.25, MX72: 1.25, MX73: 1.25, MX74: 6.25, MX75: 1.25, MX76: 1.25, MX81: 1.25, MX77: 1.25,
};

export const BOTTOM_6_25 = ['MX71', 'MX72', 'MX73', 'MX74', 'MX75', 'MX76', 'MX81', 'MX77'];
export const CAPS_ALT = 'MX80';

/**
 * 고른 배열에서 보이는 키만 돌려준다.
 * @param {object[]} keys  layout.json keys
 * @param {{bottom:'7u'|'6.25u', caps:'1.75u'|'1.25u'}} variant
 * @param {Record<string,number>} widths  ref → 폭(u), DEFAULT_WIDTHS 위에 덮어쓴 값
 */
export function visibleKeys(keys, variant, widths = {}) {
  const bottomAlt = variant.bottom === '6.25u';
  const capsAlt = variant.caps === '1.25u';
  // 대체 풋프린트가 있는 SW (같은 fw_index를 공유)
  const altIdx = new Set(keys.filter((k) => k.alternate).map((k) => k.fw_index));
  return keys
    .filter((k) => {
      const isBottom = k.cy_u === 4.5 && altIdx.has(k.fw_index);
      const isCaps = k.fw_index === keys.find((x) => x.ref === CAPS_ALT)?.fw_index;
      if (isBottom) return k.alternate === bottomAlt;
      if (isCaps) return k.alternate === capsAlt;
      return !k.alternate;
    })
    .map((k) => ({ ...k, w: widths[k.ref] ?? k.w_u ?? DEFAULT_WIDTHS[k.ref] ?? 1, h: k.h_u ?? 1 }));
}

/** 그린 키들이 차지하는 범위(u). 왼쪽·위는 0부터 잰다 */
export function plateExtent(keys) {
  if (!keys.length) return { w: 0, h: 0 };
  return {
    w: Math.max(...keys.map((k) => k.cx_u + k.w / 2)),
    h: Math.max(...keys.map((k) => k.cy_u + k.h / 2)),
  };
}

/** 7u 배열에는 fw_index 70(SW71, MX75)이 없다 */
export function unusedIndexes(keys, variant) {
  const vis = new Set(visibleKeys(keys, variant).map((k) => k.fw_index));
  const all = new Set(keys.map((k) => k.fw_index));
  return [...all].filter((i) => !vis.has(i));
}

/**
 * KLE(keyboard-layout-editor.com) raw JSON을 읽어 키마다 중심과 폭을 구한다.
 * 첫 항목이 객체면 메타데이터로 건너뛴다. 회전은 지원하지 않는다.
 * @returns {{cx:number, cy:number, w:number, h:number, label:string}[]}
 */
export function parseKle(json) {
  const rows = typeof json === 'string' ? parseKleText(json) : json;
  const out = [];
  let y = 0;
  for (const row of rows) {
    if (!Array.isArray(row)) continue;
    let x = 0;
    let w = 1, h = 1;
    for (const item of row) {
      if (typeof item === 'object' && item !== null) {
        if (item.x) x += item.x;
        if (item.y) y += item.y;
        if (item.w) w = item.w;
        if (item.h) h = item.h;
        continue;
      }
      out.push({ cx: x + w / 2, cy: y + h / 2, w, h, label: String(item).split('\n')[0] });
      x += w;
      w = 1; h = 1;
    }
    y += 1;
  }
  return out;
}

/** KLE "Raw data"는 바깥 대괄호가 없는 JSON5 비슷한 글이라 정리해서 읽는다 */
export function parseKleText(text) {
  // 따옴표 없는 속성 이름(w:1.5)을 JSON 키로
  const t = text.trim().replace(/([{,]\s*)([a-zA-Z_]\w*)\s*:/g, '$1"$2":');
  let parsed;
  try {
    parsed = JSON.parse(t);
  } catch {
    parsed = JSON.parse(`[${t}]`); // Raw data: 바깥 대괄호가 없다
  }
  if (!Array.isArray(parsed)) throw new Error('KLE 배열이 아닙니다');
  // 한 줄짜리 Raw data(["a","b"])는 행 하나로
  if (parsed.some((x) => typeof x === 'string')) parsed = [parsed];
  return parsed.filter(Array.isArray);
}

/**
 * KLE 키를 PCB 키 중심에 맞춰 폭을 얻는다. 가장 가까운 중심이 tol(u) 안이면 짝을 짓는다.
 * KLE 배열 전체가 PCB와 어긋나 있을 수 있어, 왼쪽 위 키끼리 맞춰 이동량을 먼저 구한다.
 * @returns {{widths:Record<string,number>, matched:number, total:number}}
 */
export function matchKle(kleKeys, pcbKeys, tol = 0.3) {
  if (!kleKeys.length) return { widths: {}, matched: 0, total: 0 };
  const minBy = (arr, fx, fy) => arr.reduce((a, b) => (fy(b) < fy(a) || (fy(b) === fy(a) && fx(b) < fx(a)) ? b : a));
  const k0 = minBy(kleKeys, (k) => k.cx - k.w / 2, (k) => k.cy);
  const p0 = minBy(pcbKeys, (k) => k.cx_u, (k) => k.cy_u);
  const dx = p0.cx_u - k0.cx;
  const dy = p0.cy_u - k0.cy;
  const widths = {};
  let matched = 0;
  for (const k of kleKeys) {
    const cx = k.cx + dx, cy = k.cy + dy;
    let best = null, bd = Infinity;
    for (const p of pcbKeys) {
      const d = Math.hypot(p.cx_u - cx, p.cy_u - cy);
      if (d < bd) { bd = d; best = p; }
    }
    if (best && bd <= tol) {
      widths[best.ref] = k.w;
      matched++;
    }
  }
  return { widths, matched, total: kleKeys.length };
}
