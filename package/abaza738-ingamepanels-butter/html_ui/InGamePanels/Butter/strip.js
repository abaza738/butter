// Runs inside the toolbar view, injected by Butter's toolbar icon (parallel42
// msfs-toolbar-interop technique), so the pop-up shows from flight load without
// the panel open. The pop-up is our own element (popup.css) in this view.
(function () {
  if (window.butterStrip) return;
  window.butterStrip = true;

  var SHOW_MS = 8000;
  var bus = null, hideTimer = null, pop = null;

  function element() {
    if (pop) return pop;
    var css = document.createElement('link');
    css.rel = 'stylesheet';
    css.href = '/InGamePanels/Butter/popup.css';
    document.head.appendChild(css);
    pop = document.createElement('div');
    pop.id = 'butter-pop';
    document.body.appendChild(pop);
    // The pop-up can only cover this view. If it shows clipped, this says how big the view is.
    console.log('[Butter] toolbar view ' + window.innerWidth + 'x' + window.innerHeight);
    return pop;
  }

  function show(raw) {
    try {
      // Read each time so a setting changed in the panel applies to the next landing.
      if (typeof GetStoredData === 'function') {
        if (GetStoredData(ButterRender.POPUP_KEY) === 'off') return;
        ButterRender.setUnitsJson(GetStoredData(ButterRender.UNITS_KEY));
      }
      var el = element();
      el.classList.remove('on');
      el.innerHTML = ButterRender.popupHtml(ButterRender.parse(raw));
      void el.offsetWidth; // commit the hidden state so the entry runs, also on a repeat
      el.classList.add('on');
      clearTimeout(hideTimer);
      hideTimer = setTimeout(function () { el.classList.remove('on'); }, SHOW_MS);
    } catch (e) { console.error('[Butter] pop-up: ' + e); }
  }

  function start() {
    try {
      bus = RegisterViewListener('JS_LISTENER_COMM_BUS', function () { bus.on('butter.strip', show); });
      // common.js arrives after the toolbar's ON_VIEW_LOADED, so RegisterViewListener
      // waits for it forever. Send the registration it would have sent.
      if (Coherent.isViewLoaded !== true)
        Coherent.trigger('ADD_VIEW_LISTENER', 'JS_LISTENER_COMM_BUS', window.location.pathname);
    } catch (e) {
      console.error('[Butter] toolbar listener failed: ' + e);
    }
  }

  // The 2024 toolbar page doesn't load the sim's common scripts, so
  // RegisterViewListener is missing there. Load what's absent, in order, plus our formatter.
  var need = [];
  if (typeof Coherent === 'undefined') need.push('/JS/coherent.js');
  if (typeof RegisterViewListener === 'undefined') need.push('/JS/common.js');
  if (typeof ButterRender === 'undefined') need.push('/InGamePanels/Butter/render.js');
  (function next() {
    if (!need.length) return storage();
    var s = document.createElement('script');
    s.type = 'text/javascript';
    s.src = need.shift();
    s.onload = next;
    s.onerror = function () { console.error('[Butter] failed to load ' + s.src); };
    document.head.appendChild(s);
  })();

  // Unit choice from the panel. Optional: if it fails, the pop-up still shows, in default units.
  function storage() {
    if (typeof GetStoredData === 'function') return start();
    var s = document.createElement('script');
    s.type = 'text/javascript';
    s.src = '/JS/dataStorage.js';
    s.onload = function () {
      // Same late-load trap as COMM_BUS above: its listener would wait for ON_VIEW_LOADED forever.
      try {
        if (Coherent.isViewLoaded !== true)
          Coherent.trigger('ADD_VIEW_LISTENER', 'JS_LISTENER_DATASTORAGE', window.location.pathname);
      } catch (e) { console.error('[Butter] storage listener failed: ' + e); }
      start();
    };
    s.onerror = function () { console.error('[Butter] failed to load ' + s.src); start(); };
    document.head.appendChild(s);
  }
})();
