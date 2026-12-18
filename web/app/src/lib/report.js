// "Report a problem": the recent log, to paste into an issue (fits GitHub's ~65 KB issue body). Report.kt's cut.
export const REPORT_WINDOW_MS = 600000;
export const REPORT_MAX_BYTES = 60000;

const enc = new TextEncoder();

/** The newest lines within windowMs of the last one (times[i]: Date.now() of lines[i]) and maxBytes in all, oldest first. */
export function cutLog(lines, times, windowMs = REPORT_WINDOW_MS, maxBytes = REPORT_MAX_BYTES) {
  const out = [];
  let bytes = 0;
  for (let i = lines.length - 1; i >= 0; i--) {
    if (times.at(-1) - times[i] > windowMs) break;
    bytes += enc.encode(lines[i]).length + 1;
    if (bytes > maxBytes) break;
    out.push(lines[i]);
  }
  return out.reverse();
}

/** One code block, so GitHub and chat apps show it as one. */
export const reportText = (header, lines) => ['```', header, ...lines, '```'].join('\n');
