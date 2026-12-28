// The keyboard in place of Android's touch. ctx: {dialogOpen: a dialog, panel or the guide is up, running: a window shows video}
export function keyAction(e, { dialogOpen, running }) {
  if (e.ctrlKey || e.metaKey || e.altKey) return null;
  if (e.key === 'Escape') return 'close';
  if (dialogOpen) return null;
  const key = e.key.toLowerCase();
  if (key === 'f') return 'fullscreen';
  if (key === 'h' && running) return 'hud';
  if (key === 's' && running) return 'stats';
  return null;
}
