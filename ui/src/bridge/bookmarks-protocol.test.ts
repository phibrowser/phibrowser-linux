// Copyright 2026 Phinomenon Inc.
// Licensed under the Apache License, Version 2.0; see the LICENSE file.

import { describe, expect, it } from 'vitest';
import deleteFixture from '../../../protocol/fixtures/bookmarks-to-client/delete.json';
import editorFixture from '../../../protocol/fixtures/bookmarks-to-client/editor.json';
import expandFixture from '../../../protocol/fixtures/bookmarks-to-client/expand.json';
import newFolderFixture from '../../../protocol/fixtures/bookmarks-to-client/new_folder.json';
import openFixture from '../../../protocol/fixtures/bookmarks-to-client/open.json';
import openNewTabFixture from '../../../protocol/fixtures/bookmarks-to-client/open_new_tab.json';
import renameFixture from '../../../protocol/fixtures/bookmarks-to-client/rename.json';
import setUrlFixture from '../../../protocol/fixtures/bookmarks-to-client/set_url.json';
import editFixture from '../../../protocol/fixtures/client-to-bookmarks/edit.json';
import iconsFixture from '../../../protocol/fixtures/client-to-bookmarks/icons.json';
import treeFixture from '../../../protocol/fixtures/client-to-bookmarks/tree.json';
import { encodeBookmarksMessage, parseBookmarksMessage } from './bookmarks-protocol';

const ROW = {
  guid: 'f1',
  parent: '',
  title: 'Reading',
  url: '',
  folder: true,
  expanded: false,
  panes: [],
  layout: '',
  saved_title: 'Reading',
};
const tree = (rows: unknown, more: Record<string, unknown> = {}) =>
  JSON.stringify({ v: 1, type: 'bookmarks_tree', rows, space: null, ...more });
const icons = (more: Record<string, unknown> = {}) =>
  JSON.stringify({ v: 1, type: 'bookmarks_icons', panel: 7, epoch: 3, ...more });

describe('parseBookmarksMessage', () => {
  it('reads the tree the client sends', () => {
    expect(parseBookmarksMessage(JSON.stringify(treeFixture))).toEqual({
      type: 'bookmarks_tree',
      rows: treeFixture.rows,
      space: treeFixture.space,
    });
    expect(parseBookmarksMessage(tree([]))).toEqual({
      type: 'bookmarks_tree',
      rows: [],
      space: null,
    });
  });

  it('reads where the icons are', () => {
    expect(parseBookmarksMessage(JSON.stringify(iconsFixture))).toEqual({
      type: 'bookmarks_icons',
      panel: 7,
      epoch: 3,
    });
  });

  it('reads which row is to be edited', () => {
    expect(parseBookmarksMessage(JSON.stringify(editFixture))).toEqual({
      type: 'bookmarks_edit',
      guid: 'f1',
    });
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
    ['no panes', tree([{ ...ROW, panes: undefined }])],
    ['a pane that is no object', tree([{ ...ROW, panes: ['x'] }])],
    ['a pane without a title', tree([{ ...ROW, panes: [{ url: 'x' }] }])],
    ['a pane without an address', tree([{ ...ROW, panes: [{ title: 'x' }] }])],
    ['a layout of another kind', tree([{ ...ROW, layout: 1 }])],
    ['no saved title', tree([{ ...ROW, saved_title: undefined }])],
    ['an edit of no row', JSON.stringify({ v: 1, type: 'bookmarks_edit' })],
    ['an edit of an empty guid', JSON.stringify({ v: 1, type: 'bookmarks_edit', guid: '' })],
    ['no word on the Space', tree([ROW], { space: undefined })],
    ['a Space without a name', tree([ROW], { space: { icon: '' } })],
    ['a Space without an icon', tree([ROW], { space: { name: 'Work' } })],
    ['icons of no panel', icons({ panel: 0 })],
    ['a panel of another kind', icons({ panel: '7' })],
    ['a panel that is no whole number', icons({ panel: 1.5 })],
    ['no epoch', icons({ epoch: undefined })],
    ['an epoch of 0', icons({ epoch: 0 })],
    ['an epoch that is no whole number', icons({ epoch: 1.5 })],
  ])('drops %s', (_name, raw) => {
    expect(parseBookmarksMessage(raw)).toBeNull();
  });
});

describe('encodeBookmarksMessage', () => {
  it('writes the messages the client reads', () => {
    expect(
      JSON.parse(encodeBookmarksMessage({ type: 'bookmarks_expand', guid: 'f1', expanded: true })),
    ).toEqual(expandFixture);
    expect(JSON.parse(encodeBookmarksMessage({ type: 'bookmarks_open', guid: 'b1' }))).toEqual(
      openFixture,
    );
    expect(
      JSON.parse(encodeBookmarksMessage({ type: 'bookmarks_open_new_tab', guids: ['b1'] })),
    ).toEqual(openNewTabFixture);
    expect(
      JSON.parse(encodeBookmarksMessage({ type: 'bookmarks_rename', guid: 'b1', title: 'News' })),
    ).toEqual(renameFixture);
    expect(
      JSON.parse(
        encodeBookmarksMessage({ type: 'bookmarks_set_url', guid: 'b1', url: 'news.example' }),
      ),
    ).toEqual(setUrlFixture);
    expect(
      JSON.parse(
        encodeBookmarksMessage({ type: 'bookmarks_new_folder', parent: 'f1', first: true }),
      ),
    ).toEqual(newFolderFixture);
    expect(JSON.parse(encodeBookmarksMessage({ type: 'bookmarks_editor', guid: 'b1' }))).toEqual(
      editorFixture,
    );
    expect(JSON.parse(encodeBookmarksMessage({ type: 'bookmarks_delete', guids: ['f1'] }))).toEqual(
      deleteFixture,
    );
  });
});
