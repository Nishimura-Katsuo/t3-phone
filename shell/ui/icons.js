// Inline icons need no network, web font, or third-party icon runtime.
const glyphs = {
  search: '<circle cx="10" cy="10" r="6.7"/><path d="m15 15 6 6"/>',
  camera: '<path d="M4 6.5h3L9 4h6l2 2.5h3a2 2 0 0 1 2 2V18a2 2 0 0 1-2 2H4a2 2 0 0 1-2-2V8.5a2 2 0 0 1 2-2Z"/><circle cx="12" cy="13" r="4.3"/>',
  flip: '<path d="M4 9a8.4 8.4 0 0 1 14-3l2 3m0-5v5h-5m5 6a8.4 8.4 0 0 1-14 3l-2-3m0 5v-5h5"/><circle cx="12" cy="12" r="2.3"/>',
  motion: '<path d="m4 5 7 7-7 7m9-14 7 7-7 7"/>',
  lock: '<rect x="5" y="10" width="14" height="11" rx="3"/><path d="M8 10V7a4 4 0 0 1 8 0v3m-4 5v2"/>',
  power: '<path d="M12 2v10M6.7 5.3a9 9 0 1 0 10.6 0"/>',
  up: '<path d="m5 15 7-7 7 7"/>',
  next: '<path d="m9 5 7 7-7 7"/>',
  close: '<path d="m6 6 12 12M6 18 18 6"/>',
  torch: '<path d="M5 3h14v4l-3.5 5v8a1 1 0 0 1-1 1h-5a1 1 0 0 1-1-1v-8L5 7ZM5 7h14M12 14v2"/>',
  sliders: '<path d="M3 7h4m5 0h9M3 17h9m5 0h4"/><circle cx="9.5" cy="7" r="2.5"/><circle cx="14.5" cy="17" r="2.5"/>',
  wifi: '<path stroke-width="2.5" d="M2 8a15.3 15.3 0 0 1 20 0M5.5 12a10 10 0 0 1 13 0M9 16a4.6 4.6 0 0 1 6 0M12 19.5h.01"/>',
  offline: '<path d="m3 3 18 18M2 8q1.3-1.2 3.2-2M10 4.5Q17 3.5 22 8M5.5 12q1.3-1.2 3-1.7M15.6 10.4q1.5.6 2.9 1.6M9 16a4.6 4.6 0 0 1 6 0M12 19.5h.01"/>',
  sun: '<circle cx="12" cy="12" r="4.4"/><path d="M12 1.5v2m0 17v2M1.5 12h2m17 0h2M4.6 4.6 6 6m12 12 1.4 1.4M4.6 19.4 6 18M18 6l1.4-1.4"/>',
  moon: '<path d="M21 14a9 9 0 1 1-11-11 7.8 7.8 0 0 0 11 11Z"/>',
  bolt: '<path fill="currentColor" d="M14 2 5 14h6l-1 8 9-12h-6Z"/>',
  battery: '<rect x="2" y="6" width="18" height="12" rx="3"/><path d="M22.5 10v4M6 10v4m3-4v4m3-4v4"/>',
  terminal: '<rect x="2" y="4" width="20" height="16" rx="4"/><path d="m6 9 3 3-3 3m6 0h4"/>',
  notes: '<path d="M18 4H6a2 2 0 0 0-2 2v12a2 2 0 0 0 2 2h9l5-5V6a2 2 0 0 0-2-2Zm-3 16v-5h5M8 9h8m-8 4h3"/>',
  settings: '<circle cx="12" cy="12" r="3.6"/><path d="m10 2-.6 2.5-2 .9L5 4.5 2.8 8l1.9 1.9v4.2L2.8 16 5 19.5l2.4-.9 2 .9L10 22h4l.6-2.5 2-.9 2.4.9 2.2-3.5-1.9-1.9V9.9L21.2 8 19 4.5l-2.4.9-2-.9L14 2Z"/>',
  clock: '<circle cx="12" cy="12" r="9.5"/><path d="M12 6v6l4 2"/>',
  wallpaper: '<rect x="3" y="3" width="18" height="18" rx="4"/><circle cx="9" cy="9" r="2"/><path d="m4 18 5-4 3 2 5-6 4 4"/>',
  phone: '<rect x="5" y="2" width="14" height="20" rx="3.5"/><path d="M10 18h4"/>',
  temp: '<path d="M9 14V5a3 3 0 0 1 6 0v9a4.8 4.8 0 1 1-6 0ZM12 9v8"/>',
  memory: '<rect x="5" y="5" width="14" height="14" rx="2"/><path d="M9 2v3m6-3v3M9 19v3m6-3v3M2 9h3m-3 6h3m14-6h3m-3 6h3M9 9h6v6H9z"/>'
};
function icon(key) {
  return '<svg viewBox="0 0 24 24" fill="none" stroke="currentColor" stroke-width="1.85" stroke-linecap="round" stroke-linejoin="round" aria-hidden="true">' + glyphs[key] + '</svg>';
}
document.querySelectorAll('[data-icon]').forEach(node => { node.innerHTML = icon(node.dataset.icon); });
