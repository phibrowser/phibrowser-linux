// Copyright 2026 Phinomenon Inc.
// Licensed under the Apache License, Version 2.0; see the LICENSE file.

import { describe, expect, it } from 'vitest';
import expandFixture from '../../../protocol/fixtures/bookmarks-to-client/expand.json';
import treeFixture from '../../../protocol/fixtures/client-to-bookmarks/tree.json';
import { encodeBookmarksMessage, parseBookmarksMessage } from './bookmarks-protocol';

const ROW = {
  guid: 'f1',
  parent: '',
  title: 'Reading',
  url: '',
  folder: true,
  expanded: false,
};
const tree = (rows: unknown, more: Record<string, unknown> = {}) =>
  JSON.stringify({ v: 1, type: 'bookmarks_tree', rows, ...more });

describe('parseBookmarksMessage', () => {
  it('reads the tree the client sends', () => {
    expect(parseBookmarksMessage(JSON.stringify(treeFixture))).toEqual({
      type: 'bookmarks_tree',
      rows: treeFixture.rows,
    });
    expect(parseBookmarksMessage(tree([]))).toEqual({ type: 'bookmarks_tree', rows: [] });
  });

  it.each([
    ['not a string', 7],
    ['not JSON', 'nope'],
    ['not an object', '[]'],
    ['another version', tree([ROW], { v: 2 })],
    ['an unknown type', tree([ROW], { type: 'bookmarks_other' })],
    ['no rows', tree(undefined)],
    ['a row that is no object', tree([7])],
    ['a guid of another kind', tree([{ ...ROW, guid: 1 }])],
    ['no title', tree([{ ...ROW, title: undefined }])],
    ['a folder mark of another kind', tree([{ ...ROW, folder: 'yes' }])],
    ['an open mark of another kind', tree([{ ...ROW, expanded: 1 }])],
  ])('drops %s', (_name, raw) => {
    expect(parseBookmarksMessage(raw)).toBeNull();
  });
});

describe('encodeBookmarksMessage', () => {
  it('writes the message the client reads', () => {
    expect(
      JSON.parse(encodeBookmarksMessage({ type: 'bookmarks_expand', guid: 'f1', expanded: true })),
    ).toEqual(expandFixture);
  });
});
