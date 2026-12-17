'use strict';
const $ = id => document.getElementById(id);
const all = selector => document.querySelectorAll(selector);
const send = command => window.webkit.messageHandlers.device.postMessage(command);
const visible = () => document.body.dataset.screen;
const themes = ['Prism', 'Tide', 'Iris', 'Ember', 'Graphite'];
const scenes = {lock:1, home:2, controls:3, settings:5, system:6, clock:7, notes:8, camera:9, t3:10, power:11};
const read = (key, fallback) => {
  try { return localStorage.getItem(key) ?? fallback; }
  catch { return fallback; }
};
const write = (key, value) => {
  try { localStorage.setItem(key, value); return true; }
  catch { return false; }
};
let use24 = read('24h', 'no') === 'yes';
let theme = Math.max(0, themes.indexOf(read('wallpaper-v2', 'Prism')));
let animated = read('motion', 'on') !== 'off';
let lens = 0;
let previous = 'home', locked = true, d = {}, active = true, dragging = false;
let toasted, requestedTorch = false, reconnectUntil = 0, reconnectTimeout;
let aboutParent = 'settings', aboutBehind = 'home', previewTime = 0;
let warming = 0, warmTimer, initialized = false, wallpaperReady = false;

const pad = n => String(n).padStart(2, '0');

function toast(message) {
  clearTimeout(toasted);
  $('toast').textContent = message;
  $('toast').hidden = false;
  toasted = setTimeout(() => { $('toast').hidden = true; }, 1900);
}

const dateFmt = new Intl.DateTimeFormat('en-US', {weekday:'long', month:'long', day:'numeric'});
function tick() {
  if (!active) return;
  const now = new Date(), h = now.getHours(), m = now.getMinutes();
  const time = (use24 ? pad(h) : (h % 12 || 12)) + ':' + pad(m);
  const date = dateFmt.format(now);
  all('[data-time]').forEach(node => { if (node.textContent !== time) node.textContent = time; });
  all('[data-date]').forEach(node => { if (node.textContent !== date) node.textContent = date; });
  $('hour').style.transform = 'rotate(' + (h*30 + m/2) + 'deg)';
  $('minute').style.transform = 'rotate(' + (m*6) + 'deg)';
  const period = use24 ? '' : h < 12 ? 'AM' : 'PM';
  all('[data-period]').forEach(node => { if (node.textContent !== period) node.textContent = period; });
}
function stamp(target) {
  // A delayed pressed-button paint may arrive after the navigation request.
  // Associate each transition with the pixels of the destination page.
  const id = target === 'controls' && locked ? 4 : scenes[target];
  $('scene-mark').style.backgroundColor = 'rgb(19, 227, ' + id + ')';
  send('scene:' + id);
}
function endWarmup() {
  if (!warming) return;
  clearTimeout(warmTimer);
  warming = 0;
  delete document.body.dataset.warm;
  stamp(visible());
}
window.warmNext = completed => {
  if (warming !== completed) return;
  if (warming === 6 || !active || (visible() !== 'lock' && (completed !== 0 || start)))
    return endWarmup();
  if (!completed) send('warm');
  warming = completed === 10 ? 2 : completed ? completed+1 : 10;
  document.body.dataset.warm = String(warming);
  $('scene-mark').style.backgroundColor = 'rgb(19, 227, ' + (16+warming) + ')';
  clearTimeout(warmTimer);
  warmTimer = setTimeout(endWarmup, 800);
};
function preparePages() {
  if (!initialized || !wallpaperReady) return;
  requestAnimationFrame(() => requestAnimationFrame(() => {
    if (animated && !start && !warming && active && ['lock', 'settings'].includes(visible()))
      window.warmNext(0);
  }));
}
function appearance() {
  document.body.dataset.theme = String(theme);
  if ($('wallpaper').dataset.theme !== String(theme)) paintWallpaper(theme);
  all('[data-theme-id]').forEach(b => select(b, +b.dataset.themeId === theme));
  for (const [id, on] of [['format', use24], ['motion', animated]]) {
    $(id).classList.toggle('on', on);
    $(id).parentNode.setAttribute('aria-checked', String(on));
  }
  document.body.classList.toggle('motion', animated);
  tick();
}
function select(button, value) {
  button.classList.toggle('on', value);
  button.setAttribute('aria-pressed', String(value));
}
function chooseWallpapers() {
  themes.forEach((name, i) => {
    const b = document.createElement('button'), pic = document.createElement('img');
    pic.src = wallpaperURL(i, true);
    pic.alt = '';
    b.dataset.themeId = String(i);
    b.append(pic, name);
    $('themes').append(b);
  });
}

function transition(from, to, origin) {
  if (from === to || !active || !animated) return;
  let effect = 'fade:185';
  if (to === 'controls') effect = 'down:290';
  else if (from === 'controls') effect = 'up:235';
  else if (from === 'lock') effect = 'unlock:240';
  else if (from === 'home') effect = 'open:260';
  else if (to === 'home') effect = 'close:210';
  send('motion:' + effect + (origin == null ? '' : ':' + (Math.round(origin) + 1)));
}
function show(target, animate = true) {
  momentum = null;
  endWarmup();
  if (locked && !['lock', 'controls'].includes(target)) target = 'lock';
  const from = visible();
  if (from === 'camera' && target !== from) send('camera:off');
  if (animate) transition(from, target);
  if (target === 'controls' && from !== 'controls' && from !== 'power')
    previous = from === 'camera' ? 'home' : from;
  if (from === 'power' && target !== from) {
    if (target === 'controls' && powerOrigin === 'settings') previous = 'settings';
    resetPower();
  }
  if (from === 'system' && target !== from) resetReconnect();
  if (from === 'notes' && target !== from) note.leave();
  $('more').hidden = locked;
  all('#controls .summary button').forEach(b => b.disabled = locked);
  $('toast').hidden = true;
  all('main > section').forEach(section => { section.hidden = section.id !== target; });
  document.body.dataset.screen = target;
  stamp(target);
  if (target === 'notes') note.open(from);
  tick();
  clockUI.refresh();
}
function unlock() { locked = false; show('home'); }
function back() {
  if (visible() === 'controls') show(previous);
  else if (visible() === 'power') show(powerOrigin);
  else if (visible() === 'system') {
    show(aboutParent);
    if (aboutParent === 'controls') previous = aboutBehind;
  }
  else if (visible() === 'notes' && note.back()) return;
  else if (visible() === 't3' && !$('t3keys').hidden) send('key:0');
  else if (visible() === 'lock') unlock();
  else show('home');
}
window.phoneAction = action => {
  endWarmup();
  active = action !== 'lock';
  if (start?.slide) send('settle:0');
  start?.hit?.classList.remove("pressed","alternate");
  start = null;
  cancelLight();
  // Force a new lock-screen frame even if nothing changed during a short sleep.
  if (action === 'wake') document.querySelector('.padlock').style.opacity =
    document.querySelector('.padlock').style.opacity === '0.95' ? '1' : '0.95';
  if (action === 'wake' || action === 'lock') {
    locked = true;
    previous = 'lock';
    aboutParent = 'settings';
    aboutBehind = 'home';
    note.lock();
    window.t3Keyboard(false);
  }
  show(locked ? 'lock' : 'home', false);
};
function openLens(id) {
  if (locked) return;
  lens = id;
  $('camera-label').textContent = 'Starting camera…';
  $('shutter').disabled = true;
  $('retry').hidden = true;
  $('privacy').classList.remove('on');
  show('camera');
  send('camera:' + id);
}
window.cameraState = state => {
  $('open-camera').hidden = !state.available;
  if (visible() !== 'camera') return;
  $('camera-title').textContent = state.test ? 'Test pattern' : lens === 1 ? 'Front camera' : 'Camera';
  $('privacy').classList.toggle('on', state.phase > 0 && !state.test);
  $('camera-label').textContent = state.phase < 0 ? 'Camera unavailable' : 'Starting camera…';
  $('retry').hidden = state.phase >= 0;
  $('shutter').disabled = state.phase !== 2 || !!state.test;
  $('resolution').textContent = state.phase === 2 && state.width && state.height ?
    state.width + ' × ' + state.height : '';
  all('#lens button').forEach(b => {
    b.classList.toggle('on', (lens === 2 ? 'wide' : lens === 0 ? 'main' : '') === b.dataset.do);
    b.disabled = state.phase === 1;
  });
  $('flip').disabled = state.phase === 1;
  if (state.saved) toast(state.saved > 0 ? 'Saved to Pictures' : 'Photo could not be saved');
};

function lightMeter(value) {
  all('.slider').forEach(bar => {
    bar.firstElementChild.style.width = value + '%';
    bar.setAttribute('aria-valuenow', String(value));
    bar.setAttribute('aria-valuetext', value + '%');
  });
  all('[data-field="light"]').forEach(node => { node.textContent = value + '%'; });
}
function adjust(x, commit) {
  const rect = dragging.getBoundingClientRect();
  const percent = Math.max(1, Math.min(100, Math.round(100 * (x - rect.left)/rect.width)));
  const raw = Math.max(12, Math.round(percent * 10.23));
  lightMeter(percent);
  if (commit) {
    send('light:' + raw);
    dragging = false;
  } else if (performance.now()-previewTime > 40) {
    send('preview-light:' + raw);
    previewTime = performance.now();
  }
}
function cancelLight() {
  if (!dragging) return;
  dragging = false;
  send('preview-light:' + d.light);
  lightMeter(Math.max(1, Math.round(d.light / 10.23)));
}
// Opening the confirmation never requests shutdown. A separate hold must
// finish on the button, and the seat checks the physical gesture independently.
const powerButton = $('power-confirm'), powerLabel = powerButton.firstElementChild;
const powerInfo = $('power-info'), powerWarning = powerInfo.textContent;
let powerOrigin = 'settings', powerTimer;
function resetPower() {
  clearTimeout(powerTimer);
  powerButton.classList.remove('holding');
  powerButton.disabled = $('power-cancel').disabled = false;
  powerInfo.textContent = powerWarning;
  powerLabel.textContent = 'Hold to shut down';
}
function holdPower(contact) {
  contact.power = true;
  powerInfo.textContent = 'Slide off the button to cancel.';
  powerLabel.textContent = 'Keep holding…';
  powerButton.style.setProperty('--hold-time', d.powerHoldMs + 'ms');
  powerButton.classList.add('holding');
  powerTimer = setTimeout(() => {
    if (start !== contact || !active || locked || visible() !== 'power') return;
    contact.armed = true;
    powerInfo.textContent = 'Release to shut down or slide off the button to cancel.';
    powerLabel.textContent = 'Release now';
  }, d.powerHoldMs);
}
function onPowerButton(point) {
  return powerButton.contains(document.elementFromPoint(point.clientX, point.clientY));
}
function releasePower(contact, point) {
  resetPower();
  if (!contact.armed || locked || !active || visible() !== 'power' || !onPowerButton(point)) return;
  powerButton.disabled = $('power-cancel').disabled = true;
  powerLabel.textContent = 'Shutting down…';
  send('poweroff');
  powerTimer = setTimeout(() => window.powerResult(false), 8000);
}
window.powerResult = ok => {
  if (visible() !== 'power' || !powerButton.disabled) return;
  clearTimeout(powerTimer);
  if (!ok) {
    resetPower();
    toast('Couldn’t shut down. Try again.');
  }
};

function resetReconnect() {
  clearTimeout(reconnectTimeout);
  reconnectUntil = 0;
  $('reconnect').textContent = 'Reconnect';
}
function gib(mib) {
  return (mib / 1024).toFixed(1);
}
function capacity(amount, total, id) {
  const valid = total > 0 && amount >= 0 && amount <= total;
  $(id).style.width = (valid ? amount / total * 100 : 0) + '%';
  return valid ? gib(amount) + ' / ' + gib(total) + ' GiB' : '—';
}
window.deviceState = state => {
  if (requestedTorch && !state.torch) toast('Flashlight unavailable');
  requestedTorch = false;
  d = state;
  const fields = {
    battery: d.battery >= 0 ? d.battery + '%' : '—',
    power: d.charging ? 'Charging' : d.battery === 100 ? 'Full' : 'On battery',
    wifi: d.wifi ? 'Connected' : 'Offline',
    address: d.address ? [24,16,8,0].map(n => d.address >>> n & 255).join('.') : 'Offline',
    server: d.server ? 'Running' : 'Stopped',
    launch: d.server ? 'Opening…' : 'Waiting for the local server…',
    model: d.model || 'Phone',
    platform: d.platform || 'Linux',
    graphics: d.gpu == null ? '—' : d.gpu ? d.gpuName || 'Accelerated' : 'Software',
    ram: capacity(d.free, d.ramTotal, 'ram-meter'),
    storage: capacity(d.diskAvailable, d.diskTotal, 'disk-meter'),
    free: d.free > 0 ? gib(d.free) + ' GiB' : '—',
    uptime: (d.uptime >= 86400 ? Math.floor(d.uptime / 86400) + 'd ' : '') +
      Math.floor(d.uptime / 3600) % 24 + 'h ' + Math.floor(d.uptime / 60) % 60 + 'm',
    current: (d.current > 0 ? '+' : '') + d.current + ' mA',
    temperature: (d.temperature/10).toFixed(1) + ' °C',
    torch: d.torch ? 'On · 2 min limit' : 'Off'
  };
  all('[data-field]').forEach(node => {
    const val = fields[node.dataset.field];
    if (val && node.textContent !== val) node.textContent = val;
  });
  all('[data-if]').forEach(node => { node.hidden = !d[node.dataset.if]; });
  all('[data-do="torch"]').forEach(node => {
    node.classList.toggle('on', !!d.torch);
    node.setAttribute('aria-pressed', String(!!d.torch));
  });
  $('battery').classList.toggle('charging', !!d.charging);
  $('battery').classList.toggle('partial', d.battery < 60);
  $('battery').classList.toggle('low', d.battery >= 0 && d.battery <= 15 && !d.charging);
  $('charge').style.width = Math.max(d.battery, 0) + '%';
  if ($('radio').dataset.connected !== String(d.wifi)) {
    $('radio').dataset.connected = String(d.wifi);
    all('#radio, [data-network]').forEach(node => { node.innerHTML = icon(d.wifi ? 'wifi' : 'offline'); });
  }
  all('[data-timeout]').forEach(node => select(node, +node.dataset.timeout === d.timeout));
  if (!dragging) lightMeter(Math.max(1, Math.round(d.light / 10.23)));
  tick();
};
window.shellReady = () => {
  console.info('Ready', innerWidth, innerHeight, devicePixelRatio);
  send('ready');
  // Hide prerendered frames from KMS. A real tap cancels this pass.
  initialized = true;
  preparePages();
};

function action(node) {
  if (!node || node.disabled) return;
  if (node.dataset.timeout) {
    send('invalidate');
    return send('timeout:' + node.dataset.timeout);
  }
  if (node.dataset.themeId != null) {
    theme = +node.dataset.themeId;
    write('wallpaper-v2', themes[theme]);
    send('invalidate');
    return appearance();
  }
  if (node.closest('#clock') && clockUI.action(node)) return;
  if (node.closest('#notes') && note.action(node)) return;
  const op = node.dataset.do;
  if (op === 'controls' && visible() === 'controls') return back();
  switch (op) {
    case 'unlock': unlock(); break;
    case 'lock': send('lock'); break;
    case 'power':
      if (!locked && d.powerHoldMs && ['controls', 'settings'].includes(visible())) {
        powerOrigin = visible();
        show('power');
      }
      break;
    case 'camera': case 'main': openLens(0); break;
    case 'retry': openLens(lens); break;
    case 'reconnect':
      if (Date.now() < reconnectUntil || !d.wifi) {
        resetReconnect();
        toast('Reconnecting to Wi-Fi…');
        send('reconnect');
      } else {
        reconnectUntil = Date.now() + 3200;
        $('reconnect').textContent = 'Confirm';
        reconnectTimeout = setTimeout(resetReconnect, 3200);
        toast('Tap Confirm to reconnect Wi-Fi');
      }
      break;
    case 'wide': openLens(2); break;
    case 'flip': openLens(lens === 1 ? 0 : 1); break;
    case 'shutter': send('shutter'); break;
    case 'motion':
      send('invalidate');
      animated = !animated; write('motion', animated ? 'on' : 'off'); appearance(); break;
    case 'back': back(); break;
    case 'torch':
      requestedTorch = !d.torch;
      send('torch:' + Number(requestedTorch));
      break;
    case 'format':
      send('invalidate');
      use24 = !use24; write('24h', use24 ? 'yes' : 'no'); appearance(); break;
    case 'clock-activity':
      if (!locked) { clockUI.openActivity(); show('clock'); }
      break;
    case 'system':
      if (visible() === 'controls' && previous === 'system') return back();
      aboutParent = visible();
      aboutBehind = previous;
      show('system');
      break;
    case 't3': case 'controls': case 'clock': case 'settings': case 'home': case 'notes': show(op); break;
  }
}

let start, momentum;
function glide(s, time) {
  const el = s.scroller;
  if (!animated || !el || !s.scrolled || time-s.lastTime > 110 ||
      el.scrollHeight <= el.clientHeight || Math.abs(s.velocity) < .23) return;
  // Carry a short flick through the list. Integrate by time so a missed
  // frame on a busy phone never extends the animation or changes distance.
  const initial = el.scrollTop, distance = Math.max(-460, Math.min(460, s.velocity*145));
  const began = performance.now();
  momentum = el;
  function frame(now) {
    if (momentum !== el || !active || visible() !== s.page) return;
    const t = Math.min(1, Math.max(0, (now-began)/330));
    el.scrollTop = initial+distance*(1-(1-t)**3);
    if (t < 1 && el.scrollTop > 0 && el.scrollTop < el.scrollHeight-el.clientHeight)
      requestAnimationFrame(frame);
    else momentum = null;
  }
  requestAnimationFrame(frame);
}
function beginSlide(p) {
  const dy = p.clientY - start.y, dx = p.clientX - start.x;
  if (Math.abs(dy) < 14 || Math.abs(dy) <= Math.abs(dx)) return;
  const from = start.page;
  let to;
  if (dy > 0 && start.y < 72 && from !== 'controls') to = 'controls';
  if (dy < 0) {
    if (from === 'lock') to = 'home';
    else if (from === 'controls') to = previous;
    else if (start.y > innerHeight-64) to = 'home';
  }
  if (!to || from === to || from === 'camera') return;
  start.hit?.classList.remove("pressed","alternate");
  start.slide = {down:dy > 0, locked, previous, aboutParent};
  if (from === 'lock' && to === 'home') locked = false;
  transition(from, to, start.y);
  show(to, false);
}
function endSlide(first, commit) {
  send('settle:' + Number(commit));
  if (!commit) {
    locked = first.slide.locked;
    show(first.page, false);
    previous = first.slide.previous;
    aboutParent = first.slide.aboutParent;
  }
}
document.addEventListener('touchstart', event => {
  endWarmup();
  if (visible() === 'power' && (powerButton.disabled || start?.power)) {
    if (start?.power) { resetPower(); start = null; }
    event.preventDefault();
    return;
  }
  const p = event.changedTouches[0], moving = momentum;
  momentum = null;
  // The touch can interrupt an offscreen paint. Pick the control on the
  // restored screen, even if WebKit hit-tested the prerendered one.
  const target = document.elementFromPoint(p.clientX, p.clientY) || event.target;
  start = {x:p.clientX, y:p.clientY, page:visible(), hit:target.closest('button')};
  if (start.hit === powerButton) { event.preventDefault(); return holdPower(start); }
  if (start.hit?.dataset.key) { event.preventDefault(); return pressKey(start); }
  const scroller = target.closest('[data-scroll]');
  if (scroller) {
    start.scroller = scroller;
    start.scrolled = moving === scroller;
    start.lastTime = event.timeStamp;
    start.lastY = start.y;
    start.velocity = 0;
    start.offset = scroller.scrollTop;
  }
  if (start.hit && !start.hit.disabled && !['status','handle'].includes(start.hit.id))
    start.hit.classList.add('pressed');
  dragging = target.closest('.slider');
  if (dragging) adjust(start.x, false);
  event.preventDefault();
}, {passive:false});
document.addEventListener('touchmove', event => {
  const p = event.changedTouches[0];
  if (start?.power) {
    if (!onPowerButton(p)) { resetPower(); start = null; }
    return;
  }
  if (start?.board) return moveKey(start, p);
  if (start?.scroller) {
    if (Math.abs(p.clientY-start.y) > 6 || start.scrolled) {
      start.hit?.classList.remove('pressed');
      start.scrolled = true;
      const dt = Math.max(8, event.timeStamp-start.lastTime);
      start.velocity = .3*start.velocity + .7*(start.lastY-p.clientY)/dt;
      start.lastY = p.clientY;
      start.lastTime = event.timeStamp;
      start.scroller.scrollTop = start.offset + start.y-p.clientY;
    }
    return;
  }
  if (dragging) adjust(event.changedTouches[0].clientX, false);
  else if (animated && start && !start.slide && start.page === visible())
    beginSlide(event.changedTouches[0]);
}, {passive:true});
document.addEventListener('touchcancel', () => {
  if (start?.power) resetPower();
  start?.hit?.classList.remove("pressed","alternate");
  if (start?.slide) endSlide(start, false);
  start = null; cancelLight();
});
document.addEventListener('touchend', event => {
  start?.hit?.classList.remove("pressed","alternate");
  if (!start) return;
  const p = event.changedTouches[0], dy = p.clientY - start.y, dx = p.clientX - start.x;
  const first = start;
  if (first.power) { start = null; return releasePower(first, p); }
  if (first.board) {
    start = null;
    if (!first.used && first.page === visible() && Math.abs(dx)<20 && Math.abs(dy)<24)
      first.board.type(first.hit.dataset.key);
    return;
  }
  start = null;
  if (first.slide) {
    const enough = first.slide.down ? dy > 54 : dy < -48;
    return endSlide(first, enough && Math.abs(dy) > Math.abs(dx));
  }
  if (first.page !== visible()) return;
  if (dragging) return adjust(p.clientX, true);
  if (first.scrolled) return glide(first, event.timeStamp);
  if (first.scroller === $('note') && Math.abs(dx) < 18 && Math.abs(dy) < 18)
    return note.place(p.clientX, p.clientY);
  if (Math.abs(dx) < 18 && Math.abs(dy) < 18) return action(first.hit);
  if (Math.abs(dy) <= Math.abs(dx)) return;
  if (dy > 54 && first.y < 72) show('controls');
  if (dy < -48) {
    if (visible() === 'lock') unlock();
    else if (visible() === 'controls') back();
    else if (first.y > innerHeight - 64) show('home');
  }
}, {passive:true});
document.addEventListener('DOMContentLoaded', () => {
  chooseWallpapers();
  appearance();
  show('lock');
  // Match the minute boundary without waking the shell once per second.
  function minute() {
    tick();
    setTimeout(minute, 60040-Date.now()%60000);
  }
  minute();
});
