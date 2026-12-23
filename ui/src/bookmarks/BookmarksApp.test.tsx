// Copyright 2026 Phinomenon Inc.
// Licensed under the Apache License, Version 2.0; see the LICENSE file.

import { act, cleanup, fireEvent, render, screen } from '@testing-library/react';
import { afterEach, expect, test } from 'vitest';
import type {
  BookmarkRow,
  BookmarksClientMessage,
  BookmarksPageMessage,
} from '../bridge/bookmarks-protocol';
import { FakeBridge } from '../bridge/fake-page-bridge';
import { BookmarksApp } from './BookmarksApp';

afterEach(cleanup);

const rows = (expanded: boolean): BookmarkRow[] => [
  { guid: 'f1', parent: '', title: 'Reading', url: '', folder: true, expanded },
  {
    guid: 'b1',
    parent: 'f1',
    title: 'News',
    url: 'https://news.example/',
    folder: false,
    expanded: false,
  },
  {
    guid: 'b2',
    parent: '',
    title: 'Docs',
    url: 'https://docs.example/',
    folder: false,
    expanded: false,
  },
];

function start() {
  const bridge = new FakeBridge<BookmarksClientMessage, BookmarksPageMessage>();
  render(<BookmarksApp bridge={bridge} />);
  const deliver = (expanded: boolean) => {
    act(() => {
      bridge.deliver({ type: 'bookmarks_tree', rows: rows(expanded) });
    });
  };
  return { bridge, deliver };
}
const titles = () => screen.queryAllByRole('listitem').map((item) => item.textContent);

test('the page listens before it says ready, under the heading Bookmarks', () => {
  const { bridge } = start();
  expect(bridge.log).toEqual(['subscribe', 'ready']);
  expect(screen.getByRole('heading', { level: 1 }).textContent).toBe('Bookmarks');
  expect(titles()).toEqual([]);
});

test('it draws the tree it is sent, a level further in for what a folder holds', () => {
  const { deliver } = start();
  deliver(false);
  expect(titles()).toEqual(['Reading', 'Docs']);
  deliver(true);
  expect(titles()).toEqual(['Reading', 'News', 'Docs']);
  const levels = screen
    .getAllByRole('listitem')
    .map((item) => item.style.getPropertyValue('--level'));
  expect(levels).toEqual(['0', '1', '0']);
});

// Mac BookmarkManagerViewController.swift:1558-1564; the client decides, the
// page shows what comes back.
test('a folder asks to open or close and changes only with the next tree', () => {
  const { bridge, deliver } = start();
  deliver(false);
  const folder = screen.getByRole('button', { name: 'Reading' });
  expect(folder.getAttribute('aria-expanded')).toBe('false');
  fireEvent.click(folder);
  expect(bridge.sent).toEqual([{ type: 'bookmarks_expand', guid: 'f1', expanded: true }]);
  expect(titles()).toEqual(['Reading', 'Docs']);
  deliver(true);
  expect(folder.getAttribute('aria-expanded')).toBe('true');
  fireEvent.click(folder);
  expect(bridge.sent[1]).toEqual({ type: 'bookmarks_expand', guid: 'f1', expanded: false });
});

test('a page row does nothing', () => {
  const { bridge, deliver } = start();
  deliver(true);
  fireEvent.click(screen.getByText('News'));
  expect(bridge.sent).toEqual([]);
  expect(screen.getAllByRole('button')).toHaveLength(1);
});
