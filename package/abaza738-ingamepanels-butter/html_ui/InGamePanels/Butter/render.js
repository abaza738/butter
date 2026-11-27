// Pure rendering of one landing record (landings.jsonl line) to HTML strings.
// No DOM or sim access, so it runs under node for checks (tools/check-render.js).
var ButterRender = (function () {
  function esc(s) {
    return String(s === null || s === undefined ? '' : s)
      .replace(/&/g, '&amp;').replace(/</g, '&lt;').replace(/>/g, '&gt;').replace(/"/g, '&quot;');
  }
  function n(v, digits) { return v === null || v === undefined ? '–' : Number(v).toFixed(digits || 0); }
  function signed(v, pos, neg, unit) {
    if (v === null || v === undefined) return '–';
    var r = Math.round(v);
    if (r === 0) return '0' + unit;
    return Math.abs(r) + unit + ' ' + (r > 0 ? pos : neg);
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
    var spd = row('Airspeed', n(c.ias_kt) + ' kt') +
      row('Ground speed', n(c.gs_kt) + ' kt') +
      row(tail ? 'Tailwind' : 'Headwind', n(tail ? -c.headwind_kt : c.headwind_kt) + ' kt') +
      row('Crosswind', signed(c.crosswind_kt, 'from right', 'from left', ' kt'));
    var rw = '';
    if (c.past_threshold_ft !== null && c.past_threshold_ft !== undefined) {
      rw += row('Past threshold', n(c.past_threshold_ft) + ' ft');
      rw += row('Centreline', signed(c.centreline_offset_ft, 'right', 'left', ' ft'));
    }
    rw += row(l.touch_and_go ? 'Touch-and-go' : 'Roll-out', l.touch_and_go ? 'yes' : n(l.rollout_ft) + ' ft');
    var ac = row('Weight', n(l.weight_kg) + ' kg') +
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
        '<span class="c">' + n(c.rate_fpm) + ' fpm</span><span class="c">' + n(c.g, 2) + ' G</span></div>';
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
      '<div class="nums"><div><span class="num">' + Math.round(w.rate) + ' fpm</span><span class="num">' + w.g.toFixed(2) + ' G</span></div>' +
      '<div class="sub">' + (w.bounces ? 'bounced ×' + w.bounces : '') + '</div></div></div>';
  }

  // The touchdown pop-up (strip.js in the toolbar view): {"g","rate_fpm","bounces"}.
  function stripText(d) {
    var t = Number(d.g).toFixed(2) + ' G  ·  ' + Math.round(d.rate_fpm) + ' fpm';
    if (d.bounces > 0) t += '  ·  bounced ×' + d.bounces;
    return t;
  }

  // CommBus payloads can carry a trailing NUL.
  function parse(raw) { return JSON.parse(String(raw).replace(/\0+$/, '')); }

  return {
    worst: worst, when: when, place: place, figures: figures, contacts: contacts,
    runway: runway, historyItem: historyItem, stripText: stripText, parse: parse
  };
})();

if (typeof module !== 'undefined') module.exports = ButterRender;
