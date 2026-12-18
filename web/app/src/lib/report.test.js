// the same cut as android/app/src/test/java/com/kepyur/app/ReportTest.kt, over the page's in-memory lines
import { test, expect } from 'vitest';
import { cutLog, reportText } from './report.js';

test('keeps_last_ten_minutes', () => {
  expect(cutLog(['old', 'edge', 'new'], [0, 300000, 900000])).toEqual(['edge', 'new']);
});

test('size_cap_keeps_newest', () => {
  const lines = Array.from({ length: 100 }, (_, i) => `n${i}`.padEnd(100, '.'));
  const out = cutLog(lines, lines.map(() => 0), 600000, 1000);
  expect(out.reduce((n, l) => n + l.length + 1, 0)).toBeLessThanOrEqual(1000);
  expect(out.at(-1)).toBe(lines.at(-1));
});

test('empty_log_still_has_header', () => {
  expect(reportText('Kepyur dev', cutLog([], []))).toBe('```\nKepyur dev\n```');
});

test('report_is_one_code_block', () => {
  expect(reportText('H', ['a', 'b'])).toBe('```\nH\na\nb\n```');
});
