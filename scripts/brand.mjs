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

// An oval as wide as the base and half as deep (the camera's angle); 'flat' things cast their own outline, 'air' ones nothing.
function shadow([f, , , , kind], X, Y, w) {
  const m = load(f);
  if (kind === 'air') return '';
  if (kind === 'flat') return `<img class=p src="${m.url}" style="left:${X}px;bottom:${Y - w * .035}px;width:${w}px;filter:brightness(0) blur(${w * .022}px)">`;
  const base = (m.x1 - m.x0) * w, W = base * 1.22, H = base * .62;
  return `<div class=p style="left:${X + (m.x0 + m.x1) / 2 * w - W / 2}px;bottom:${Y + base * .23 - H / 2}px;width:${W}px;height:${H}px;background:radial-gradient(closest-side,#000 62%,rgba(0,0,0,.55) 80%,transparent)"></div>`;
}
// Models as one group, scaled into the box and centred across it. Each is [file, left, bottom, width, kind], in any unit, back to
// front. floor: its height in px; shadows stay on it. lift: how far a low group may move up towards the middle.
export function group(models, {left, bottom, width, height, floor, lift = 0}) {
  const x0 = Math.min(...models.map(m => m[1])), x1 = Math.max(...models.map(m => m[1] + m[3]));
  const y0 = Math.min(...models.map(m => m[2])), y1 = Math.max(...models.map(m => m[2] + m[3] * load(m[0]).shape));
  const s = Math.min(width / (x1 - x0), height / (y1 - y0));
  const l = left + (width - (x1 - x0) * s) / 2, b = bottom + Math.min(lift, (height - (y1 - y0) * s) / 2);
  const at = models.map(m => [m, l + (m[1] - x0) * s, b + (m[2] - y0) * s, m[3] * s]);
  return `<div class=p style="left:0;right:0;bottom:0;height:${floor}px;overflow-y:clip;opacity:.25">${at.map(a => shadow(...a)).join('')}</div>`
    + at.map(([m, X, Y, w]) => `<img class=p src="${load(m[0]).url}" style="left:${X}px;bottom:${Y}px;width:${w}px">`).join('');
}
export const room = (floorColour, floor, body, radius = 0) => `<div style="position:relative;height:100%;overflow:hidden;border-radius:${radius}px;background:linear-gradient(to top,${floorColour} ${floor}px,#fff ${floor}px)">${body}<div class=p style="inset:0;border:2px solid #D3DADE;border-radius:${radius}px"></div></div>`;
// Plain white, for the line-ups inside a page.
export const plain = body => `<div style="position:relative;height:100%;background:#fff">${body}</div>`;
export const text = (style, words) => `<div class=p style="white-space:nowrap;${style}">${words}</div>`;

// The two pictures every mod has: [width, height, body, scale]. modelsLeft: where the banner's models start, further right for a long name.
export const banner = ({name, tagline, floor, ink, models, modelsLeft = 930}) => [1600, 400, room(floor, 160,
  group(models, {left: modelsLeft, bottom: 26, width: 1550 - modelsLeft, height: 350, floor: 160})
  + text(`left:80px;top:66px;font:850 132px/1 Brand;letter-spacing:-.015em;color:${ink}`, name)
  + text(`left:84px;bottom:57px;font:650 38px/1.2 Brand;color:${ink}`, tagline)), 2];
export const logo = models => [400, 400, room('#E9EDEF', 184, group(models, {left: 28, bottom: 42, width: 344, height: 326, floor: 184, lift: 26}), 48), 2.56];

// Labelled models on plain white. Each card is [file, name, notes, {width, cell, kind}]; width is the most the picture may take,
// and picture how high it may be. Sizes suit an 860px page.
export const lineup = (ink, cards, {cell, picture, name = 23, note = 16}) => plain(`<div style="height:100%;display:flex;flex-wrap:wrap;align-items:flex-end;align-content:space-evenly;justify-content:center;gap:0 14px;padding:6px 8px">${cards.map(([file, title, notes, own = {}]) => {
  const w = own.cell ?? cell, width = own.width ?? w - 24, height = Math.min(picture, width * load(file).shape);
  return `<div class=card style="width:${w}px;text-align:center;white-space:nowrap;color:${ink}"><div style="position:relative;height:${height + 16}px">${group([[file, 0, 0, 1, own.kind]], {left: (w - width) / 2, bottom: 16, width, height, floor: height})}</div>
    <div style="font:850 ${name}px/1.15 Brand">${title}</div>${[notes].flat().map(n => `<div style="font:650 ${note}px/1.3 Brand">${n}</div>`).join('')}</div>`;
}).join('')}</div>`);

// css: more rules, for pages that draw a game window.
export async function draw(pages, more = '') {
  const font = readFileSync(root + 'assets/vendor/BigShoulders/BigShoulders.ttf').toString('base64');
  const css = `@font-face{font-family:Brand;src:url(data:font/ttf;base64,${font});font-weight:100 900}*{box-sizing:border-box;margin:0}body{overflow:hidden;background:transparent}.p{position:absolute}${more}`;
  const browser = await chromium.launch(env.CHROME ? {executablePath: env.CHROME} : {});
  await Promise.all(Object.entries(pages).map(async ([name, [width, height, body, scale = 2]]) => {
    const page = await browser.newPage({viewport: {width, height}, deviceScaleFactor: scale});
    await page.setContent(`<style>${css}body{width:${width}px;height:${height}px}</style>${body}`);
    await page.evaluate(() => document.fonts.ready);
    const wide = await page.evaluate(() => [...document.querySelectorAll('.card')].filter(c => c.scrollWidth > c.clientWidth + 14).map(c => c.innerText.trim().split('\n')[0]));
    if (wide.length) console.warn(`${name}: too wide for its space: ${wide.join(', ')}`);
    await page.screenshot({path: media + name, omitBackground: true});
  }));
  await browser.close();
  console.log(Object.keys(pages).join(', '), 'written to', media);
}
