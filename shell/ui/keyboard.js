'use strict';
// Independent modifiers and destinations. The shell never reads T3 input.
const keyNames = {shift:'Shift', delete:'Backspace', symbols:'Switch keyboard', left:'Left', right:'Right',
  hide:'Hide keyboard', return:'Return', esc:'Escape', tab:'Tab', space:'Space'};
function keyboard(id, emit) {
  const root = $(id), app = id === 't3keys';
  let shift = false, caps = false, symbols = false, lastShift = -Infinity;
  function draw() {
    root.replaceChildren();
    root.classList.toggle("symbols", symbols);
    function row() {
      const line = document.createElement('div');
      line.className = 'line';
      root.append(line);
      return (key, label=key, style='', alt='') => {
        const b = document.createElement('button');
        b.dataset.key = key;
        b.className = style;
        b.textContent = label;
        if (alt) b.dataset.alt = alt;
        const name = keyNames[key];
        if (name || alt) b.setAttribute('aria-label', (name || key) + (alt ? ', hold for '+alt : ''));
        if (key === 'shift') b.setAttribute('aria-pressed', String(shift || caps));
        line.append(b);
      };
    }
    function letters(chars, hints='') {
      const add = row();
      [...chars].forEach((c,i) => add(c,c,'',hints[i]));
    }
    const digits = row();
    for (const c of '1234567890') digits(c,c,'',c === '6' ? '^' : '');
    const upper = shift || caps;
    if (symbols) {
      letters('@#$%&-+()/');
      letters('=*_":;!?\'~');
    } else {
      letters(upper ? 'QWERTYUIOP' : 'qwertyuiop','@#$%&-+()/');
      letters(upper ? 'ASDFGHJKL' : 'asdfghjkl','*_":;!?\'=');
    }
    const third = row();
    if (symbols) {
      for (const c of '[]{}<>|\\`') third(c);
    } else {
      third('shift',caps ? '⇪' : '⇧',upper ? 'special on' : 'special');
      for (const c of upper ? 'ZXCVBNM' : 'zxcvbnm') third(c);
    }
    third('delete','⌫','special');
    const bottom = row();
    bottom('symbols',symbols ? 'ABC' : '?123','special mode');
    if (symbols) {
      if (app) { bottom('esc','Esc','special'); bottom('tab','Tab','special'); }
      bottom('left','←','special'); bottom('right','→','special');
    } else bottom(',',',','','\'');
    bottom('space','space','space');
    if (!symbols) bottom('.','.','','?');
    if (app) bottom('hide','⌄','special');
    bottom('return','↵','special enter',app ? 'newline' : '');
  }
  function type(key) {
    const now = performance.now();
    if (key === 'shift') {
      if (caps) caps = shift = false;
      else if (now-lastShift < 400) { caps = true; shift = false; }
      else shift = !shift;
      lastShift = caps ? -Infinity : now;
    } else {
      lastShift = -Infinity;
      if (key === 'symbols') symbols = !symbols;
      else {
        emit(key);
        if (symbols && key === 'space') symbols = false;
        else if (shift && /^[A-Z]$/.test(key)) shift = false;
        else return;
      }
    }
    draw();
  }
  draw();
  return {
    type,
    reset() { shift = caps = symbols = false; lastShift = -Infinity; draw(); },
    capitalize() { if (!caps) { shift = true; symbols = false; draw(); } }
  };
}
const codes = {delete:8, return:13, newline:10, hide:0, esc:27, tab:9, left:28, right:29, space:32};
const t3Board = keyboard('t3keys', k => send('key:' + (codes[k] ?? k.charCodeAt(0))));
const notesBoard = keyboard('keys', k => note.key(k));
window.t3Keyboard = shown => {
  if (!shown) {
    if (start?.board === t3Board) start = null;
    t3Board.reset();
  }
  $('t3keys').hidden = !shown;
};
function pressKey(s) {
  const b = s.hit, key = b.dataset.key;
  s.board = b.closest('#keys') ? notesBoard : t3Board;
  b.classList.add('pressed');
  s.anchor = s.x;
  const repeat = ['delete','left','right'].includes(key);
  if (!repeat && !b.dataset.alt) return;
  function hold() {
    if (start !== s || !active || visible() !== s.page || s.cancelled) return;
    s.used = true;
    s.board.type(b.dataset.alt || key);
    if (repeat) setTimeout(hold, 82);
    else b.classList.add("alternate");
  }
  setTimeout(hold, 430);
}
function moveKey(s,p) {
  if (Math.abs(p.clientY-s.y)>28 || (s.hit.dataset.key !== 'space' && Math.abs(p.clientX-s.x)>24))
    s.used = s.cancelled = true;
  if (s.cancelled || s.hit.dataset.key !== 'space') return;
  while (Math.abs(p.clientX-s.anchor) >= 14) {
    const right = p.clientX > s.anchor;
    s.used = true;
    s.board.type(right ? 'right' : 'left');
    s.anchor += right ? 14 : -14;
  }
}
