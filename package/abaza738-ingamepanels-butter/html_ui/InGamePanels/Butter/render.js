// Pure rendering of one landing record (landings.jsonl line) to HTML strings.
// No DOM or sim access, so it runs under node for checks (tools/check-render.js).
var ButterRender = (function () {
  function esc(s) {
    return String(s === null || s === undefined ? '' : s)
      .replace(/&/g, '&amp;').replace(/</g, '&lt;').replace(/>/g, '&gt;').replace(/"/g, '&quot;');
  }
  // Records are stored in fpm, kt, ft and kg; the user picks what is shown.
  // [factor from the stored unit, decimals]
  var UNITS = {
    vs: { label: 'Vertical speed', options: { fpm: [1, 0], 'm/s': [0.00508, 1] } },
    speed: { label: 'Speed', options: { kt: [1, 0], 'km/h': [1.852, 0], mph: [1.150779, 0] } },
    dist: { label: 'Distance', options: { ft: [1, 0], m: [0.3048, 0] } },
    weight: { label: 'Weight', options: { kg: [1, 0], lb: [2.204623, 0] } }
  };
  var units = { vs: 'fpm', speed: 'kt', dist: 'ft', weight: 'kg' };
  function setUnits(u) {
    for (var k in units) if (u && Object.prototype.hasOwnProperty.call(UNITS[k].options, u[k])) units[k] = u[k];
    return units;
  }
  function conv(kind, v) { return v === null || v === undefined ? v : v * UNITS[kind].options[units[kind]][0]; }
  // "142 fpm", in the chosen unit.
  function q(kind, v) { return n(conv(kind, v), UNITS[kind].options[units[kind]][1]) + ' ' + units[kind]; }

  function n(v, digits) { return v === null || v === undefined ? '–' : Number(v).toFixed(digits || 0); }
  function signed(v, pos, neg, unit, digits) {
    if (v === null || v === undefined) return '–';
    var r = Number(v.toFixed(digits || 0));
    if (r === 0) return '0' + unit;
    return Math.abs(r).toFixed(digits || 0) + unit + ' ' + (r > 0 ? pos : neg);
  }

  function worst(l) {
    var g = 0, rate = 0;
    for (var i = 0; i < l.contacts.length; i++) {
      g = Math.max(g, l.contacts[i].g);
      rate = Math.max(rate, l.contacts[i].rate_fpm);
    }
    return { g: g, rate: rate, bounces: l.contacts.length - 1 };
  }

  function when(l) {
    // "2026-11-27T18:42:05Z" -> "27 Nov 2026 18:42Z"
    var m = /^(\d{4})-(\d{2})-(\d{2})T(\d{2}):(\d{2})/.exec(l.time_utc || '');
    if (!m) return esc(l.time_utc);
    var mon = ['Jan', 'Feb', 'Mar', 'Apr', 'May', 'Jun', 'Jul', 'Aug', 'Sep', 'Oct', 'Nov', 'Dec'][+m[2] - 1];
    return +m[3] + ' ' + mon + ' ' + m[1] + ' ' + m[4] + ':' + m[5] + 'Z';
  }

  function place(l) {
    var p = l.airport ? l.airport + (l.runway ? ' ' + l.runway : '') : 'Unknown airport';
    return esc(p);
  }

  function row(k, v) { return '<div class="row"><span class="k">' + esc(k) + '</span><span>' + v + '</span></div>'; }
  function group(title, rows) { return '<div class="group"><div class="group-title">' + esc(title) + '</div>' + rows + '</div>'; }

  function figures(l) {
    var c = l.contacts[0];
    var att = row('Pitch', n(c.pitch_deg, 1) + '°') +
      row('Bank', signed(c.bank_deg, 'right', 'left', '°')) +
      row('Crab', signed(c.crab_deg, 'right', 'left', '°'));
    var tail = c.headwind_kt < 0;
    var spd = row('Airspeed', q('speed', c.ias_kt)) +
      row('Ground speed', q('speed', c.gs_kt)) +
      row(tail ? 'Tailwind' : 'Headwind', q('speed', tail ? -c.headwind_kt : c.headwind_kt)) +
      row('Crosswind', signed(conv('speed', c.crosswind_kt), 'from right', 'from left', ' ' + units.speed));
    var rw = '';
    if (c.past_threshold_ft !== null && c.past_threshold_ft !== undefined) {
      rw += row('Past threshold', q('dist', c.past_threshold_ft));
      rw += row('Centreline', signed(conv('dist', c.centreline_offset_ft), 'right', 'left', ' ' + units.dist,
        units.dist === 'm' ? 1 : 0));  // offsets are small; whole metres would round most to 0
    }
    rw += row(l.touch_and_go ? 'Touch-and-go' : 'Roll-out', l.touch_and_go ? 'yes' : q('dist', l.rollout_ft));
    var ac = row('Weight', q('weight', l.weight_kg)) +
      row('Flaps', l.flaps_handle ? n(l.flaps_handle.index) + ' of ' + n(l.flaps_handle.positions) : '–');
    return group('Attitude', att) + group('Speed and wind', spd) + group('On the runway', rw) + group('Aircraft', ac);
  }

  function contacts(l) {
    if (l.contacts.length < 2) return '';
    var h = '';
    for (var i = 0; i < l.contacts.length; i++) {
      var c = l.contacts[i];
      var air = c.air_before_s === null ? '' : '<span class="sub">after ' + n(c.air_before_s, 1) + ' s in the air</span>';
      h += '<div class="row"><span class="k">' + (i === 0 ? 'Touchdown' : 'Bounce ' + i) + air + '</span>' +
        '<span class="c">' + q('vs', c.rate_fpm) + '</span><span class="c">' + n(c.g, 2) + ' G</span></div>';
    }
    return group('Contacts', h);
  }

  // Runway seen from above, landing end at the bottom. Width is drawn 4x scale
  // so the centreline offset is visible. Returns SVG inner markup for a 100x320 box.
  function runway(l) {
    if (!l.runway || !l.runway_length_ft) return '';
    var W = 100, H = 320, pad = 10, foot = 22; // foot: room for the designator below the runway
    var len = l.runway_length_ft, wid = l.runway_width_ft || 150;
    var scale = (H - pad - foot) / len;
    var w = Math.min(W - 16, wid * scale * 4);
    var x0 = (W - w) / 2, cx = W / 2;
    var yThr = H - foot - (l.threshold_displaced_ft || 0) * scale; // landing threshold line
    var h = '';
    h += '<rect x="' + x0 + '" y="' + pad + '" width="' + w + '" height="' + (H - pad - foot) + '" class="rw" />';
    h += '<line x1="' + cx + '" y1="' + pad + '" x2="' + cx + '" y2="' + (H - foot) +
      '" class="rw-centre" />';
    h += '<line x1="' + x0 + '" y1="' + yThr + '" x2="' + (x0 + w) + '" y2="' + yThr + '" class="rw-threshold" />';
    h += '<text x="' + cx + '" y="' + (H - 6) + '" class="rw-label" text-anchor="middle">' + esc(l.runway) + '</text>';
    function y(pastFt) { return yThr - pastFt * scale; }
    function x(offFt) { return cx + offFt * w / wid; }  // same scale as the clamped drawn width
    var c0 = l.contacts[0];
    if (!l.touch_and_go && l.rollout_ft && c0.past_threshold_ft !== null) {
      var ye = Math.max(pad, y(c0.past_threshold_ft + l.rollout_ft));
      h += '<line x1="' + x(c0.centreline_offset_ft) + '" y1="' + y(c0.past_threshold_ft) + '" x2="' + cx + '" y2="' + ye +
        '" class="rollout" />';
      h += '<rect x="' + (cx - 4) + '" y="' + (ye - 1) + '" width="8" height="2" class="rollout-end" />';
    }
    for (var i = l.contacts.length - 1; i >= 0; i--) {
      var c = l.contacts[i];
      if (c.past_threshold_ft === null || c.past_threshold_ft === undefined) continue;
      h += '<circle cx="' + x(c.centreline_offset_ft) + '" cy="' + y(c.past_threshold_ft) + '" r="' + (i === 0 ? 4 : 3) +
        '" class="' + (i === 0 ? 'contact' : 'contact bounce') + '" />';
    }
    return h;
  }

  function historyItem(l, index, on) {
    var w = worst(l);
    var sub = esc(l.aircraft && l.aircraft.title);
    return '<div class="item' + (on ? ' on' : '') + '" data-index="' + index + '">' +
      '<div class="main"><div class="place">' + place(l) + '</div><div class="sub">' + when(l) + (sub ? ' · ' + sub : '') + '</div></div>' +
      '<div class="nums"><div><span class="num">' + q('vs', w.rate) + '</span><span class="num">' + w.g.toFixed(2) + ' G</span></div>' +
      '<div class="sub">' + (w.bounces ? 'bounced ×' + w.bounces : '') + '</div></div></div>';
  }

  // The touchdown pop-up (strip.js in the toolbar view, styled by popup.css): {"g","rate_fpm","bounces"}.
  function popupHtml(d) {
    var b = +d.bounces || 0;
    var sub = n(d.g, 2) + ' G' + (b > 0 ? '<span class="dot">&middot;</span>Bounced ' + (b === 1 ? 'once' : b + ' times') : '');
    return '<div class="hud"><div class="br a"></div><div class="br b"></div>' +
      '<div class="rate">' + n(conv('vs', d.rate_fpm), UNITS.vs.options[units.vs][1]) + '<span class="unit">' + units.vs + '</span></div>' +
      '<div class="sub">' + sub + '</div></div>';
  }

  // Key in the sim's store (dataStorage.js), shared by the panel and the toolbar pop-up.
  // Callers read and write it; this file only parses.
  var UNITS_KEY = 'BUTTER_UNITS';
  // 'off' hides the touchdown pop-up; anything else shows it.
  var POPUP_KEY = 'BUTTER_POPUP';
  function setUnitsJson(s) {
    try { setUnits(JSON.parse(s || '{}')); } catch (e) { console.error('[Butter] units: ' + e); }
    return units;
  }

  // CommBus payloads can carry a trailing NUL.
  function parse(raw) { return JSON.parse(String(raw).replace(/\0+$/, '')); }

  return {
    UNITS: UNITS, units: units, UNITS_KEY: UNITS_KEY, POPUP_KEY: POPUP_KEY, setUnits: setUnits, setUnitsJson: setUnitsJson, conv: conv,
    worst: worst, when: when, place: place, figures: figures, contacts: contacts,
    runway: runway, historyItem: historyItem, popupHtml: popupHtml, parse: parse
  };
})();

if (typeof module !== 'undefined') module.exports = ButterRender;
