// Copyright 2026 Phinomenon Inc.
// Licensed under the Apache License, Version 2.0; see the LICENSE file.

import { act, cleanup, fireEvent, render, screen, within } from '@testing-library/react';
import { afterEach, describe, expect, test } from 'vitest';
import type {
  BookmarkRow,
  BookmarksClientMessage,
  BookmarksPageMessage,
  BookmarksSpace,
} from '../bridge/bookmarks-protocol';
import { FakeBridge } from '../bridge/fake-page-bridge';
import { BookmarksApp } from './BookmarksApp';

afterEach(cleanup);

const folder = (guid: string, title: string, expanded: boolean, parent = ''): BookmarkRow => ({
  guid,
  parent,
  title,
  url: '',
  folder: true,
  expanded,
  panes: [],
  layout: '',
});
const page = (guid: string, title: string, url: string, parent = ''): BookmarkRow => ({
  guid,
  parent,
  title,
  url,
  folder: false,
  expanded: false,
  panes: [],
  layout: '',
});
const NEWS = 'https://news.example/';
const DOCS = 'chrome://docs/a?b=c';
const rows = (expanded: boolean): BookmarkRow[] => [
  folder('f1', 'Reading', expanded),
  page('b1', 'News', NEWS, 'f1'),
  page('b2', 'Docs', DOCS),
];

function start() {
  const bridge = new FakeBridge<BookmarksClientMessage, BookmarksPageMessage>();
  const { container } = render(<BookmarksApp bridge={bridge} />);
  const deliver = (tree: readonly BookmarkRow[], space: BookmarksSpace | null = null) => {
    act(() => {
      bridge.deliver({ type: 'bookmarks_tree', rows: tree, space });
    });
  };
  const icons = (panel: number, epoch: number) => {
    act(() => {
      bridge.deliver({ type: 'bookmarks_icons', panel, epoch });
    });
  };
  return { bridge, container, deliver, icons };
}
/** The rows below the column heads: the texts of each one's two cells. */
const cells = () =>
  screen
    .queryAllByRole('row')
    .slice(1)
    .map((row) =>
      within(row)
        .getAllByRole('cell')
        .map((cell) =>
          [...cell.querySelectorAll('.bookmarks-text')].map((text) => text.textContent),
        ),
    );
const titles = () => cells().map(([website]) => website?.join('|'));
const images = (root: HTMLElement) => [...root.querySelectorAll('img')];
const src = (panel: number, epoch: number, url: string) =>
  `/historyicon/${String(panel)}/${String(epoch)}/${encodeURIComponent(url)}.png`;

test('the page listens before it says ready, under the heading Bookmarks', () => {
  const { bridge, container } = start();
  expect(bridge.log).toEqual(['subscribe', 'ready']);
  expect(screen.getByRole('heading', { level: 1 }).textContent).toBe('Bookmarks');
  // Nothing is known yet: neither a list nor the word that it is empty.
  expect(screen.queryByRole('table')).toBeNull();
  expect(container.textContent).toBe('Bookmarks');
});

// Mac BookmarkManagerViewController.swift:392-414; the address
// BookmarkManagerCellView.swift:414-416.
test('two columns: the name, and the address or what a folder holds', () => {
  const { deliver } = start();
  deliver(rows(true));
  expect(screen.getAllByRole('columnheader').map((head) => head.textContent)).toEqual([
    'Website',
    'Address',
  ]);
  expect(cells()).toEqual([
    [['Reading'], ['1 item']],
    [['News'], [NEWS]],
    [['Docs'], ['phi://docs/a?b=c']],
  ]);
});

test('it draws the tree it is sent, a level further in for what a folder holds', () => {
  const { deliver } = start();
  deliver(rows(false));
  expect(titles()).toEqual(['Reading', 'Docs']);
  deliver(rows(true));
  expect(titles()).toEqual(['Reading', 'News', 'Docs']);
  const levels = screen
    .getAllByRole('row')
    .slice(1)
    .map((row) => row.style.getPropertyValue('--level'));
  expect(levels).toEqual(['0', '1', '0']);
});

// Mac BookmarkManagerViewController.swift:1558-1564; the client decides, the
// page shows what comes back.
test('a folder asks to open or close and changes only with the next tree', () => {
  const { bridge, deliver } = start();
  deliver(rows(false));
  const button = screen.getByRole('button', { name: 'Reading' });
  expect(button.getAttribute('aria-expanded')).toBe('false');
  fireEvent.click(button);
  expect(bridge.sent).toEqual([{ type: 'bookmarks_expand', guid: 'f1', expanded: true }]);
  expect(titles()).toEqual(['Reading', 'Docs']);
  deliver(rows(true));
  expect(button.getAttribute('aria-expanded')).toBe('true');
  fireEvent.click(button);
  expect(bridge.sent[1]).toEqual({ type: 'bookmarks_expand', guid: 'f1', expanded: false });
});

test('a page row does nothing', () => {
  const { bridge, deliver } = start();
  deliver(rows(true));
  fireEvent.click(screen.getByText('News'));
  fireEvent.click(screen.getByText(NEWS));
  expect(bridge.sent).toEqual([]);
  expect(screen.getAllByRole('button')).toHaveLength(1);
});

// Mac BookmarkManagerCellView.swift:424-438.
test('a folder tells how many items are directly in it', () => {
  const { deliver } = start();
  const inside = (guid: string, count: number) =>
    Array.from({ length: count }, (_, i) => page(`${guid}-${String(i)}`, 'x', NEWS, guid));
  deliver([
    folder('none', 'None', false),
    folder('one', 'One', false),
    folder('sub', 'Sub', false, 'one'),
    ...inside('sub', 3),
    folder('two', 'Two', false),
    ...inside('two', 2),
    folder('many', 'Many', false),
    ...inside('many', 1234),
  ]);
  expect(cells().map(([, address]) => address?.join('|'))).toEqual([
    '0 items',
    '1 item',
    '2 items',
    '1,234 items',
  ]);
});

// Mac BookmarkManagerCellView.swift:100-102.
test('every text has its whole self as its tooltip', () => {
  const { container, deliver } = start();
  deliver(rows(true));
  const texts = [...container.querySelectorAll<HTMLElement>('.bookmarks-text')];
  expect(texts).toHaveLength(6);
  for (const text of texts) expect(text.title).toBe(text.textContent);
});

describe('a split bookmark', () => {
  const pane = (name: string) => ({ title: name, url: `https://${name}.example/` });
  // Mac BookmarkManagerCellView.swift:215-250; the heights
  // BookmarkManagerViewController.swift:1503-1509.
  test.each([
    [2, ['two']],
    [3, ['two', 'three']],
    [4, ['two', 'three', 'four']],
  ])('of %i pages has that many lines in both columns', (count, more) => {
    const { container, deliver } = start();
    deliver([{ ...page('s', 'One', NEWS), panes: more.map(pane), layout: 'vertical' }]);
    expect(cells()).toEqual([
      [
        ['One', ...more],
        [NEWS, ...more.map((name) => `https://${name}.example/`)],
      ],
    ]);
    expect(screen.getAllByRole('row')[1]?.style.getPropertyValue('--lanes')).toBe(String(count));
    expect(container.querySelectorAll('.bookmarks-split-mark')).toHaveLength(1);
    expect(screen.getAllByRole('img', { name: 'Website' })).toHaveLength(count);
  });

  // Mac BookmarkManagerCellView.swift:418-422.
  test('its mark shows whether the pages are side by side or stacked', () => {
    const { container, deliver } = start();
    const mark = (layout: string) => {
      deliver([{ ...page('s', 'One', NEWS), panes: [pane('two')], layout }]);
      return container.querySelector('.bookmarks-split-mark')?.getAttribute('data-layout');
    };
    expect(mark('vertical')).toBe('vertical');
    expect(mark('horizontal')).toBe('horizontal');
    expect(mark('')).toBe('vertical');
    deliver([page('s', 'One', NEWS)]);
    expect(container.querySelector('.bookmarks-split-mark')).toBeNull();
  });
});

// Mac BookmarkManagerViewController.swift:556-575.
test('an empty Space says so and shows no column heads', () => {
  const { deliver } = start();
  deliver([]);
  expect(screen.getByText('No bookmarks in this Space')).toBeTruthy();
  expect(screen.queryByRole('table')).toBeNull();
  expect(screen.queryAllByRole('columnheader')).toEqual([]);
  deliver(rows(false));
  expect(screen.queryByText('No bookmarks in this Space')).toBeNull();
  expect(titles()).toEqual(['Reading', 'Docs']);
});

// Mac BookmarkManagerViewController.swift:489-502.
test('the Space is named beside the heading while the client names one', () => {
  const { container, deliver } = start();
  const named = () => container.querySelector('.bookmarks-space-name')?.textContent;
  deliver(rows(false));
  expect(named()).toBeUndefined();
  deliver(rows(false), { name: 'Work', icon: 'phi:phi-icon-mail' });
  expect(named()).toBe('Work');
  expect(container.querySelector('.bookmarks-space-icon svg')).not.toBeNull();
  deliver([], { name: 'Play', icon: '' });
  expect(named()).toBe('Play');
  deliver([], null);
  expect(named()).toBeUndefined();
});

test('a new tree keeps the rows that stay, and so the scroll place', () => {
  const { deliver } = start();
  deliver(rows(true));
  const table = screen.getByRole('table');
  const docs = screen.getByText('Docs');
  table.scrollTop = 40;
  deliver([page('b0', 'First', NEWS), ...rows(true)]);
  expect(titles()).toEqual(['First', 'Reading', 'News', 'Docs']);
  expect(screen.getByRole('table')).toBe(table);
  expect(screen.getByText('Docs')).toBe(docs);
  expect(table.scrollTop).toBe(40);
});

describe("a row's icon", () => {
  // Mac BookmarkManagerCellView.swift:296-321, :440-447.
  test('is the globe until the favicon has loaded', () => {
    const { container, deliver, icons } = start();
    deliver([page('b1', 'News', NEWS)]);
    // No panel yet: nothing can be asked for.
    expect(images(container)).toEqual([]);
    expect(screen.getAllByRole('img', { name: 'Website' })).toHaveLength(1);
    icons(3, 1);
    expect(images(container).map((image) => image.getAttribute('src'))).toEqual([src(3, 1, NEWS)]);
    expect(screen.getAllByRole('img', { name: 'Website' })).toHaveLength(1);
    fireEvent.load(images(container)[0]!);
    expect(screen.queryByRole('img', { name: 'Website' })).toBeNull();
  });

  test('that was not there is asked for once more at each new epoch', () => {
    const { container, deliver, icons } = start();
    icons(3, 1);
    deliver([page('b1', 'News', NEWS), page('b2', 'Mail', 'https://mail.example/')]);
    const asked = () => images(container).map((image) => image.getAttribute('src'));
    fireEvent.load(images(container)[1]!);
    fireEvent.error(images(container)[0]!);
    expect(asked()).toEqual([src(3, 1, NEWS), src(3, 1, 'https://mail.example/')]);
    icons(3, 2);
    // The one that loaded is not asked for again.
    expect(asked()).toEqual([src(3, 2, NEWS), src(3, 1, 'https://mail.example/')]);
    fireEvent.load(images(container)[0]!);
    expect(screen.queryByRole('img', { name: 'Website' })).toBeNull();
  });

  test('is asked for by each page of a split', () => {
    const { container, deliver, icons } = start();
    icons(3, 1);
    deliver([
      { ...page('s', 'One', NEWS), panes: [{ title: 'Two', url: DOCS }], layout: 'vertical' },
    ]);
    expect(images(container).map((image) => image.getAttribute('src'))).toEqual([
      src(3, 1, NEWS),
      src(3, 1, DOCS),
    ]);
  });

  // Mac FaviconDataProvider.swift:155-160.
  test("is Phi's own for the new-tab page, and a folder has a folder's", () => {
    const { container, deliver, icons } = start();
    icons(3, 1);
    deliver([page('b1', 'New Tab', 'chrome://newtab/'), folder('f1', 'Reading', false)]);
    expect(container.querySelectorAll('.phi-default-icon')).toHaveLength(1);
    expect(images(container).some((i) => i.getAttribute('src')?.startsWith('/historyicon/'))).toBe(
      false,
    );
    expect(container.querySelectorAll('.bookmarks-folder-icon')).toHaveLength(1);
    expect(screen.queryByRole('img', { name: 'Website' })).toBeNull();
  });
});
