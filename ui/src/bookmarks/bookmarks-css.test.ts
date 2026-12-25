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

test('Address starts 160 wider than Website, both at least 100, whatever the drag', () => {
  expect(raw).toContain(
    '--website-width: clamp(100px, calc(50% - 80px + var(--column-shift, 0px)), calc(100% - 100px))',
  );
  expect(raw).toContain('grid-template-columns: var(--website-width) minmax(100px, 1fr)');
  // The narrow rule is as it was.
  expect(raw).toContain('grid-template-columns: minmax(0, 3fr) minmax(0, 2fr)');
});

test('the column handle is 8 wide on the border, with the resize cursor', () => {
  expect(styleOf('bookmarks-resize').cursor).toBe('col-resize');
  expect(styleOf('bookmarks-resize').width).toBe('8px');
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

// Mac BookmarkManagerViewController.swift:81-88, :306-400: the field is 224
// wide beside the New Folder button; under 600 the controls are a row of
// their own and the field takes the room left, at least 120; under 300 the
// button is its icon.
/** The rules of the first `@media` block whose condition is `condition`, as text. */
function mediaBlock(condition: string): string {
  const start = raw.indexOf(`@media (${condition})`);
  expect(start, `no @media (${condition})`).toBeGreaterThan(-1);
  let depth = 0;
  for (let at = raw.indexOf('{', start); at < raw.length; at++) {
    if (raw[at] === '{') depth++;
    else if (raw[at] === '}' && --depth === 0) return raw.slice(raw.indexOf('{', start) + 1, at);
  }
  throw new Error('open @media block');
}
/** The declarations of the rule for `selector` in `css`. */
function rule(css: string, selector: string): string {
  const found = new RegExp(
    `(?:^|\\n)\\s*${selector.replace(/[.*+?^${}()|[\]\\]/g, '\\$&')}\\s*\\{([^}]*)\\}`,
  ).exec(css);
  expect(found, `no rule for ${selector}`).not.toBeNull();
  return found![1]!;
}

test('the search field is 224 wide beside the New Folder button', () => {
  expect(styleOf('bookmarks-search').width).toBe('224px');
  expect(styleOf('bookmarks-search').flexShrink).toBe('1');
  expect(rule(raw, '.bookmarks-controls')).toContain('margin-inline-start: auto');
});

test('under 600 px the controls are a row of their own and the field takes the room left', () => {
  const narrow = mediaBlock('width < 600px');
  expect(rule(raw, '.bookmarks-header')).not.toContain('flex-wrap');
  expect(rule(narrow, '.bookmarks-header')).toContain('flex-wrap: wrap');
  expect(rule(narrow, '.bookmarks-controls')).toMatch(/flex: 1 1 100%/);
  expect(rule(narrow, '.bookmarks-search')).toMatch(/flex: 1 1 0/);
  expect(rule(narrow, '.bookmarks-search')).toContain('width: auto');
  expect(rule(narrow, '.bookmarks-search')).toContain('min-width: 120px');
});

test('the field cannot leave the header: it shrinks, and the button does not', () => {
  expect(rule(raw, '.bookmarks-search')).toContain('min-width: 0');
  expect(rule(raw, '.bookmarks-controls')).toContain('min-width: 0');
  expect(rule(raw, '.bookmarks-new-folder')).toContain('flex: none');
  expect(rule(raw, '.bookmarks-search input')).toContain('min-width: 0');
});

test('under 300 px the button is its icon, still named by its text', () => {
  expect(rule(raw, '.bookmarks-new-folder-icon')).toContain('display: none');
  const narrow = mediaBlock('width < 300px');
  expect(rule(narrow, '.bookmarks-new-folder-icon')).toContain('display: block');
  expect(rule(narrow, '.bookmarks-new-folder-text')).toContain('position: absolute');
  expect(rule(narrow, '.bookmarks-new-folder-text')).not.toContain('display: none');
});

test('where both columns at their least would not fit, the list does not scroll sideways', () => {
  // 100 + 100 and the page's two insets of 24.
  const narrow = mediaBlock('width < 248px');
  expect(rule(narrow, '.bookmarks-heads,\n  .bookmarks-row')).toContain(
    'minmax(0, 3fr) minmax(0, 2fr)',
  );
});
