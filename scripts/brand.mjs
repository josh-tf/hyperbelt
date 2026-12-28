// The look shared by the Hyper mods' banners, logos and line-ups: white wall, coloured floor, Big Shoulders lettering, soft shadows.
// The same file is in every mod's repo; make-banner.mjs uses it. Needs ImageMagick and Playwright's Chromium (PLAYWRIGHT, CHROME).
import {execFileSync} from 'node:child_process';
import {readFileSync} from 'node:fs';
const env = process.env, root = new URL('../', import.meta.url).pathname;
const {chromium} = await import(env.PLAYWRIGHT ?? 'playwright');
const media = root + 'docs/media/';

// A picture (path from the repo's root) cut to the edges of what is solid in it: its data URL, its shape (height / width), and x0..x1, the part of its
// width that stands on the floor, which is the columns whose lowest pixel is near the bottom.
const cache = {};
export const load = f => cache[f] ??= (() => {
  const edges = execFileSync('magick', [root + f, '-alpha', 'extract', '-threshold', '50%', '-format', '%@', 'info:']).toString();
  const b = execFileSync('magick', [root + f, '-crop', edges, '+repage', '-resize', '1000x1000>', 'png:-'], {maxBuffer: 1e8});
  const w = b.readUInt32BE(16), h = b.readUInt32BE(20);
  const a = execFileSync('magick', ['png:-', '-alpha', 'extract', '-depth', '8', 'gray:-'], {input: b, maxBuffer: 1e8});
  let x0 = w, x1 = 0;
  for (let x = 0; x < w; x++) {
    let y = h - 1;
    while (y >= 0 && a[y * w + x] < 128) y--;
    if (y >= 0 && h - 1 - y < w * .3) { x0 = Math.min(x0, x); x1 = Math.max(x1, x); }
  }
  return {url: `data:image/png;base64,${b.toString('base64')}`, shape: h / w, x0: x0 / w, x1: x1 / w};
})();

// An oval as wide as the base and half as deep (the camera's angle); 'near' is closer in, for white pages;
// 'flat' things cast their own outline, 'air' ones nothing.
function shadow([f, , , , kind], X, Y, w) {
  const m = load(f);
  if (kind === 'air') return '';
  const drop = w * Math.min(1, 2 * m.shape);
  if (kind === 'flat') return `<img class=p src="${m.url}" style="left:${X}px;bottom:${Y - drop * .035}px;width:${w}px;filter:brightness(0) blur(${drop * .022}px)">`;
  const base = (m.x1 - m.x0) * w, [wide, deep, up] = kind === 'near' ? [1.1, .4, .14] : [1.22, .62, .23], W = base * wide, H = base * deep;
  return `<div class=p style="left:${X + (m.x0 + m.x1) / 2 * w - W / 2}px;bottom:${Y + base * up - H / 2}px;width:${W}px;height:${H}px;background:radial-gradient(closest-side,#000 62%,rgba(0,0,0,.55) 80%,transparent)"></div>`;
}
// Models as one group, scaled into the box and centred across it. Each is [file, left, bottom, width, kind], in any unit, back to
// front. floor: its height in px; shadows stay on it. lift: how far a low group may move up towards the middle.
// spill: how far below the box shadows may reach. right: to the box's right edge, not its middle.
export function group(models, {left, bottom, width, height, floor, lift = 0, spill = 0, right = false}) {
  const x0 = Math.min(...models.map(m => m[1])), x1 = Math.max(...models.map(m => m[1] + m[3]));
  const y0 = Math.min(...models.map(m => m[2])), y1 = Math.max(...models.map(m => m[2] + m[3] * load(m[0]).shape));
  const s = Math.min(width / (x1 - x0), height / (y1 - y0));
  const l = left + (width - (x1 - x0) * s) / (right ? 1 : 2), b = bottom + Math.min(lift, (height - (y1 - y0) * s) / 2);
  const at = models.map(m => [m, l + (m[1] - x0) * s, b + (m[2] - y0) * s, m[3] * s]);
  return `<div class=p style="left:0;right:0;bottom:${-spill}px;height:${floor + spill}px;overflow-y:clip;opacity:.25">${at.map(([m, X, Y, w]) => shadow(m, X, Y + spill, w)).join('')}</div>`
    + at.map(([m, X, Y, w]) => `<img class=p src="${load(m[0]).url}" style="left:${X}px;bottom:${Y}px;width:${w}px">`).join('');
}
export const room = (floorColour, floor, body, radius = 0) => `<div style="position:relative;height:100%;overflow:hidden;border-radius:${radius}px;background:linear-gradient(to top,${floorColour} ${floor}px,#fff ${floor}px)">${body}<div class=p style="inset:0;border:2px solid #D3DADE;border-radius:${radius}px"></div></div>`;
// Plain white, for the line-ups inside a page.
export const plain = body => `<div style="position:relative;height:100%;background:#fff">${body}</div>`;
export const text = (style, words) => `<div class=p style="white-space:nowrap;${style}">${words}</div>`;

// The two pictures every mod has: [width, height, body, scale]. The banner's margins are 80 on both sides. modelsLeft: where the banner's models start, further right for a long name.
export const banner = ({name, tagline, floor, ink, models, modelsLeft = 900}) => [1600, 400, room(floor, 160,
  group(models, {left: modelsLeft, bottom: 28, width: 1520 - modelsLeft, height: 344, floor: 160, right: true})
  + text(`left:80px;top:66px;font:850 132px/1 Brand;letter-spacing:-.015em;color:${ink}`, name)
  + text(`left:82px;bottom:57px;font:650 38px/1.2 Brand;color:${ink}`, tagline)), 2];
export const logo = models => [400, 400, room('#E9EDEF', 184, group(models, {left: 28, bottom: 42, width: 344, height: 326, floor: 184, lift: 26}), 48), 2.56];

// A plain white page of labelled models, in rows. Each card is [file or files, name, notes, {width, cell, kind}]: width is the most the
// picture may take, picture how high it may be. Pages are 860 wide, with the same margins and gaps, and as high as they need.
const PAGE = 860, MARGIN = 28, GAP = 20;
export const page = body => [PAGE, null, plain(`<div style="padding:${MARGIN}px;display:flex;flex-direction:column;gap:32px">${body}</div>`)];
export const row = cells => `<div style="display:flex;justify-content:center;gap:${GAP}px">${cells.join('')}</div>`;
export const cellWidth = columns => (PAGE - 2 * MARGIN - (columns - 1) * GAP) / columns;
export const card = (ink, width, picture, title, notes, {name = 22, note = 16} = {}) => `<div class=card style="width:${width}px;text-align:center;color:${ink}">${picture}
  <div style="font:850 ${name}px/1.15 Brand;white-space:nowrap;margin-top:18px">${title}</div>${[notes].flat().map(n => `<div style="font:650 ${note}px/1.3 Brand;margin-top:2px;text-wrap:balance">${n}</div>`).join('')}</div>`;
export function lineup(ink, cards, {columns, picture, ...sizes}) {
  const rows = [];
  for (let i = 0; i < cards.length; i += columns) rows.push(cards.slice(i, i + columns).map(([files, title, notes, own = {}]) => {
    const cell = own.cell ?? cellWidth(columns), list = [files].flat(), span = 1 + (list.length - 1) * 1.06;
    const shape = Math.max(...list.map(f => load(f).shape)) / span, width = Math.min(own.width ?? cell - 12, picture / shape);
    return {cell, title, notes, width, height: width * shape, models: list.map((f, k) => [f, k * 1.06, 0, 1, own.kind ?? 'near'])};
  }));
  return page(rows.map(cards => {
    const height = Math.max(...cards.map(c => c.height));
    return row(cards.map(c => card(ink, c.cell, `<div style="position:relative;height:${height}px">${group(c.models, {left: (c.cell - c.width) / 2, bottom: 0, width: c.width, height: c.height, floor: height, spill: 30})}</div>`, c.title, c.notes, sizes)));
  }).join(''));
}

// A page without a height gets what its content needs. more: css rules, for pages that draw a game window.
export async function draw(pages, more = '') {
  const font = readFileSync(root + 'assets/vendor/BigShoulders/BigShoulders.ttf').toString('base64');
  const css = `@font-face{font-family:Brand;src:url(data:font/ttf;base64,${font});font-weight:100 900}*{box-sizing:border-box;margin:0}body{overflow:hidden;background:transparent}.p{position:absolute}${more}`;
  const browser = await chromium.launch(env.CHROME ? {executablePath: env.CHROME} : {});
  await Promise.all(Object.entries(pages).map(async ([name, [width, height, body, scale = 2]]) => {
    const page = await browser.newPage({viewport: {width, height: height ?? 100}, deviceScaleFactor: scale});
    await page.setContent(`<!doctype html><style>${css}body{width:${width}px;height:${height ? height + 'px' : 'auto'}}</style>${body}`);
    await page.evaluate(() => document.fonts.ready);
    if (!height) await page.setViewportSize({width, height: Math.floor(await page.evaluate(() => document.body.getBoundingClientRect().height))});
    const wide = await page.evaluate(() => [...document.querySelectorAll('.card > div:not(:first-child)')].filter(d => d.scrollWidth > d.clientWidth + 1).map(d => d.innerText));
    if (wide.length) console.warn(`${name}: too wide for its space: ${wide.join(', ')}`);
    await page.screenshot({path: media + name, omitBackground: true});
  }));
  await browser.close();
  console.log(Object.keys(pages).join(', '), 'written to', media);
}
