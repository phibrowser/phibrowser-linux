// Copyright 2026 Phinomenon Inc.
// Licensed under the Apache License, Version 2.0; see the LICENSE file.

// Mac's sizes: the heading 28 bold, 24 from the left and the top
// (BookmarkManagerViewController.swift:80-89, :201-210), rows 30 high
// (:75-78), 13 px text (BookmarkManagerCellView.swift:184-187), each level
// 18 further in (BookmarkManagerViewController.swift:418).
import { afterEach, expect, test } from 'vitest';
import raw from './bookmarks.css?raw';

afterEach(() => {
  document.head.replaceChildren();
  document.body.replaceChildren();
});

test("the heading and the rows have Mac's sizes", () => {
  const style = document.createElement('style');
  style.textContent = raw;
  document.head.append(style);
  const page = document.createElement('main');
  page.className = 'bookmarks-page';
  const title = document.createElement('h1');
  title.className = 'bookmarks-title';
  const row = document.createElement('div');
  row.className = 'bookmarks-row';
  page.append(title, row);
  document.body.append(page);
  expect(getComputedStyle(page).paddingTop).toBe('24px');
  expect(getComputedStyle(page).paddingLeft).toBe('24px');
  expect(getComputedStyle(title).fontSize).toBe('28px');
  expect(getComputedStyle(title).fontWeight).toBe('700');
  expect(getComputedStyle(row).height).toBe('30px');
  expect(raw).toContain('calc(var(--level) * 18px)');
});
