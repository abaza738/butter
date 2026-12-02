// Toolbar panel: last landing in detail, and the history. Data comes from the
// WASM module over CommBus; this file only displays.

var PAGE = 20;

class IngamePanelButter extends TemplateElement {
  constructor() {
    super(...arguments);
    this.history = [];
    this.total = 0;
    this.selected = null;
  }

  connectedCallback() {
    super.connectedCallback();
    // connectedCallback can fire more than once (GSX notes the same).
    if (this.started) return;
    this.started = true;

    var self = this;
    this.$ = function (id) { return self.querySelector('#' + id); };

    var tabs = this.querySelectorAll('.tab');
    for (var i = 0; i < tabs.length; i++) {
      tabs[i].addEventListener('click', function (e) { self.showView(e.currentTarget.getAttribute('data-view')); });
    }
    this.$('history-list').addEventListener('click', function (e) {
      var el = e.target;
      while (el && !el.getAttribute('data-index')) el = el.parentElement;
      if (!el) return;
      self.selected = self.history[+el.getAttribute('data-index')];
      self.renderDetail();
      self.renderHistory();
      self.showView('last');
    });
    var loadUnits = function () {
      if (typeof GetStoredData === 'function') ButterRender.setUnitsJson(GetStoredData(ButterRender.UNITS_KEY));
    };
    loadUnits();
    this.renderSettings();
    // The sim's store may attach after this runs.
    document.addEventListener('dataStorageReady', function () {
      loadUnits();
      self.renderSettings();
      self.renderDetail();
      self.renderHistory();
    });
    // Saves on click; no Save button for a choice.
    this.$('units').addEventListener('click', function (e) {
      var el = e.target;
      if (!el.getAttribute('data-unit')) return;
      var u = {};
      u[el.getAttribute('data-kind')] = el.getAttribute('data-unit');
      ButterRender.setUnits(u);
      self.renderSettings();
      self.renderDetail();
      self.renderHistory();
      try { SetStoredData(ButterRender.UNITS_KEY, JSON.stringify(ButterRender.units)); }
      catch (err) { console.error('[Butter] units not saved: ' + err); }
    });
    this.$('popup').addEventListener('click', function (e) {
      var v = e.target.getAttribute('data-popup');
      if (!v) return;
      try { SetStoredData(ButterRender.POPUP_KEY, v); }
      catch (err) { console.error('[Butter] pop-up setting not saved: ' + err); }
      self.renderSettings();
    });
    this.$('history-more').addEventListener('click', function () { self.requestHistory(self.history.length); });

    this.bus = RegisterViewListener('JS_LISTENER_COMM_BUS', function () {
      self.bus.on('butter.landing', function (raw) { self.onLanding(raw); });
      self.bus.on('butter.history', function (raw) { self.onHistory(raw); });
      self.requestHistory(0);
    });
  }

  requestHistory(offset) {
    if (!this.bus) return;
    this.bus.call('COMM_BUS_WASM_CALLBACK', 'butter.history.get', JSON.stringify({ offset: offset, count: PAGE }));
  }

  onHistory(raw) {
    try {
      var d = ButterRender.parse(raw);
      if (d.offset === 0) this.history = [];
      // Drop anything already held (a landing pushed while the page was in flight).
      for (var i = 0; i < d.landings.length; i++) {
        if (this.history.length < d.offset + i + 1) this.history.push(d.landings[i]);
      }
      this.total = d.total;
      if (!this.selected && this.history.length) this.selected = this.history[0];
      this.renderHistory();
      this.renderDetail();
    } catch (e) { console.error('[Butter] history: ' + e); }
  }

  onLanding(raw) {
    try {
      var l = ButterRender.parse(raw);
      this.history.unshift(l);
      this.total++;
      this.selected = l;
      this.renderHistory();
      this.renderDetail();
    } catch (e) { console.error('[Butter] landing: ' + e); }
  }

  showView(name) {
    var tabs = this.querySelectorAll('.tab');
    for (var i = 0; i < tabs.length; i++) tabs[i].classList.toggle('active', tabs[i].getAttribute('data-view') === name);
    this.$('view-last').classList.toggle('hidden', name !== 'last');
    this.$('view-history').classList.toggle('hidden', name !== 'history');
    this.$('view-settings').classList.toggle('hidden', name !== 'settings');
  }

  renderDetail() {
    var l = this.selected;
    this.$('empty').classList.toggle('hidden', !!l);
    this.$('detail').classList.toggle('hidden', !l);
    if (!l) return;
    var w = ButterRender.worst(l);
    this.$('d-g').textContent = w.g.toFixed(2);
    var vs = ButterRender.units.vs;
    this.$('d-rate').textContent = ButterRender.conv('vs', w.rate).toFixed(ButterRender.UNITS.vs.options[vs][1]);
    this.$('d-rate-unit').textContent = vs;
    // Worst contact leads; the bounce count says why it may not be the first.
    this.$('d-bounces').textContent = w.bounces ? 'Bounced ×' + w.bounces + ', worst contact shown' : '';
    this.$('d-bounces').classList.toggle('hidden', !w.bounces);
    this.$('d-place').innerHTML = ButterRender.place(l);
    this.$('d-when').innerHTML = ButterRender.when(l);
    this.$('aircraft').textContent = (l.aircraft && l.aircraft.title) || '';
    var svg = this.$('runway');
    svg.innerHTML = ButterRender.runway(l);
    svg.classList.toggle('hidden', !l.runway);
    this.$('figures').innerHTML = ButterRender.figures(l);
    this.$('contacts').innerHTML = ButterRender.contacts(l);
  }

  renderSettings() {
    var U = ButterRender.UNITS, cur = ButterRender.units, h = '';
    for (var k in U) {
      h += '<div class="setting"><span class="k">' + U[k].label + '</span><div class="track">';
      for (var o in U[k].options) {
        h += '<div class="choice' + (cur[k] === o ? ' active' : '') + '" data-kind="' + k + '" data-unit="' + o + '">' + o + '</div>';
      }
      h += '</div></div>';
    }
    this.$('units').innerHTML = h;
    var off = typeof GetStoredData === 'function' && GetStoredData(ButterRender.POPUP_KEY) === 'off';
    var c = this.$('popup').children;
    for (var i = 0; i < c.length; i++) c[i].classList.toggle('active', (c[i].getAttribute('data-popup') === 'off') === off);
  }

  renderHistory() {
    var h = '';
    for (var i = 0; i < this.history.length; i++) h += ButterRender.historyItem(this.history[i], i, this.history[i] === this.selected);
    this.$('history-list').innerHTML = h || '<div class="item empty">No landings yet.</div>';
    this.$('history-more').classList.toggle('hidden', this.history.length >= this.total);
  }
}

window.customElements.define('ingamepanel-butter', IngamePanelButter);
