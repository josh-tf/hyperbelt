// The README / ficsit.app banner, the 1024px logo and the listing's two line-ups (docs/media), from scripts/make-media.py's renders.
// Run: node scripts/make-banner.mjs   (see brand.mjs for what it needs)
import {banner, draw, group, logo, room, text} from './brand.mjs';
const belt = t => `docs/media/render-hyperbelt-mk${t}.png`, lift = t => `docs/media/render-hyperlift-mk${t}.png`;
const floor = '#8FB4F5', ink = '#0F2F8F';
const TIERS = [['Mk.1', '2,400'], ['Mk.2', '10,000'], ['Mk.3', '30,000'], ['Mk.4', '60,000'], ['Mk.5', '90,000'], ['Mk.6', '120,000'], ['Flux', 'up to 240,000']];
const label = ([tier, speed], x, bottom, w, size = 18) => text(`left:${x}px;width:${w}px;bottom:${bottom}px;text-align:center;font:850 27px/1 Brand;color:${ink}`, tier)
  + text(`left:${x}px;width:${w}px;bottom:${bottom - 23}px;text-align:center;font:650 ${size}px/1 Brand;color:${ink}`, `${speed} / min`);
// Four belts above three, each row on its own strip of floor.
const beltRow = (first, count) => `<div style="height:235px">${room(floor, 118, TIERS.slice(first, first + count).map((t, i) => {
  const w = 860 / count, x = i * w;
  return group([[belt(first + i + 1), 0, 0, 1, 'flat']], {left: x + (w - 205) / 2, bottom: 70, width: 205, height: 150, floor: 118}) + label(t, x, 38, w);
}).join(''))}</div>`;
await draw({
  'banner.png': banner({name: 'Hyperbelt', tagline: 'Faster belts and lifts in seven additional tiers', floor, ink,
    models: [[lift(3), 134, 40, 40], [lift(6), 166, 24, 40], [belt(6), 0, 44, 92, 'flat'], [belt(4), 20, 29, 92, 'flat'], [belt(3), 40, 14.5, 92, 'flat'], [belt(1), 60, 0, 92, 'flat']]}),
  'logo.png': logo([[lift(6), 76, 22, 36], [belt(6), 0, 26, 78, 'flat'], [belt(3), 16, 13, 78, 'flat'], [belt(1), 32, 0, 78, 'flat']]),
  'lineup-belts.png': [860, 470, beltRow(0, 4) + beltRow(4, 3)],
  'lineup-lifts.png': [860, 330, room(floor, 118, TIERS.map((t, i) => {
    const w = 836 / 7, x = 12 + i * w;
    return group([[lift(i + 1), 0, 0, 1]], {left: x, bottom: 74, width: w, height: 236, floor: 118}) + label(t, x, 38, w, 15.5);
  }).join(''))],
});
