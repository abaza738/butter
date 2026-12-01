// Renders a landing line written by the C++ record writer and checks the panel's
// HTML/SVG strings. Usage: node tools/check-render.js <file with the json line>
const assert = require('assert');
const fs = require('fs');
const R = require('../package/abaza738-ingamepanels-butter/html_ui/InGamePanels/Butter/render.js');

const line = fs.readFileSync(process.argv[2], 'utf8').split(/\r?\n/)[0];
const l = R.parse(line + '\0'); // CommBus may append a NUL

const w = R.worst(l);
assert.strictEqual(w.g, 1.18);
assert.strictEqual(w.bounces, 0);
assert.strictEqual(R.when(l), '27 Nov 2026 18:42Z');
assert.strictEqual(R.place(l), 'LOWI 09L');

const fig = R.figures(l);
assert(fig.includes('Headwind</span><span>9 kt'), fig);
assert(fig.includes('5 kt from left'), fig);
assert(fig.includes('60000 kg'), fig);
assert(fig.includes('Roll-out'), fig);

const svg = R.runway(l);
assert((svg.match(/<circle/g) || []).length === 1, svg);
assert(!/NaN|undefined/.test(svg), svg);

const item = R.historyItem(l, 0);
assert(item.includes('1.18 G') && item.includes('142 fpm'));
assert(item.includes('Test &quot;quoted&quot;'), 'title escaped');

// Pop-up: rate, unit and G line; bounces only when there were some.
const pop1 = R.popupHtml({ g: 1.42, rate_fpm: 182.4, bounces: 1 });
assert(pop1.includes('>182<span class="unit">fpm</span>') && pop1.includes('1.42 G') && pop1.includes('Bounced once'), pop1);
assert(R.popupHtml({ g: 1.1, rate_fpm: 90, bounces: 3 }).includes('Bounced 3 times'));
assert(!R.popupHtml({ g: 1.1, rate_fpm: 90, bounces: 0 }).includes('Bounced'));

// Chosen units: converted values and labels, then back to the defaults.
R.setUnits({ vs: 'm/s', speed: 'km/h', dist: 'm', weight: 'lb', bogus: 'x' });
const metric = R.figures(l);
assert(metric.includes('Headwind</span><span>17 km/h'), metric);
assert(metric.includes('132277 lb'), metric);
assert(!/ kt| ft| kg/.test(metric), metric);
assert(R.popupHtml({ g: 1.1, rate_fpm: 200, bounces: 0 }).includes('>1.0<span class="unit">m/s</span>'));
const off = Object.assign({}, l, { contacts: [Object.assign({}, l.contacts[0], { centreline_offset_ft: 1.5 })] });
assert(R.figures(off).includes('0.5 m right'), 'metric centreline keeps a decimal');
R.setUnits({ vs: 'fpm', speed: 'kt', dist: 'ft', weight: 'kg' });
R.setUnitsJson('{"vs":"constructor","speed":"toString"}');
assert.deepStrictEqual([R.units.vs, R.units.speed], ['fpm', 'kt'], 'prototype names rejected');
R.setUnitsJson('not json');
assert.strictEqual(R.units.vs, 'fpm');

// Record values never reach the HTML as raw markup.
const evil = Object.assign({}, l, { flaps_handle: { index: '<img src=x>', positions: 3 } });
assert(!R.figures(evil).includes('<img'), 'flaps escaped');

// Short, wide runway: drawn width is clamped; a contact on the paved edge stays inside it.
const wide = Object.assign({}, l, { runway_length_ft: 1000, runway_width_ft: 150,
  contacts: [Object.assign({}, l.contacts[0], { past_threshold_ft: 100, centreline_offset_ft: 74 })] });
const ws = R.runway(wide);
const rect = /<rect x="([\d.]+)" y="[\d.]+" width="([\d.]+)"/.exec(ws);
const dot = +/<circle cx="([\d.]+)"/.exec(ws)[1];
assert(dot >= +rect[1] && dot <= +rect[1] + +rect[2], 'contact within runway: ' + ws);

// No runway: drawing empty, figures still render.
const bare = Object.assign({}, l, { runway: null, airport: null, contacts: [Object.assign({}, l.contacts[0], { past_threshold_ft: null, centreline_offset_ft: null })] });
assert.strictEqual(R.runway(bare), '');
assert(!R.figures(bare).includes('Past threshold'));
assert.strictEqual(R.place(bare), 'Unknown airport');

console.log('render checks passed');
