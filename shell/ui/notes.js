'use strict';
// Note text stays in this offline view. Import the original scratchpad on first
// use without overwriting it, and publish each change in one storage operation.
const note = (() => {
  const store = 'notes-v1', limit = 4096;
  const editor = $('note'), copy = $('note-text'), caret = $('caret');
  let entries, current, cursor = 0, editing = true, saved = true, confirming = false;
  let deleted = null, confirmTimeout, lastEdit = 0, lastKind = '';
  const history = [];
  let query = '', finding = false;
  function fresh() { return {text:'', modified:Date.now()}; }
  const raw = read(store, null);
  let damaged = false;
  try {
    const parsed = JSON.parse(raw);
    if (raw !== null) {
      if (!Array.isArray(parsed) || !parsed.every(n => typeof n?.text === 'string' && Number.isFinite(n.modified)))
        throw new Error('Invalid notes');
      entries = parsed;
    }
  } catch { damaged = true; }
  if (!entries) entries = [{text:read('scratchpad',''),modified:Date.now()}];
  current = entries[0] || null;
  cursor = current?.text.length || 0;
  function save() {
    saved = !damaged && write(store,JSON.stringify(entries));
    if (!saved) toast('Couldn’t save notes. Changes are in memory only.');
  }
  function cancelDelete() {
    clearTimeout(confirmTimeout);
    confirming = false;
    document.querySelector('[data-do="note-delete"]').textContent = 'Delete';
  }
  function leave() {
    cancelDelete();
    lastKind = '';
  }
  function position(reveal) {
    caret.hidden = !editing;
    if (!editing || visible() !== 'notes' || !current) return;
    const range = document.createRange();
    range.setStart(copy.firstChild, cursor);
    range.collapse(true);
    const bounds = editor.getBoundingClientRect(), rect = range.getBoundingClientRect();
    const top = rect.top-bounds.top+editor.scrollTop;
    caret.style.left = Math.min(editor.clientWidth-2,Math.max(0,rect.left-bounds.left))+'px';
    caret.style.top = Math.max(0,top)+'px';
    if (reveal) {
      if (top+29 > editor.scrollTop+editor.clientHeight) editor.scrollTop = top+29-editor.clientHeight;
      if (top < editor.scrollTop) editor.scrollTop = Math.max(0,top-4);
    }
  }
  function draw(reveal=true) {
    $('editor').hidden = false;
    $('library').hidden = true;
    $('keys').hidden = !editing;
    $('edit').textContent = editing ? 'Done' : 'Edit';
    $('undo').disabled = !history.length;
    editor.classList.toggle('empty', !current.text);
    editor.setAttribute('aria-readonly',String(!editing));
    const content = current.text+'\u200b';
    if (copy.textContent !== content) copy.textContent = content;
    const remaining = limit-current.text.length;
    $('saved').textContent = damaged || !saved ? 'In memory only' :
      remaining < 100 ? Math.max(0,remaining)+' characters left' :
      current.text ? 'Saved on this phone' : 'New note';
    position(reveal);
  }
  function place(x,y) {
    if (!current) return;
    cancelDelete();
    lastKind = '';
    const range = document.caretRangeFromPoint(x,y);
    if (range?.startContainer === copy.firstChild)
      cursor = Math.min(current.text.length,range.startOffset);
    else cursor = y < copy.getBoundingClientRect().top ? 0 : current.text.length;
    editing = true;
    draw();
  }
  function key(value) {
    if (!$('library').hidden) {
      if (!finding) return;
      if (value === 'return') return find(false);
      if (value === 'left' || value === 'right') return;
      if (value === 'delete') query = query.slice(0,-1);
      else if (query.length < 96) query += value === 'space' ? ' ' : value;
      return listNotes();
    }
    if (!current || !editing) return;
    cancelDelete();
    const text = current.text;
    const prev = Math.max(0,cursor-(/[\uDC00-\uDFFF]/.test(text.charAt(cursor-1)) ? 2 : 1));
    if (value === 'left' || value === 'right') {
      cursor = value === 'left' ? prev : Math.min(text.length,cursor+(text.codePointAt(cursor)>65535 ? 2 : 1));
      lastKind = '';
      return position(true);
    }
    const erase = value === 'delete';
    if (erase && !cursor) return;
    if (!erase && text.length >= limit) return toast('This note is full');
    const kind = erase ? 'erase' : 'type', now = performance.now();
    if (lastKind !== kind || now-lastEdit > 900 || value === 'return') {
      history.push({text,cursor});
      if (history.length > 50) history.shift();
    }
    lastEdit = now;
    lastKind = value === 'space' || value === 'return' ? '' : kind;
    if (erase) {
      current.text = text.slice(0,prev)+text.slice(cursor);
      cursor = prev;
    } else {
      const c = value === 'return' ? '\n' : value === 'space' ? ' ' : value;
      current.text = text.slice(0,cursor)+c+text.slice(cursor);
      cursor += c.length;
      if (value === 'return' || (value === 'space' && /[.!?] $/.test(current.text.slice(0,cursor))))
        notesBoard.capitalize();
    }
    current.modified = Date.now();
    if (entries[0] !== current) {
      entries.splice(entries.indexOf(current),1);
      entries.unshift(current);
    }
    save();
    draw();
  }
  function listNotes() {
    const list = $('note-list'), filter = query.trim().toLowerCase();
    const label = $('query');
    label.textContent = query || 'Search notes';
    label.classList.toggle('entered', !!query);
    if (query) label.scrollLeft = label.scrollWidth;
    $('clear-query').hidden = !query;
    list.replaceChildren();
    let count = 0;
    if (deleted) {
      const undo = document.createElement('button');
      undo.dataset.do = 'note-restore';
      undo.className = 'restore';
      undo.textContent = 'Undo delete';
      list.append(undo);
    }
    entries.forEach((n,i) => {
      if (filter && !n.text.toLowerCase().includes(filter)) return;
      count++;
      const b = document.createElement('button'), title = document.createElement('strong');
      const detail = document.createElement('small');
      b.dataset.noteId = String(i);
      const lines = n.text.trim().split(/\n+/);
      title.textContent = lines.shift() || 'Untitled note';
      const preview = filter ? lines.find(s => s.toLowerCase().includes(filter)) : lines[0];
      detail.textContent = new Date(n.modified).toLocaleDateString('en-US',{month:'short',day:'numeric'})
        +' · '+(preview || (n.text.length+(n.text.length===1?' character':' characters')));
      b.append(title, detail);
      list.append(b);
    });
    $('note-count').textContent = count+(filter ? count === 1 ? ' match' : ' matches' : count === 1 ? ' note' : ' notes');
    if (!count) {
      const empty = document.createElement('p');
      empty.textContent = filter ? 'No matching notes.' : 'Tap New note to start writing.';
      list.append(empty);
    }
    list.scrollTop = 0;
  }
  function find(on) {
    finding = on;
    $('library').classList.toggle('finding', on);
    $('find-done').hidden = !on;
    $('keys').hidden = !on;
    notesBoard.reset();
    listNotes();
  }
  function library() {
    leave();
    $('editor').hidden = true;
    $('library').hidden = false;
    query = '';
    find(false);
  }
  function choose(n) {
    finding = false;
    leave();
    current = n;
    cursor = n.text.length;
    history.length = 0;
    editing = true;
    notesBoard.reset();
    if (!current.text) notesBoard.capitalize();
    draw();
  }
  function action(b) {
    if (b.dataset.noteId != null) { choose(entries[+b.dataset.noteId]); return true; }
    if (b.dataset.do !== 'note-delete') cancelDelete();
    switch (b.dataset.do) {
      case 'note-find': find(true); break;
      case 'note-find-done': find(false); break;
      case 'note-clear': query = ''; listNotes(); break;
      case 'note-new': {
        let blank = entries.find(n => !n.text);
        if (!blank) { blank = fresh(); entries.unshift(blank); save(); }
        choose(blank);
        break;
      }
      case 'note-list': library(); break;
      case 'note-edit': editing = !editing; draw(editing); break;
      case 'note-undo': {
        const prev = history.pop();
        if (prev) {
          current.text = prev.text;
          cursor = prev.cursor;
          current.modified = Date.now();
          lastKind = '';
          save();
          draw();
        }
        break;
      }
      case 'note-delete':
        if (!confirming) {
          confirming = true;
          b.textContent = 'Confirm delete';
          confirmTimeout = setTimeout(cancelDelete,3200);
        } else {
          deleted = current;
          entries.splice(entries.indexOf(current),1);
          current = null;
          history.length = 0;
          save();
          library();
        }
        break;
      case 'note-restore':
        if (deleted) {
          entries.unshift(deleted);
          deleted = null;
          save();
          choose(entries[0]);
        }
        break;
      default: return false;
    }
    return true;
  }
  function open(from) {
    if (from === 'controls' && !$('library').hidden) return;
    if (!current) return library();
    if (!current.text) notesBoard.capitalize();
    draw(from !== 'controls');
  }
  function back() {
    if (!$('library').hidden && finding) { find(false); return true; }
    if (!$('library').hidden || !current || !editing) return false;
    editing = false;
    draw(false);
    return true;
  }
  function lock() {
    leave();
    deleted = null;
    query = '';
    finding = false;
    history.length = 0;
    notesBoard.reset();
    editing = true;
  }
  return {open, leave, key, place, action, back, lock};
})();
