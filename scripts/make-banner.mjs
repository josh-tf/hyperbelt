// The README / ficsit.app banner and the 512px logo (docs/media), composed from scripts/make-media.py's renders.
// Run: node scripts/make-banner.mjs   (needs Playwright's Chromium; OpenSans Bold from FONT)
import {readFile} from 'node:fs/promises';
const env = process.env;
const {chromium} = await import(env.PLAYWRIGHT ?? '/home/dev/.claude/skills/playwright-skill/node_modules/playwright/index.mjs');
const FONT = env.FONT ?? new URL('../../teleportlogistics/assets/vendor/OpenSans/OpenSans-Bold.ttf', import.meta.url).pathname;
const media = new URL('../docs/media/', import.meta.url).pathname;
const b64 = async p => (await readFile(p)).toString('base64');
const img = async n => `data:image/png;base64,${await b64(media + `render-${n}.png`)}`;
const face = await b64(FONT);
const LIFTS = []; for (let t = 1; t <= 7; t++) LIFTS.push(await img('hyperlift-mk' + t));
const [L1, L6, L7] = [LIFTS[0], LIFTS[5], LIFTS[6]];
const RUNS = await img('hyperbelt-runs');
const BELTS = []; for (let t = 1; t <= 7; t++) BELTS.push(await img('hyperbelt-mk' + t));
// Tier light colours, Mk.1 to Flux (make-icons.py TIER_LIGHTS)
const colours = ['#28d7ff', '#ffaa1e', '#ff32c8', '#46ff5a', '#ff3c2d', '#965aff', '#ffffff'], rainbow = colours.join(',');
const TIERS = [['Mk.1', '2,400'], ['Mk.2', '10,000'], ['Mk.3', '30,000'], ['Mk.4', '60,000'], ['Mk.5', '90,000'], ['Mk.6', '120,000'], ['Flux', 'up to 240,000']];
const css = `@font-face{font-family:Plate;src:url(data:font/ttf;base64,${face});font-weight:700}
*{box-sizing:border-box}body{margin:0;overflow:hidden;font-family:Arial,sans-serif;
background:#1a2733;background-image:linear-gradient(rgba(255,255,255,.06) 1px,transparent 1px),linear-gradient(90deg,rgba(255,255,255,.06) 1px,transparent 1px),linear-gradient(rgba(255,255,255,.025) 1px,transparent 1px),linear-gradient(90deg,rgba(255,255,255,.025) 1px,transparent 1px);background-size:100px 100px,100px 100px,20px 20px,20px 20px}
img{filter:drop-shadow(0 14px 18px rgba(0,0,0,.45))}.t{font:700 74px/1 Plate;color:#f2f4f6;text-shadow:0 4px 10px #0009}`;
const pages = {
  'banner.png': [1600, 400, `<div style="display:flex;align-items:center;justify-content:space-between;height:100%;padding:0 60px 0 90px">
    <div><div style="font:700 14px Plate;letter-spacing:.3em;color:#7f97aa;margin-bottom:18px">SCHEMATIC // LOGISTICS</div>
      <div style="font:700 88px/1 Plate;letter-spacing:.055em;color:#f2f4f6">HYPERBELT</div>
      <div style="white-space:nowrap;font-size:26px;color:#c9d6e0;margin-top:20px">Six tiers and the Flux. Up to 240,000 items a minute.</div>
      <div style="height:6px;width:340px;margin-top:22px;border-radius:3px;background:linear-gradient(90deg,${rainbow})"></div></div>
    <div style="display:flex;align-items:center;gap:30px"><img src="${RUNS}" style="height:300px">
      <div style="display:flex;align-items:center">${[L1, L6, L7].map(l => `<img src="${l}" style="height:265px;margin:0 -12px">`).join('')}</div></div></div>`],
  // Listing graphics: every belt and every lift, labelled with its default speed.
  'lineup-belts.png': [860, 470, `<div style="height:100%;display:flex;flex-wrap:wrap;align-content:center;justify-content:center;gap:10px 18px;padding:0 30px">
    ${BELTS.map((b, i) => `<div style="width:180px;text-align:center"><img src="${b}" style="width:170px"><div style="font:700 17px Plate;color:${colours[i]};margin-top:4px">${TIERS[i][0]}</div><div style="font:700 13px Plate;color:#9fb3c3">${TIERS[i][1]} / min</div></div>`).join('')}</div>`],
  'lineup-lifts.png': [860, 330, `<div style="height:100%;display:flex;align-items:flex-end;justify-content:center;gap:4px;padding-bottom:22px">
    ${LIFTS.map((l, i) => `<div style="text-align:center"><img src="${l}" style="height:230px"><div style="font:700 17px Plate;color:${colours[i]};margin-top:6px">${TIERS[i][0]}</div><div style="font:700 13px Plate;color:#9fb3c3">${TIERS[i][1]} / min</div></div>`).join('')}</div>`],
  'logo.png': [512, 512, `<div style="height:100%;display:flex;flex-direction:column;align-items:center;justify-content:space-between;padding:22px 0 26px">
    <div class=t>HYPERBELT</div>
    <div style="display:flex;align-items:center"><img src="${L7}" style="height:290px;margin-right:-60px;position:relative;z-index:1"><img src="${RUNS}" style="width:340px"></div>
    <div class=t style="font-size:62px">UP TO 240k IPM!</div></div>`],
};
const browser = await chromium.launch(env.CHROME ? {executablePath: env.CHROME} : {});
for (const [name, [w, h, body]] of Object.entries(pages)) {
  const page = await browser.newPage({viewport: {width: w, height: h}, deviceScaleFactor: 2});
  await page.setContent(`<style>${css}body{width:${w}px;height:${h}px}</style>${body}`);
  await page.evaluate(() => document.fonts.ready);
  await page.screenshot({path: media + name});
  await page.close();
}
await browser.close();
console.log('banner.png and logo.png written to', media);
