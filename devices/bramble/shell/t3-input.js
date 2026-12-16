(() => {
  const post = value => window.webkit.messageHandlers.app.postMessage(value);
  let visible = false, checking = false;
  function keyboard(show) {
    if (visible === show) return;
    visible = show;
    post(show ? 'show' : 'hide');
  }
  const textTypes = new Set(['text','search','url','tel','email','password','number']);
  function editable(el) {
    return el && !el.disabled && !el.readOnly && el.inputMode !== 'none' &&
      (el.isContentEditable || el.tagName === 'TEXTAREA' ||
       (el.tagName === 'INPUT' && textTypes.has(el.type)));
  }
  let lastTouch = -Infinity;
  function focus() {
    // A restored draft can auto-focus during launch. Keep the full viewport
    // until the first tap, including taps on an already focused editor.
    keyboard(!!editable(document.activeElement) && (visible || performance.now()-lastTouch < 650));
  }
  window.pixelHideKeyboard = () => {
    lastTouch = -Infinity;
    document.activeElement?.blur();
    keyboard(false);
  };
  document.addEventListener('focusin', focus, true);
  document.addEventListener('focusout', () => setTimeout(focus, 50), true);
  document.addEventListener('touchstart', () => { lastTouch = performance.now(); }, true);
  document.addEventListener('touchend', e => {
    if (editable(e.target)) {
      lastTouch = performance.now();
      setTimeout(focus, 90);
    }
  }, true);
  window.addEventListener('resize', () => {
    if (visible) document.activeElement?.scrollIntoView({block:'nearest'});
  });
  // Keep the token form out of sight during local session renewal.
  const cover = document.createElement('div');
  cover.textContent = 'Connecting to T3 Code…';
  cover.style.cssText = 'position:fixed;inset:0;display:grid;place-items:center;background:#10131a;color:white;z-index:2147483647;font:16px sans-serif';
  async function check() {
    if (checking || location.hash.includes('token=')) return;
    checking = true;
    try {
      const res = await fetch('/api/auth/session', {cache:'no-store'});
      if (res.ok && (await res.json()).authenticated === false) {
        document.documentElement.append(cover);
        post('pair');
        setTimeout(() => cover.remove(), 12000);
      } else cover.remove();
    } catch {} finally { checking = false; }
  }
  check();
  setInterval(check, 30000);
  window.addEventListener('popstate', check);
})();
// Some WPE versions keep microphone-capture-state active after track.stop().
// Observe the real audio tracks as well. No audio data crosses this bridge.
(() => {
  const devices = navigator.mediaDevices;
  if (!devices?.getUserMedia) return;
  const open = devices.getUserMedia.bind(devices);
  const tracks = new Set();
  const signal = active => window.webkit.messageHandlers.app.postMessage(active ? 'mic-on' : 'mic-off');
  window.pixelStopMic = () => { for (const track of tracks) track.stop(); };
  addEventListener('pagehide', window.pixelStopMic);
  devices.getUserMedia = async constraints => {
    const stream = await open(constraints);
    for (const track of stream.getAudioTracks()) {
      const stop = track.stop.bind(track);
      const ended = () => {
        if (tracks.delete(track) && !tracks.size) signal(false);
      };
      track.addEventListener('ended', ended, {once:true});
      track.stop = () => { stop(); ended(); };
      tracks.add(track);
      signal(true);
    }
    return stream;
  };
})();

// Full-screen backdrop blurs are prohibitively expensive in software WPE.
(() => {
  const style = document.createElement('style');
  style.textContent = `
    *, *::before, *::after {
      -webkit-backdrop-filter:none !important;
      backdrop-filter:none !important;
    }
  `;
  document.head.append(style);
})();
