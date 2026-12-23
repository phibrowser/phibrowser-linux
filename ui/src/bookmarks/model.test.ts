// Copyright 2026 Phinomenon Inc.
// Licensed under the Apache License, Version 2.0; see the LICENSE file.

import { expect, test } from 'vitest';
import type { BookmarkRow } from '../bridge/bookmarks-protocol';
import { visibleRows } from './model';

const folder = (guid: string, parent: string, expanded: boolean): BookmarkRow => ({
  guid,
  parent,
  title: guid,
  url: '',
  folder: true,
  expanded,
});
const page = (guid: string, parent: string): BookmarkRow => ({
  guid,
  parent,
  title: guid,
  url: `https://${guid}.example/`,
  folder: false,
  expanded: false,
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
