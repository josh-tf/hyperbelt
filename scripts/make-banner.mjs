// The README / ficsit.app banner, the 1024px logo and the listing's two line-ups (docs/media), from scripts/make-media.py's renders.
// Run: node scripts/make-banner.mjs   (see brand.mjs for what it needs)
import {banner, draw, lineup, logo} from './brand.mjs';
const belt = t => `docs/media/render-hyperbelt-mk${t}.png`, lift = t => `docs/media/render-hyperlift-mk${t}.png`;
const floor = '#8FB4F5', ink = '#0F2F8F';
const TIERS = [['Mk.1', '2,400'], ['Mk.2', '10,000'], ['Mk.3', '30,000'], ['Mk.4', '60,000'], ['Mk.5', '90,000'], ['Mk.6', '120,000'], ['Flux', 'up to 240,000']];
await draw({
  'banner.png': banner({name: 'Hyperbelt', tagline: 'Faster belts and lifts in seven additional tiers', floor, ink,
    models: [[lift(3), 134, 40, 40], [lift(6), 166, 24, 40], [belt(6), 0, 44, 92, 'flat'], [belt(4), 20, 29, 92, 'flat'], [belt(3), 40, 14.5, 92, 'flat'], [belt(1), 60, 0, 92, 'flat']]}),
  'logo.png': logo([[lift(6), 76, 22, 36], [belt(6), 0, 26, 78, 'flat'], [belt(3), 16, 13, 78, 'flat'], [belt(1), 32, 0, 78, 'flat']]),
  'lineup-belts.png': lineup(ink, TIERS.map(([tier, speed], i) => [belt(i + 1), tier, `${speed} / min`, {kind: 'flat'}]), {columns: 4, picture: 130}),
  'lineup-lifts.png': lineup(ink, TIERS.map(([tier, speed], i) => [lift(i + 1), tier, `${speed} / min`, {cell: i < 6 ? 92 : 130, width: 84}]), {columns: 7, picture: 230}),
});
