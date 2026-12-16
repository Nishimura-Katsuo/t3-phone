'use strict';
// Wall-clock deadlines survive display sleep. Update only a visible readout.
// The phone has no speaker output, so countdowns use a persistent visual alert.
const clockUI = (() => {
  const key = 'clock-v1', hour = 3600000, minute = 60000;
  const watch = {elapsed:0, since:0, laps:[]};
  const timer = {duration:5*minute, remaining:5*minute, until:0};
  let tool = 'stopwatch', nextTick;
  const max = 24*hour - 1000;
  try {
    const saved = JSON.parse(read(key, 'null'));
    const valid = n => Number.isSafeInteger(n) && n >= 0;
    if (saved && valid(saved.watch.elapsed) && valid(saved.watch.since) &&
        Array.isArray(saved.watch.laps) && saved.watch.laps.every(valid) &&
        valid(saved.timer.duration) && saved.timer.duration <= max &&
        valid(saved.timer.remaining) && saved.timer.remaining <= max && valid(saved.timer.until)) {
      Object.assign(watch, saved.watch);
      Object.assign(timer, saved.timer);
      if (saved.tool === 'countdown') tool = 'countdown';
    }
  } catch { /* Ignore a malformed local preference. */ }
  function save() {
    if (!write(key, JSON.stringify({watch,timer,tool}))) toast('Clock changes kept in memory only');
  }
  function fmt(ms, tenths=false, includeHours=false) {
    const sec = Math.floor(ms/1000);
    const h = Math.floor(sec/3600);
    return (h || includeHours ? pad(h)+':' : '') + pad(Math.floor(sec/60)%60) + ':' +
      pad(sec%60) + (tenths ? '.'+Math.floor(ms/100)%10 : '');
  }
  const elapsed = () => watch.elapsed + (watch.since ? Math.max(0,Date.now()-watch.since) : 0);
  const left = () => timer.until ? Math.max(0,timer.until-Date.now()) : timer.remaining;
  function renderLaps() {
    const list = $('laps');
    list.replaceChildren();
    watch.laps.forEach((ms,i) => {
      const row = document.createElement('div');
      row.className = 'line';
      for (const value of ['Lap '+(i+1), '+'+fmt(ms-(watch.laps[i-1]||0),true), fmt(ms,true)]) {
        const cell = document.createElement('span');
        cell.textContent = value;
        row.append(cell);
      }
      list.prepend(row);
    });
    list.scrollTop = 0;
  }
  function update() {
    clearTimeout(nextTick);
    if (!active) return;
    const page = visible(), atClock = page === 'clock', atHome = page === 'home' || page === 'lock';
    const counting = tool === 'countdown', rest = left(), ms = elapsed();
    const remaining = fmt(Math.ceil(rest/1000)*1000, false, true);
    if (timer.until && !rest) {
      timer.until = timer.remaining = 0;
      save();
      send('invalidate');
    }
    const done = !rest && timer.duration > 0;
    const alert = $('timer-alert');
    alert.hidden = !done || atHome || locked || (atClock && counting);
    document.body.classList.toggle('timer-due', !alert.hidden);
    if (atHome) {
      const label = done ? 'Timer finished' : timer.until ? 'Timer  ·  '+remaining :
        watch.since ? 'Stopwatch  ·  '+fmt(ms) : '';
      all('[data-activity]').forEach(b => {
        b.hidden = !label;
        if (b.textContent !== label) b.textContent = label;
        b.classList.toggle('due', done);
      });
    }
    if (atClock && counting) {
      $('duration-clock').textContent = remaining;
      $('duration-clock').classList.toggle('due', done);
      const progress = $('time-meter');
      progress.hidden = !timer.duration || (!timer.until && rest === timer.duration);
      progress.firstElementChild.style.width = Math.min(100, 100*rest/(timer.duration || 1))+'%';
      $('timer-toggle').textContent = done ? 'Restart' : timer.until ? 'Pause' :
        timer.remaining === timer.duration ? 'Start' : 'Resume';
      $('timer-toggle').disabled = !timer.duration;
      $('timer-reset').textContent = done ? 'Dismiss' : 'Reset';
      $('timer-reset').disabled = !timer.until && timer.remaining === timer.duration;
      $('timer-hint').textContent = done ? 'Time’s up' : 'Silent timer · Time left shows on the lock screen.';
      all('[data-adjust], [data-minutes]').forEach(b => {
        b.disabled = !!timer.until;
        if (b.dataset.minutes) select(b, timer.duration === +b.dataset.minutes*minute);
      });
    }
    if (atClock && !counting) {
      $('timer').textContent = fmt(ms,true);
      $('timer').classList.toggle('long', ms >= hour);
    }
    if (atClock && !counting && watch.since) nextTick = setTimeout(update,100-ms%100);
    else if (timer.until && ((atClock && counting) || atHome)) nextTick = setTimeout(update,rest%1000+12);
    else if (atHome && watch.since) nextTick = setTimeout(update,1010-ms%1000);
    else if (timer.until) nextTick = setTimeout(update, rest+5);
  }
  function refresh() {
    for (const id of ['stopwatch','countdown']) {
      $(id).hidden = tool !== id;
      select(document.querySelector('[data-do="'+id+'"]'), tool === id);
    }
    $('start').textContent = watch.since ? 'Pause' : watch.elapsed ? 'Resume' : 'Start';
    $('lap').textContent = watch.since ? 'Lap' : 'Reset';
    $('lap').disabled = watch.since ? watch.laps.length >= 99 : !watch.elapsed;
    update();
  }
  function activity() {
    return timer.until || (timer.duration && !timer.remaining ? -1 : watch.since);
  }
  function action(b) {
    const before = activity();
    if (b.dataset.adjust || b.dataset.minutes) {
      if (timer.until) return true;
      const newTime = b.dataset.minutes ? +b.dataset.minutes*minute :
        Math.ceil(timer.remaining/1000)*1000 + +b.dataset.adjust*1000;
      timer.duration = timer.remaining = Math.min(max, Math.max(0,newTime));
    } else switch (b.dataset.do) {
      case 'stopwatch': case 'countdown': tool = b.dataset.do; break;
      case 'start':
        if (watch.since) { watch.elapsed = elapsed(); watch.since = 0; }
        else watch.since = Date.now();
        break;
      case 'lap':
        if (watch.since) watch.laps.push(elapsed());
        else { watch.elapsed = 0; watch.laps = []; }
        renderLaps();
        break;
      case 'timer-toggle':
        if (timer.until) { timer.remaining = left(); timer.until = 0; }
        else if (timer.duration) timer.until = Date.now() + (timer.remaining || timer.duration);
        break;
      case 'timer-reset':
        timer.until = 0;
        timer.remaining = timer.duration;
        break;
      default: return false;
    }
    save();
    if (activity() !== before) send('invalidate');
    refresh();
    return true;
  }
  function openActivity() {
    tool = timer.until || (timer.duration && !timer.remaining) ? 'countdown' : 'stopwatch';
  }
  $('zone').textContent = Intl.DateTimeFormat().resolvedOptions().timeZone.replaceAll('_',' ').split('/').pop() + ' · Local time';
  renderLaps();
  return {refresh,action,openActivity};
})();
