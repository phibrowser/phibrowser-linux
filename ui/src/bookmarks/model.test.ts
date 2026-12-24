// Copyright 2026 Phinomenon Inc.
// Licensed under the Apache License, Version 2.0; see the LICENSE file.

import { describe, expect, test } from 'vitest';
import type { BookmarkRow } from '../bridge/bookmarks-protocol';
import { ancestorsOf, lanesOf, searchRows, shownAddress, shownRows, visibleRows } from './model';

const folder = (guid: string, parent: string, expanded: boolean): BookmarkRow => ({
  guid,
  parent,
  title: guid,
  url: '',
  folder: true,
  expanded,
  panes: [],
  layout: '',
  saved_title: guid,
});
const page = (guid: string, parent: string): BookmarkRow => ({
  guid,
  parent,
  title: guid,
  url: `https://${guid}.example/`,
  folder: false,
  expanded: false,
  panes: [],
  layout: '',
  saved_title: guid,
});
const shown = (rows: readonly BookmarkRow[]) =>
  visibleRows(rows).map(({ row, level }) => `${String(level)}:${row.guid}`);

test('a closed folder hides everything inside it, an open one shows it one level in', () => {
  const rows = (a: boolean, b: boolean) => [
    folder('a', '', a),
    folder('b', 'a', b),
    page('x', 'b'),
    page('y', 'a'),
    page('z', ''),
  ];
  expect(shown(rows(true, true))).toEqual(['0:a', '1:b', '2:x', '1:y', '0:z']);
  expect(shown(rows(true, false))).toEqual(['0:a', '1:b', '1:y', '0:z']);
  // Open inside a closed folder: not to be seen.
  expect(shown(rows(false, true))).toEqual(['0:a', '0:z']);
});

test('each folder is followed by what is in it when siblings come together', () => {
  expect(
    shown([folder('a', '', true), folder('b', '', true), page('x', 'a'), page('y', 'b')]),
  ).toEqual(['0:a', '1:x', '0:b', '1:y']);
});

test('no rows, and a row whose folder is not there', () => {
  expect(shown([])).toEqual([]);
  expect(shown([page('x', 'gone'), page('y', '')])).toEqual(['0:y']);
});

// Mac BookmarkManagerCellView.swift:424-425: bookmark.children.count.
test('a folder counts what is directly in it, open or closed', () => {
  const rows = [
    folder('a', '', false),
    folder('b', 'a', true),
    page('x', 'b'),
    page('y', 'b'),
    page('z', 'a'),
    folder('e', '', true),
  ];
  expect(visibleRows(rows).map((shownRow) => shownRow.childCount)).toEqual([2, 0]);
});

// Mac BookmarkManagerCellView.swift:215-222: at most four.
test('a split bookmark has a lane for each page, any other row one', () => {
  const pane = (title: string) => ({ title, url: `https://${title}.example/` });
  expect(lanesOf(page('x', ''))).toEqual([{ title: 'x', url: 'https://x.example/' }]);
  expect(lanesOf({ ...page('x', ''), panes: [pane('p'), pane('q')] })).toEqual([
    pane('x'),
    pane('p'),
    pane('q'),
  ]);
  expect(
    lanesOf({ ...page('x', ''), panes: ['p', 'q', 'r', 's'].map(pane) }).map((lane) => lane.title),
  ).toEqual(['x', 'p', 'q', 'r']);
});

// Mac URLProcessor.swift:105-109.
test('an internal address is shown as phi://, any other as it is', () => {
  expect(shownAddress('chrome://settings/')).toBe('phi://settings/');
  expect(shownAddress('chrome://newtab/')).toBe('phi://newtab/');
  expect(shownAddress('about:blank')).toBe('about:blank');
  expect(shownAddress('https://a.example/?u=chrome://x')).toBe('https://a.example/?u=chrome://x');
});

// Mac BookmarkManagerProjection.swift:71-72, :109-123, :157-172.
describe('a search', () => {
  const tree = [
    folder('a', '', false),
    { ...page('x', 'a'), title: 'Caf\u00e9 Menu', url: 'https://x.example/' },
    folder('b', 'a', false),
    { ...page('y', 'b'), title: 'Other', url: 'https://y.example/menu' },
    { ...folder('menus', '', true), title: 'Menus' },
    { ...page('z', 'menus'), title: 'Z', url: 'https://z.example/' },
  ];
  const guids = (query: string) => searchRows(tree, query).map(({ row }) => row.guid);

  test('lists every match flat, in the order of the tree, closed folders included', () => {
    expect(guids('menu')).toEqual(['x', 'y', 'menus']);
    expect(searchRows(tree, 'menu').map(({ level }) => level)).toEqual([0, 0, 0]);
  });

  test('lists a folder that matches without what is in it, and the folders above a match not', () => {
    expect(guids('menus')).toEqual(['menus']);
    expect(guids('other')).toEqual(['y']);
    // The count of its items is still the folder's own.
    expect(searchRows(tree, 'menus')[0]?.childCount).toBe(1);
  });

  test('folds case and diacritics on both sides', () => {
    expect(guids('CAFE')).toEqual(['x']);
    expect(guids('caf\u00e9')).toEqual(['x']);
    expect(guids('cafe\u0301')).toEqual(['x']);
    expect(guids('\u00c9 men')).toEqual(['x']);
  });

  test('looks at the name, the address and every page of a split', () => {
    const split = {
      ...page('s', ''),
      title: 'First',
      url: 'https://first.example/',
      panes: [
        { title: 'Second', url: 'https://second.example/' },
        { title: 'Third', url: 'https://third.example/deep' },
      ],
    };
    const rows = [split, page('q', '')];
    const found = (query: string) => searchRows(rows, query).map(({ row }) => row.guid);
    for (const query of ['first', 'first.example', 'second', 'second.example', 'third', 'deep']) {
      expect(found(query)).toEqual(['s']);
    }
    expect(found('fourth')).toEqual([]);
  });

  test('ignores blanks around the query, and a query of blanks is the tree', () => {
    expect(shownRows(tree, '  menu\n ').map(({ row }) => row.guid)).toEqual(['x', 'y', 'menus']);
    expect(shownRows(tree, ' \n\t ')).toEqual(visibleRows(tree));
    expect(shownRows(tree, '')).toEqual(visibleRows(tree));
  });
});

test('the folders above a row, the outermost first', () => {
  const rows = [folder('a', '', false), folder('b', 'a', false), page('x', 'b'), page('y', '')];
  expect(ancestorsOf(rows, 'x').map(({ guid }) => guid)).toEqual(['a', 'b']);
  expect(ancestorsOf(rows, 'y')).toEqual([]);
  expect(ancestorsOf(rows, 'gone')).toEqual([]);
});
