// Copyright 2026 Phinomenon Inc.
// Licensed under the Apache License, Version 2.0; see the LICENSE file.

// Mac's sizes: BMV = BookmarkManagerViewController.swift, CELL =
// BookmarkManagerCellView.swift. The heading 28 bold, 24 from the left and
// the top (BMV:80-89, :201-210), the Space beside it 13 medium, at most 160
// wide (BMV:216-219, :293), rows 30 high, a split 29 for each page
// (BMV:75-78, :1503-1509), 13 px text (CELL:184-187), each level 18 further
// in (BMV:418), Address 160 wider than Website and both at least 100
// (BMV:68-73, :442-462).
import { afterEach, expect, test } from 'vitest';
import history from '../history/history.css?raw';
import raw from './bookmarks.css?raw';

afterEach(() => {
  document.head.replaceChildren();
  document.body.replaceChildren();
});

/** The computed style of an element with `className`. */
function styleOf(className: string): CSSStyleDeclaration {
  const style = document.createElement('style');
  style.textContent = raw;
  document.head.append(style);
  const element = document.createElement('div');
  element.className = className;
  document.body.append(element);
  return getComputedStyle(element);
}

test("the heading and the rows have Mac's sizes", () => {
  expect(styleOf('bookmarks-page').paddingTop).toBe('24px');
  expect(styleOf('bookmarks-page').paddingLeft).toBe('24px');
  expect(styleOf('bookmarks-title').fontSize).toBe('28px');
  expect(styleOf('bookmarks-title').fontWeight).toBe('700');
  expect(styleOf('bookmarks-space-name').maxWidth).toBe('160px');
  expect(styleOf('bookmarks-space-name').fontWeight).toBe('500');
  expect(styleOf('bookmarks-row').height).toBe('30px');
  expect(raw).toContain('height: calc(var(--lanes) * 29px)');
  expect(raw).toContain('calc(var(--level) * 18px)');
});

test('Address starts 160 wider than Website, both at least 100', () => {
  expect(raw).toContain('grid-template-columns: max(100px, calc(50% - 80px)) minmax(100px, 1fr)');
});

test('an emoji Space icon is drawn in colour', () => {
  expect(raw).toMatch(/\.space-emoji \{[^}]*font-variant-emoji: emoji/);
});

test('a selected row has the colour of a selected History row, in both appearances', () => {
  const selected = (css: string) => [...css.matchAll(/--selected: ([^;]+);/g)].map(([, c]) => c);
  expect(selected(raw)).toHaveLength(2);
  expect(selected(raw)).toEqual(selected(history));
  expect(raw).toMatch(/\.bookmarks-row\[aria-selected='true'\] \{\s*background: var\(--selected\)/);
});
