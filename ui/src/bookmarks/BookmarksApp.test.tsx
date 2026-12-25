// Copyright 2026 Phinomenon Inc.
// Licensed under the Apache License, Version 2.0; see the LICENSE file.

import { act, cleanup, fireEvent, render, screen, within } from '@testing-library/react';
import { afterEach, beforeEach, describe, expect, test, vi } from 'vitest';
import type {
  BookmarkRow,
  BookmarksClientMessage,
  BookmarksPageMessage,
  BookmarksSpace,
} from '../bridge/bookmarks-protocol';
import { FakeBridge } from '../bridge/fake-page-bridge';
import { BookmarksApp } from './BookmarksApp';

afterEach(() => {
  cleanup();
  vi.restoreAllMocks();
});

const folder = (guid: string, title: string, expanded: boolean, parent = ''): BookmarkRow => ({
  guid,
  parent,
  title,
  url: '',
  folder: true,
  expanded,
  panes: [],
  layout: '',
  saved_title: title,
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
  saved_title: title,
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
  const edit = (guid: string) => {
    act(() => {
      bridge.deliver({ type: 'bookmarks_edit', guid });
    });
  };
  return { bridge, container, deliver, icons, edit };
}
/** The rows below the column heads: the texts of each one's two cells. */
const cells = () =>
  screen
    .queryAllByRole('row')
    .slice(1)
    .map((row) =>
      within(row)
        .getAllByRole('gridcell')
        .map((cell) =>
          [...cell.querySelectorAll('.bookmarks-text')].map((text) => text.textContent),
        ),
    );
const titles = () => cells().map(([website]) => website?.join('|'));
const list = () => screen.getByRole('treegrid');
const rowNamed = (title: string) =>
  screen
    .getAllByRole('row')
    .slice(1)
    .find((row) => row.querySelector('.bookmarks-text')?.textContent === title)!;
/** The names of the selected rows. */
const selected = () =>
  screen
    .queryAllByRole('row', { selected: true })
    .map((row) => row.querySelector('.bookmarks-text')?.textContent);
/** A press and its release on the element with |text|. */
const press = (text: string) => {
  const element = screen.getByText(text);
  fireEvent.mouseDown(element);
  fireEvent.click(element);
};
/** Both clicks of a double click, then its own event. */
const doubleClick = (text: string) => {
  press(text);
  press(text);
  fireEvent.doubleClick(screen.getByText(text));
};
const key = (name: string, more: Record<string, unknown> = {}) =>
  fireEvent.keyDown(list(), { key: name, ...more });
const rightPress = (text: string, at = { clientX: 40, clientY: 50 }) => {
  const element = screen.getByText(text);
  fireEvent.mouseDown(element, { button: 2 });
  fireEvent.contextMenu(element, at);
};
const menuRows = () => screen.queryAllByRole('menuitem').map((item) => item.textContent);
const choose = (name: string) => {
  const item = screen.getByRole('menuitem', { name });
  fireEvent.mouseDown(item);
  fireEvent.click(item);
};
const images = (root: HTMLElement) => [...root.querySelectorAll('img')];
const src = (panel: number, epoch: number, url: string) =>
  `/historyicon/${String(panel)}/${String(epoch)}/${encodeURIComponent(url)}.png`;

test('the page listens before it says ready, under the heading Bookmarks', () => {
  const { bridge, container } = start();
  expect(bridge.log).toEqual(['subscribe', 'ready']);
  expect(screen.getByRole('heading', { level: 1 }).textContent).toBe('Bookmarks');
  // Nothing is known yet: neither a list nor the word that it is empty.
  expect(screen.queryByRole('treegrid')).toBeNull();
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

test('one click on a name or an address asks for nothing', () => {
  const { bridge, deliver } = start();
  deliver(rows(true));
  for (const text of ['Reading', 'News', NEWS]) press(text);
  expect(bridge.sent).toEqual([]);
  expect(screen.queryByRole('textbox')).toBeNull();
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
  expect(screen.queryByRole('treegrid')).toBeNull();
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
  const table = screen.getByRole('treegrid');
  const docs = screen.getByText('Docs');
  table.scrollTop = 40;
  deliver([page('b0', 'First', NEWS), ...rows(true)]);
  expect(titles()).toEqual(['First', 'Reading', 'News', 'Docs']);
  expect(screen.getByRole('treegrid')).toBe(table);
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

// Mac's table selects by itself; one row here (several come later).
describe('the selection', () => {
  test('is the one row that was pressed, in either column', () => {
    const { deliver } = start();
    deliver(rows(true));
    expect(selected()).toEqual([]);
    press('News');
    expect(selected()).toEqual(['News']);
    press('phi://docs/a?b=c');
    expect(selected()).toEqual(['Docs']);
    press('Reading');
    expect(selected()).toEqual(['Reading']);
  });

  test('goes with a press below the rows, not with one on the column heads', () => {
    const { container, deliver } = start();
    deliver(rows(true));
    press('News');
    press('Website');
    press('Bookmarks');
    expect(selected()).toEqual(['News']);
    fireEvent.mouseDown(container.querySelector('.bookmarks-rest')!);
    expect(selected()).toEqual([]);
  });

  test("stays when a folder's triangle is pressed", () => {
    const { bridge, deliver } = start();
    deliver(rows(true));
    press('News');
    const triangle = screen.getByRole('button', { name: 'Reading' });
    // The keyboard stays in the list: the press's default would take it.
    expect(fireEvent.mouseDown(triangle)).toBe(false);
    fireEvent.click(triangle);
    fireEvent.doubleClick(triangle);
    expect(selected()).toEqual(['News']);
    expect(bridge.sent).toHaveLength(1);
  });

  // Mac BookmarkManagerViewController.swift:504-544, :583-593.
  test('stays on its bookmark in a new tree and goes with its row', () => {
    const { deliver } = start();
    deliver(rows(true));
    press('News');
    deliver([
      page('b0', 'First', NEWS),
      folder('f1', 'Reading', true),
      page('b1', 'Later', DOCS, 'f1'),
    ]);
    expect(selected()).toEqual(['Later']);
    deliver([page('b0', 'First', NEWS)]);
    expect(selected()).toEqual([]);
    deliver(rows(true));
    expect(selected()).toEqual([]);
  });

  test('goes with the folder that is closed over it, for good', () => {
    const { deliver } = start();
    deliver(rows(true));
    press('News');
    deliver(rows(false));
    expect(selected()).toEqual([]);
    deliver(rows(true));
    expect(selected()).toEqual([]);
  });
});

describe('the keyboard', () => {
  // Mac BookmarkManagerViewController.swift:193-195.
  test('is in the list from the first tree on, and stays there', () => {
    const { deliver } = start();
    deliver([]);
    deliver(rows(true));
    expect(document.activeElement).toBe(list());
    // Text beside the list takes nothing from it.
    expect(fireEvent.mouseDown(screen.getByRole('heading', { level: 1 }))).toBe(false);
    expect(fireEvent.mouseDown(screen.getByText('News'))).toBe(true);
  });

  test('moves the selection by one row, to the ends, and shows the row', () => {
    const { deliver } = start();
    deliver(rows(true));
    const shown: (string | null | undefined)[] = [];
    for (const row of screen.getAllByRole('row')) {
      row.scrollIntoView = (options) => {
        expect(options).toEqual({ block: 'nearest' });
        shown.push(row.querySelector('.bookmarks-text')?.textContent);
      };
    }
    const seen = ['ArrowDown', 'ArrowDown', 'ArrowDown', 'ArrowDown', 'ArrowUp'].map((name) => {
      expect(key(name)).toBe(false);
      return selected()[0];
    });
    expect(seen).toEqual(['Reading', 'News', 'Docs', 'Docs', 'News']);
    expect(shown).toEqual(seen);
    key('ArrowUp');
    key('ArrowUp');
    expect(selected()).toEqual(['Reading']);
    expect(list().getAttribute('aria-activedescendant')).toBe(rowNamed('Reading').id);
  });

  test('takes the last row with Up when nothing is selected', () => {
    const { deliver } = start();
    deliver(rows(true));
    key('ArrowUp');
    expect(selected()).toEqual(['Docs']);
  });

  test('opens a closed folder with Right and closes an open one with Left', () => {
    const { bridge, deliver } = start();
    deliver(rows(false));
    key('ArrowRight');
    press('Reading');
    key('ArrowLeft');
    expect(bridge.sent).toEqual([]);
    key('ArrowRight');
    expect(bridge.sent).toEqual([{ type: 'bookmarks_expand', guid: 'f1', expanded: true }]);
    deliver(rows(true));
    key('ArrowRight');
    expect(bridge.sent).toHaveLength(1);
    key('ArrowLeft');
    expect(bridge.sent[1]).toEqual({ type: 'bookmarks_expand', guid: 'f1', expanded: false });
    press('News');
    key('ArrowLeft');
    key('ArrowRight');
    expect(bridge.sent).toHaveLength(2);
    expect(selected()).toEqual(['News']);
  });

  test('does nothing else: Return, Delete, a letter, a key with Ctrl or Alt', () => {
    const { bridge, deliver } = start();
    deliver(rows(true));
    press('News');
    for (const name of ['Enter', 'Delete', 'Backspace', 'a', ' ']) expect(key(name)).toBe(true);
    expect(key('ArrowDown', { ctrlKey: true })).toBe(true);
    expect(key('ArrowLeft', { altKey: true })).toBe(true);
    expect(selected()).toEqual(['News']);
    expect(bridge.sent).toEqual([]);
  });
});

// Mac BookmarkManagerViewController.swift:676-690.
describe('a double click', () => {
  test('opens or closes a folder, in either column', () => {
    const { bridge, deliver } = start();
    deliver(rows(false));
    doubleClick('Reading');
    deliver(rows(true));
    doubleClick('1 item');
    expect(bridge.sent).toEqual([
      { type: 'bookmarks_expand', guid: 'f1', expanded: true },
      { type: 'bookmarks_expand', guid: 'f1', expanded: false },
    ]);
  });

  test('opens a bookmark from its name', () => {
    const { bridge, deliver } = start();
    deliver(rows(true));
    doubleClick('News');
    expect(bridge.sent).toEqual([{ type: 'bookmarks_open', guid: 'b1' }]);
  });

  test('opens a split bookmark from either column', () => {
    const { bridge, deliver } = start();
    deliver([SPLIT('vertical')]);
    doubleClick('Two');
    doubleClick('https://two.example/');
    expect(bridge.sent).toEqual([
      { type: 'bookmarks_open', guid: 's' },
      { type: 'bookmarks_open', guid: 's' },
    ]);
  });
});

const SPLIT = (layout: string): BookmarkRow => ({
  ...page('s', 'One', NEWS),
  panes: [
    { title: 'Two', url: 'https://two.example/' },
    { title: 'Three', url: 'https://three.example/' },
  ],
  layout,
});

// Mac BookmarkManagerViewController.swift:47-55, :692-813.
describe("a row's menu", () => {
  const clipboard = () => {
    const writeText = vi.fn(() => Promise.resolve());
    Object.defineProperty(navigator, 'clipboard', { value: { writeText }, configurable: true });
    return writeText;
  };

  test('selects its row and offers what works', () => {
    const { deliver } = start();
    deliver(rows(true));
    press('Docs');
    rightPress('News');
    expect(selected()).toEqual(['News']);
    expect(menuRows()).toEqual(['Copy Link', 'Rename...', 'Edit...', 'Open in New Tab', 'Delete']);
    rightPress('Reading');
    expect(selected()).toEqual(['Reading']);
    expect(menuRows()).toEqual(['Rename...', 'New Nested Folder...', 'Delete']);
  });

  test('does not come beside the rows', () => {
    const { container, deliver } = start();
    deliver(rows(true));
    press('Docs');
    fireEvent.mouseDown(container.querySelector('.bookmarks-rest')!, { button: 2 });
    fireEvent.contextMenu(container.querySelector('.bookmarks-rest')!);
    fireEvent.contextMenu(screen.getByText('Website'));
    expect(screen.queryByRole('menu')).toBeNull();
    expect(selected()).toEqual(['Docs']);
  });

  // Mac BookmarkManagerViewController.swift:1120-1128: phi:// for chrome://.
  test('copies the address and closes, the keyboard back in the list', () => {
    const writeText = clipboard();
    const { bridge, deliver } = start();
    deliver(rows(true));
    rightPress('Docs');
    expect(document.activeElement?.textContent).toBe('Copy Link');
    choose('Copy Link');
    expect(writeText).toHaveBeenCalledExactlyOnceWith('phi://docs/a?b=c');
    expect(screen.queryByRole('menu')).toBeNull();
    expect(document.activeElement).toBe(list());
    expect(bridge.sent).toEqual([]);
  });

  test('opens the page in a new tab', () => {
    const { bridge, deliver } = start();
    deliver(rows(true));
    rightPress('News');
    choose('Open in New Tab');
    expect(bridge.sent).toEqual([{ type: 'bookmarks_open_new_tab', guids: ['b1'] }]);
    expect(screen.queryByRole('menu')).toBeNull();
  });

  // Mac BookmarkManagerViewController.swift:779-787.
  test('opens the editor of a bookmark', () => {
    const { bridge, deliver } = start();
    deliver(rows(true));
    rightPress('News');
    choose('Edit...');
    expect(bridge.sent).toEqual([{ type: 'bookmarks_editor', guid: 'b1' }]);
    expect(screen.queryByRole('menu')).toBeNull();
  });

  test.each([
    ['vertical', 'Copy Left URL', 'Copy Right URL'],
    ['horizontal', 'Copy Top URL', 'Copy Bottom URL'],
    ['', 'Copy Left URL', 'Copy Right URL'],
  ])('of a split (%s) copies its first two addresses', (layout, first, second) => {
    const writeText = clipboard();
    const { deliver } = start();
    deliver([SPLIT(layout)]);
    rightPress('Two');
    expect(menuRows()).toEqual([first, second, 'Open in New Tab', 'Delete']);
    choose(first);
    rightPress('One');
    choose(second);
    expect(writeText.mock.calls).toEqual([[NEWS], ['https://two.example/']]);
  });

  test('closes with Escape, Tab, a press elsewhere, a resize, and when the page loses the keyboard', () => {
    const { deliver } = start();
    deliver(rows(true));
    const ways = [
      () => fireEvent.keyDown(document.activeElement!, { key: 'Escape' }),
      () => fireEvent.mouseDown(screen.getByRole('heading', { level: 1 })),
      () => fireEvent.mouseDown(screen.getByRole('button', { name: 'Reading' })),
      () => fireEvent.keyDown(document.activeElement!, { key: 'Tab' }),
      () => fireEvent.blur(window),
      () => fireEvent(window, new Event('resize')),
    ];
    for (const close of ways) {
      rightPress('News');
      expect(screen.queryByRole('menu')).not.toBeNull();
      close();
      expect(screen.queryByRole('menu')).toBeNull();
      expect(document.activeElement).toBe(list());
      expect(selected()).toEqual(['News']);
    }
  });

  test('is walked with Up and Down, round its ends', () => {
    const { deliver } = start();
    deliver(rows(true));
    rightPress('News');
    fireEvent.keyDown(document.activeElement!, { key: 'ArrowUp' });
    fireEvent.keyDown(document.activeElement!, { key: 'ArrowDown' });
    expect(document.activeElement?.textContent).toBe('Copy Link');
    const walked = ['ArrowDown', 'ArrowDown', 'ArrowUp'].map((name) => {
      fireEvent.keyDown(document.activeElement!, { key: name });
      return document.activeElement?.textContent;
    });
    expect(walked).toEqual(['Rename...', 'Edit...', 'Rename...']);
    // From the menu's own edge, which a press gives the keyboard.
    const menu = screen.getByRole('menu');
    menu.focus();
    fireEvent.keyDown(menu, { key: 'ArrowUp' });
    expect(document.activeElement?.textContent).toBe('Delete');
    expect(selected()).toEqual(['News']);
  });

  test('stays over a tree that keeps its row and goes with the row', () => {
    const { deliver } = start();
    deliver(rows(true));
    rightPress('News');
    deliver([page('b0', 'First', NEWS), ...rows(true)]);
    expect(menuRows()).toHaveLength(5);
    deliver(rows(false));
    expect(screen.queryByRole('menu')).toBeNull();
    expect(document.activeElement).toBe(list());
  });

  test('stays inside the window', () => {
    vi.spyOn(HTMLElement.prototype, 'getBoundingClientRect').mockReturnValue(
      new DOMRect(0, 0, 200, 60),
    );
    const { deliver } = start();
    deliver(rows(true));
    const place = (clientX: number, clientY: number) => {
      rightPress('News', { clientX, clientY });
      const { left, top } = screen.getByRole('menu').style;
      return [left, top];
    };
    expect(place(40, 50)).toEqual(['40px', '50px']);
    expect(place(window.innerWidth - 1, window.innerHeight - 1)).toEqual([
      `${String(window.innerWidth - 208)}px`,
      `${String(window.innerHeight - 68)}px`,
    ]);
  });
});

const field = () => screen.getByRole<HTMLInputElement>('textbox');
const noField = () => {
  expect(screen.queryByRole('textbox')).toBeNull();
};
/** The name of the row |text| in its edit field, by its menu. */
const rename = (text: string) => {
  rightPress(text);
  choose('Rename...');
};
const type = (text: string) => {
  fireEvent.change(field(), { target: { value: text } });
};
const inField = (name: string, more: Record<string, unknown> = {}) =>
  fireEvent.keyDown(field(), { key: name, ...more });
const allSelected = () => [field().selectionStart, field().selectionEnd, field().value.length];
/** A real press elsewhere takes the keyboard to the list, which jsdom leaves out. */
const pressRow = (text: string) => {
  const element = screen.getByText(text);
  fireEvent.mouseDown(element);
  act(() => {
    list().focus();
  });
  fireEvent.click(element);
};
const RENAMED = (guid: string, title: string) => ({ type: 'bookmarks_rename', guid, title });

// Mac BookmarkManagerCellView.swift:89-146, :333-353.
describe('an edit', () => {
  test('of a name starts with the saved one, all of it selected', () => {
    const { deliver } = start();
    deliver([
      folder('f1', 'Reading', false),
      { ...page('b1', 'news.example', NEWS), saved_title: ' ' },
    ]);
    rename('Reading');
    expect(field().value).toBe('Reading');
    expect(document.activeElement).toBe(field());
    expect(allSelected()).toEqual([0, 7, 7]);
    inField('Escape');
    // The host is only shown for a name that is not there.
    rename('news.example');
    expect(field().value).toBe(' ');
    expect(screen.getByText(NEWS)).toBeTruthy();
  });

  // Mac BookmarkManagerViewController.swift:683-687.
  test('of an address starts with a double click on it, as it is shown', () => {
    const { bridge, deliver } = start();
    deliver(rows(true));
    doubleClick('phi://docs/a?b=c');
    expect(field().value).toBe('phi://docs/a?b=c');
    expect(allSelected()).toEqual([0, 16, 16]);
    expect(document.activeElement).toBe(field());
    type('docs.example');
    inField('Enter');
    expect(bridge.sent).toEqual([{ type: 'bookmarks_set_url', guid: 'b2', url: 'docs.example' }]);
  });

  test.each(['Enter', 'Tab'])(
    'ends with %s, written once, the old name until the next tree',
    (name) => {
      const { bridge, deliver } = start();
      deliver(rows(true));
      rename('News');
      type('Later');
      const input = field();
      expect(inField(name)).toBe(false);
      fireEvent.blur(input);
      noField();
      expect(bridge.sent).toEqual([RENAMED('b1', 'Later')]);
      expect(titles()).toEqual(['Reading', 'News', 'Docs']);
      expect(selected()).toEqual(['News']);
      expect(document.activeElement).toBe(list());
    },
  );

  test('is given up with Escape', () => {
    const { bridge, deliver } = start();
    deliver(rows(true));
    rename('News');
    type('Later');
    const input = field();
    inField('Escape');
    fireEvent.blur(input);
    noField();
    expect(bridge.sent).toEqual([]);
    expect(titles()).toEqual(['Reading', 'News', 'Docs']);
    expect(document.activeElement).toBe(list());
  });

  test('leaves Return and Escape to an input method that composes', () => {
    const { bridge, deliver } = start();
    deliver(rows(true));
    rename('News');
    inField('Enter', { isComposing: true });
    inField('Escape', { isComposing: true });
    expect(field().value).toBe('News');
    expect(bridge.sent).toEqual([]);
  });

  test('is written when the keyboard goes: another row, a triangle, the page itself', () => {
    const { bridge, deliver } = start();
    deliver(rows(true));
    rename('News');
    type('One');
    pressRow('Docs');
    expect(selected()).toEqual(['Docs']);
    rename('News');
    type('Two');
    fireEvent.mouseDown(screen.getByRole('button', { name: 'Reading' }));
    rename('News');
    type('Three');
    fireEvent.blur(field());
    noField();
    expect(bridge.sent).toEqual([
      RENAMED('b1', 'One'),
      RENAMED('b1', 'Two'),
      RENAMED('b1', 'Three'),
    ]);
  });

  test('has its keys and presses to itself', () => {
    const { bridge, deliver } = start();
    deliver(rows(true));
    rename('Reading');
    for (const name of ['ArrowDown', 'ArrowUp', 'ArrowLeft', 'ArrowRight', 'Home', 'a']) {
      expect(inField(name)).toBe(true);
    }
    press('Docs');
    expect(selected()).toEqual(['Docs']);
    const input = field();
    expect(fireEvent.mouseDown(input)).toBe(true);
    fireEvent.doubleClick(input);
    fireEvent.mouseDown(input, { button: 2 });
    fireEvent.contextMenu(input);
    expect(selected()).toEqual(['Docs']);
    expect(screen.queryByRole('menu')).toBeNull();
    expect(field()).toBe(input);
    expect(bridge.sent).toEqual([]);
  });

  test('of an address opens nothing when a word of it is double clicked', () => {
    const { bridge, deliver } = start();
    deliver(rows(true));
    doubleClick(NEWS);
    const input = field();
    type('half');
    fireEvent.doubleClick(input);
    expect(field()).toBe(input);
    expect(input.value).toBe('half');
    expect(bridge.sent).toEqual([]);
  });

  test('keeps its text, its caret and the keyboard over a new tree', () => {
    const { bridge, deliver } = start();
    deliver(rows(true));
    rename('News');
    type('Half a name');
    field().setSelectionRange(4, 6);
    const input = field();
    deliver([
      page('b0', 'First', NEWS),
      page('b2', 'Docs', DOCS),
      folder('f1', 'Reading', true),
      page('b1', 'Renamed elsewhere', NEWS, 'f1'),
    ]);
    expect(field()).toBe(input);
    expect(document.activeElement).toBe(input);
    expect([input.value, input.selectionStart, input.selectionEnd]).toEqual(['Half a name', 4, 6]);
    expect(bridge.sent).toEqual([]);
  });

  test('ends unwritten when a new tree has its row no more', () => {
    const { bridge, deliver } = start();
    deliver(rows(true));
    const split = { ...page('b1', 'News', NEWS), panes: [{ title: 'Two', url: DOCS }] };
    // Closed over, deleted, and a split, which has no one name.
    for (const without of [rows(false), [page('b2', 'Docs', DOCS)], [split]]) {
      rename('News');
      type('Later');
      deliver(without);
      noField();
      expect(document.activeElement).toBe(list());
      deliver(rows(true));
      noField();
    }
    expect(bridge.sent).toEqual([]);
  });

  test('is one: another one writes the first', () => {
    const { bridge, deliver, edit } = start();
    deliver(rows(true));
    rename('News');
    type('Later');
    edit('f1');
    expect(bridge.sent).toEqual([RENAMED('b1', 'Later')]);
    expect(field().value).toBe('Reading');
    expect(document.activeElement).toBe(field());
  });

  // Mac BookmarkManagerCellView.swift:89-98.
  test('is not there for a split bookmark', () => {
    const { deliver } = start();
    deliver([SPLIT('vertical')]);
    rightPress('One');
    expect(menuRows()).not.toContain('Rename...');
    fireEvent.keyDown(document.activeElement!, { key: 'Escape' });
    doubleClick(NEWS);
    noField();
  });
});

// Mac BookmarkManagerViewController.swift:632-674, :1169-1174.
describe('a new folder', () => {
  const button = () => screen.getByRole('button', { name: 'New Folder' });
  const pressButton = () => {
    // The keyboard stays where it is.
    expect(fireEvent.mouseDown(button())).toBe(false);
    fireEvent.click(button());
  };
  const made = (parent: string, first: boolean) => ({
    type: 'bookmarks_new_folder',
    parent,
    first,
  });

  test('of the button goes into the one selected folder, else to the top level', () => {
    const { bridge, deliver } = start();
    expect(screen.queryByRole('button')).toBeNull();
    deliver([]);
    pressButton();
    deliver(rows(true));
    pressButton();
    press('News');
    pressButton();
    press('Reading');
    pressButton();
    expect(bridge.sent).toEqual([
      made('', false),
      made('', false),
      made('', false),
      made('f1', true),
    ]);
  });

  test('of the menu goes to the end of that folder', () => {
    const { bridge, deliver } = start();
    deliver(rows(false));
    rightPress('Reading');
    choose('New Nested Folder...');
    expect(bridge.sent).toEqual([made('f1', false)]);
    expect(screen.queryByRole('menu')).toBeNull();
  });

  test('writes the name that is being edited first', () => {
    const { bridge, deliver } = start();
    deliver(rows(true));
    rename('Reading');
    type('Later');
    pressButton();
    expect(bridge.sent).toEqual([RENAMED('f1', 'Later'), made('f1', true)]);
  });

  test('is selected, shown and named as soon as it is there', () => {
    const { bridge, deliver, edit } = start();
    const into = vi.spyOn(HTMLElement.prototype, 'scrollIntoView');
    deliver(rows(false));
    press('Docs');
    edit('new');
    noField();
    expect(selected()).toEqual(['Docs']);
    deliver([folder('f1', 'Reading', true), folder('new', 'Untitled', false, 'f1')]);
    into.mockClear();
    edit('new');
    // Its name is in the field.
    expect(selected()).toEqual(['0 items']);
    expect(allSelected()).toEqual([0, 8, 8]);
    expect(document.activeElement).toBe(field());
    expect(into.mock.contexts).toEqual([field().closest('.bookmarks-row')]);
    type('Papers');
    inField('Enter');
    expect(bridge.sent).toEqual([RENAMED('new', 'Papers')]);
  });

  test('that is the first row of the page has the keyboard in its name', () => {
    const { bridge, deliver } = start();
    deliver([]);
    act(() => {
      bridge.deliver({
        type: 'bookmarks_tree',
        rows: [folder('new', 'Untitled', false)],
        space: null,
      });
      bridge.deliver({ type: 'bookmarks_edit', guid: 'new' });
    });
    expect(document.activeElement).toBe(field());
    expect(bridge.sent).toEqual([]);
  });
});

// Mac BookmarkManagerViewController.swift:57-64, :810-811, :1313-1367.
describe('a delete', () => {
  const deleted = (guid: string) => ({ type: 'bookmarks_delete', guids: [guid] });

  test("of a row's menu asks the client, for a bookmark, a folder and a split", () => {
    const { bridge, deliver } = start();
    deliver([...rows(true), SPLIT('vertical')]);
    for (const name of ['News', 'Reading', 'Two']) {
      rightPress(name);
      choose('Delete');
      expect(screen.queryByRole('menu')).toBeNull();
    }
    expect(bridge.sent).toEqual([deleted('b1'), deleted('f1'), deleted('s')]);
    // The rows go with the next tree.
    expect(titles()).toEqual(['Reading', 'News', 'Docs', 'One|Two|Three']);
  });

  test('of Ctrl+Delete is of the selected row', () => {
    const { bridge, deliver } = start();
    deliver(rows(true));
    expect(key('Delete', { ctrlKey: true })).toBe(true);
    expect(bridge.sent).toEqual([]);
    press('News');
    expect(key('Delete', { ctrlKey: true })).toBe(false);
    expect(bridge.sent).toEqual([deleted('b1')]);
    // Its row gone, nothing is selected any more.
    deliver([folder('f1', 'Reading', true), page('b2', 'Docs', DOCS)]);
    key('Delete', { ctrlKey: true });
    expect(bridge.sent).toHaveLength(1);
  });

  test('has no other key', () => {
    const { bridge, deliver } = start();
    deliver(rows(true));
    press('News');
    expect(key('Delete')).toBe(true);
    expect(key('Backspace')).toBe(true);
    expect(key('Backspace', { ctrlKey: true })).toBe(true);
    for (const more of [{ shiftKey: true }, { altKey: true }, { metaKey: true }]) {
      expect(key('Delete', more)).toBe(true);
      expect(key('Delete', { ctrlKey: true, ...more })).toBe(true);
    }
    expect(bridge.sent).toEqual([]);
  });

  test('is not made in an edit field or from an open menu', () => {
    const { bridge, deliver } = start();
    deliver(rows(true));
    rename('News');
    for (const ctrlKey of [false, true]) {
      expect(inField('Delete', { ctrlKey })).toBe(true);
      expect(inField('Backspace', { ctrlKey })).toBe(true);
    }
    inField('Escape');
    rightPress('News');
    fireEvent.keyDown(document.activeElement!, { key: 'Delete', ctrlKey: true });
    expect(bridge.sent).toEqual([]);
  });
});

// Mac BookmarkManagerViewController.swift:251-255, :556-578, :797-806,
// :1077-1118, :1405-1409; BookmarkManagerProjection.swift:71-123, :157-172.
describe('a search', () => {
  const OLD = 'https://old.example/';
  /** Reading (closed) holds News and Archive (closed), which holds a Caf\u00e9; Docs is at the top. */
  const tree = (reading: boolean, archive: boolean): BookmarkRow[] => [
    folder('f1', 'Reading', reading),
    page('b1', 'News', NEWS, 'f1'),
    folder('f2', 'Archive', archive, 'f1'),
    page('b3', 'Old Caf\u00e9 news', OLD, 'f2'),
    page('b2', 'Docs', DOCS),
  ];
  const box = () => screen.getByRole<HTMLInputElement>('searchbox', { name: 'Search' });
  const search = (text: string) => {
    fireEvent.change(box(), { target: { value: text } });
  };
  const expand = (guid: string) => ({ type: 'bookmarks_expand', guid, expanded: true });

  test('has a field beside the New Folder button, with the placeholder Search', () => {
    const { deliver } = start();
    expect(screen.queryByRole('searchbox')).toBeNull();
    deliver(tree(false, false));
    expect(box().placeholder).toBe('Search');
    expect(box().closest('header')).toBeTruthy();
    expect(box().compareDocumentPosition(screen.getByRole('button', { name: 'New Folder' }))).toBe(
      Node.DOCUMENT_POSITION_FOLLOWING,
    );
  });

  test('lists the matches flat at once, also those in closed folders', () => {
    const { bridge, deliver } = start();
    deliver(tree(false, false));
    expect(titles()).toEqual(['Reading', 'Docs']);
    search('news');
    expect(titles()).toEqual(['News', 'Old Caf\u00e9 news']);
    search('reading');
    // A folder that matches is listed with its number of items, not what is in it.
    expect(titles()).toEqual(['Reading']);
    expect(cells()[0]?.[1]).toEqual(['2 items']);
    search('news.example');
    expect(titles()).toEqual(['News']);
    expect(bridge.sent).toEqual([]);
  });

  test('folds case and diacritics, looks at the address, ignores blanks around the query', () => {
    const { deliver } = start();
    deliver(tree(false, false));
    search('  CAFE\n');
    expect(titles()).toEqual(['Old Caf\u00e9 news']);
    search('OLD.EXAMPLE');
    expect(titles()).toEqual(['Old Caf\u00e9 news']);
    search(' \n ');
    expect(titles()).toEqual(['Reading', 'Docs']);
  });

  test('looks at the pages of a split bookmark', () => {
    const { deliver } = start();
    deliver([...tree(false, false), SPLIT('vertical')]);
    search('three.example');
    expect(titles()).toEqual(['One|Two|Three']);
  });

  test('shows no triangle and no indentation, and Left and Right change nothing', () => {
    const { bridge, deliver } = start();
    deliver(tree(true, true));
    expect(document.querySelectorAll('.bookmarks-folder')).toHaveLength(2);
    search('e');
    const all = ['Reading', 'News', 'Archive', 'Old Caf\u00e9 news', 'Docs'];
    expect(titles()).toEqual(all);
    expect(document.querySelectorAll('.bookmarks-folder')).toHaveLength(0);
    for (const row of screen.getAllByRole('row').slice(1)) {
      expect(row.getAttribute('aria-level')).toBe('1');
      expect(row.style.getPropertyValue('--level')).toBe('0');
      expect(row.getAttribute('aria-expanded')).toBeNull();
    }
    press('Archive');
    key('ArrowRight');
    key('ArrowLeft');
    doubleClick('Archive');
    expect(bridge.sent).toEqual([]);
    expect(titles()).toEqual(all);
  });

  // Mac BookmarkManagerViewController.swift:556-574: the text follows the mode.
  test('says so when nothing matches, also in a Space without bookmarks', () => {
    const { deliver } = start();
    deliver([]);
    expect(screen.getByText('No bookmarks in this Space')).toBeTruthy();
    search('xyz');
    expect(screen.getByText('No matching bookmarks')).toBeTruthy();
    expect(screen.queryByText('No bookmarks in this Space')).toBeNull();
    search(' ');
    expect(screen.getByText('No bookmarks in this Space')).toBeTruthy();
    search('');
    deliver(tree(false, false));
    expect(screen.queryByText('No bookmarks in this Space')).toBeNull();
    search('xyz');
    expect(screen.getByText('No matching bookmarks')).toBeTruthy();
    expect(screen.queryByRole('treegrid')).toBeNull();
    // The header stays, with the text in the field.
    expect(box().value).toBe('xyz');
    search('');
    expect(screen.queryByText('No matching bookmarks')).toBeNull();
    expect(titles()).toEqual(['Reading', 'Docs']);
  });

  // Under 300 wide only the icon shows (Mac :360-400, the original title as the tooltip).
  test('has the text of the New Folder button as its tooltip', () => {
    const { deliver } = start();
    deliver(tree(false, false));
    expect(screen.getByRole('button', { name: 'New Folder' }).getAttribute('title')).toBe(
      'New Folder',
    );
  });

  test('keeps the selection while its row is listed, and loses it with the row', () => {
    const { deliver } = start();
    deliver(tree(true, true));
    press('News');
    search('news');
    expect(selected()).toEqual(['News']);
    search('old');
    expect(selected()).toEqual([]);
    // It does not come back with the tree.
    search('');
    expect(selected()).toEqual([]);
  });

  test('brings the open state of the folders back with the tree', () => {
    const { deliver } = start();
    deliver(tree(true, false));
    search('docs');
    search('');
    expect(titles()).toEqual(['Reading', 'News', 'Archive', 'Docs']);
  });

  test('keeps its text over a new tree, and the result follows the new rows', () => {
    const { deliver } = start();
    deliver(tree(false, false));
    search('news');
    deliver([
      folder('f1', 'Reading', false),
      page('b1', 'Weather', NEWS, 'f1'),
      page('b3', 'Old news too', OLD, 'f1'),
    ]);
    expect(box().value).toBe('news');
    expect(titles()).toEqual(['Weather', 'Old news too']);
    deliver([folder('f1', 'Reading', false), page('b1', 'Weather', 'https://w.example/', 'f1')]);
    expect(titles()).toEqual([]);
    expect(screen.getByText('No matching bookmarks')).toBeTruthy();
  });

  test('keeps the selection of a row that stays and drops that of one that leaves', () => {
    const { deliver } = start();
    deliver(tree(false, false));
    search('news');
    press('News');
    deliver([...tree(false, false)]);
    expect(selected()).toEqual(['News']);
    deliver([folder('f1', 'Reading', false), page('b1', 'Weather', 'https://w.example/', 'f1')]);
    deliver(tree(false, false));
    expect(selected()).toEqual([]);
  });

  describe('has Show in Folder', () => {
    test("in a bookmark's menu only, right after Open in New Tab, and only in a search", () => {
      const { deliver } = start();
      deliver(tree(true, true));
      rightPress('News');
      expect(menuRows()).toEqual([
        'Copy Link',
        'Rename...',
        'Edit...',
        'Open in New Tab',
        'Delete',
      ]);
      fireEvent.keyDown(screen.getByRole('menu'), { key: 'Escape' });
      search('a');
      rightPress('News');
      expect(menuRows()).toEqual([
        'Copy Link',
        'Rename...',
        'Edit...',
        'Open in New Tab',
        'Show in Folder',
        'Delete',
      ]);
      fireEvent.keyDown(screen.getByRole('menu'), { key: 'Escape' });
      rightPress('Archive');
      expect(menuRows()).toEqual(['Rename...', 'New Nested Folder...', 'Delete']);
    });

    test('also in the menu of a split bookmark', () => {
      const { deliver } = start();
      deliver([...tree(true, true), SPLIT('horizontal')]);
      search('three');
      rightPress('Two');
      expect(menuRows()).toContain('Show in Folder');
    });

    test('and opens each closed folder above the bookmark, the outermost first', () => {
      const { bridge, deliver } = start();
      deliver(tree(false, false));
      search('old');
      rightPress('Old Caf\u00e9 news');
      choose('Show in Folder');
      expect(bridge.sent).toEqual([expand('f1'), expand('f2')]);
      expect(box().value).toBe('');
      expect(screen.queryByRole('menu')).toBeNull();
      // Not before the client has opened them.
      expect(titles()).toEqual(['Reading', 'Docs']);
      expect(selected()).toEqual([]);
    });

    test('selects the row alone, shows it and gives the list the keyboard when the tree has it', () => {
      const into = vi.spyOn(HTMLElement.prototype, 'scrollIntoView');
      const { deliver } = start();
      deliver(tree(false, false));
      search('old');
      rightPress('Old Caf\u00e9 news');
      choose('Show in Folder');
      // The first folder only: the row is not there yet.
      deliver(tree(true, false));
      expect(selected()).toEqual([]);
      into.mockClear();
      deliver(tree(true, true));
      expect(selected()).toEqual(['Old Caf\u00e9 news']);
      expect(titles()).toEqual(['Reading', 'News', 'Archive', 'Old Caf\u00e9 news', 'Docs']);
      expect(into.mock.contexts).toEqual([rowNamed('Old Caf\u00e9 news')]);
      expect(document.activeElement).toBe(list());
    });

    test('asks for no folder that is open, and selects at once when all are', () => {
      const into = vi.spyOn(HTMLElement.prototype, 'scrollIntoView');
      const { bridge, deliver } = start();
      deliver(tree(true, false));
      search('old');
      rightPress('Old Caf\u00e9 news');
      choose('Show in Folder');
      expect(bridge.sent).toEqual([expand('f2')]);
      deliver(tree(true, true));
      bridge.sent.length = 0;
      search('old');
      rightPress('Old Caf\u00e9 news');
      choose('Show in Folder');
      expect(bridge.sent).toEqual([]);
      expect(box().value).toBe('');
      expect(selected()).toEqual(['Old Caf\u00e9 news']);
      expect(into.mock.contexts.at(-1)).toBe(rowNamed('Old Caf\u00e9 news'));
      expect(document.activeElement).toBe(list());
    });

    test('selects nothing when the bookmark is gone, and nothing stays waiting', () => {
      const { deliver } = start();
      deliver(tree(false, false));
      search('old');
      rightPress('Old Caf\u00e9 news');
      choose('Show in Folder');
      deliver([folder('f1', 'Reading', true), page('b2', 'Docs', DOCS)]);
      expect(selected()).toEqual([]);
      // It is there again, with every folder open: it is not picked.
      deliver(tree(true, true));
      expect(selected()).toEqual([]);
    });

    test('is forgotten when the user searches again before the tree comes', () => {
      const { deliver } = start();
      deliver(tree(false, false));
      search('old');
      rightPress('Old Caf\u00e9 news');
      choose('Show in Folder');
      search('docs');
      search('');
      deliver(tree(true, true));
      expect(selected()).toEqual([]);
    });
  });

  describe('and a new folder', () => {
    const made = (parent: string, first: boolean) => ({
      type: 'bookmarks_new_folder',
      parent,
      first,
    });

    test('of the button empties the field first, then sends what it sends', () => {
      const { bridge, deliver } = start();
      deliver(tree(true, true));
      search('news');
      fireEvent.mouseDown(screen.getByRole('button', { name: 'New Folder' }));
      fireEvent.click(screen.getByRole('button', { name: 'New Folder' }));
      expect(box().value).toBe('');
      expect(bridge.sent).toEqual([made('', false)]);
      expect(titles()).toEqual(['Reading', 'News', 'Archive', 'Old Caf\u00e9 news', 'Docs']);
    });

    test('of the menu empties the field and goes into that folder', () => {
      const { bridge, deliver } = start();
      deliver(tree(true, true));
      search('arch');
      rightPress('Archive');
      choose('New Nested Folder...');
      expect(box().value).toBe('');
      expect(bridge.sent).toEqual([made('f2', false)]);
    });

    test('is named in the tree when the client says so', () => {
      const { bridge, deliver, edit } = start();
      deliver(tree(true, true));
      search('arch');
      press('Archive');
      fireEvent.click(screen.getByRole('button', { name: 'New Folder' }));
      // The folder that was selected in the result still takes it.
      expect(bridge.sent).toEqual([made('f2', true)]);
      deliver([...tree(true, true), folder('n', 'Untitled', false, 'f2')]);
      edit('n');
      expect(field().value).toBe('Untitled');
    });
  });

  describe('acts on a listed row as the tree does', () => {
    test('Delete, Ctrl+Delete, the rename and Edit...', () => {
      const { bridge, deliver } = start();
      deliver(tree(false, false));
      search('news');
      rightPress('News');
      choose('Delete');
      press('News');
      key('Delete', { ctrlKey: true });
      rightPress('News');
      choose('Edit...');
      expect(bridge.sent).toEqual([
        { type: 'bookmarks_delete', guids: ['b1'] },
        { type: 'bookmarks_delete', guids: ['b1'] },
        { type: 'bookmarks_editor', guid: 'b1' },
      ]);
      rename('Old Caf\u00e9 news');
      type('Later');
      inField('Enter');
      expect(bridge.sent.at(-1)).toEqual(RENAMED('b3', 'Later'));
    });

    test('Up, Down and Return go over the listed rows', () => {
      const { deliver } = start();
      deliver(tree(false, false));
      search('news');
      key('ArrowDown');
      expect(selected()).toEqual(['News']);
      key('ArrowDown');
      expect(selected()).toEqual(['Old Caf\u00e9 news']);
      key('ArrowDown');
      expect(selected()).toEqual(['Old Caf\u00e9 news']);
      key('ArrowUp');
      expect(selected()).toEqual(['News']);
    });
  });

  test('is of a field a press may land in, the keyboard staying where it goes', () => {
    const { deliver } = start();
    deliver(tree(false, false));
    expect(fireEvent.mouseDown(box())).toBe(true);
    expect(fireEvent.mouseDown(screen.getByRole('main'))).toBe(false);
  });

  test('is in the page for as long as the page is, and no longer', () => {
    const { deliver } = start();
    deliver(tree(false, false));
    search('news');
    cleanup();
    const second = start();
    second.deliver(tree(false, false));
    expect(box().value).toBe('');
  });
});

// Mac BookmarkManagerViewController.swift:392-411: both columns can be
// resized by the user, neither under 100.
describe('the column handle', () => {
  const PAGE_WIDTH = 600;
  // jsdom has no pointer capture.
  beforeEach(() => {
    HTMLElement.prototype.setPointerCapture = vi.fn();
  });
  const handle = () => document.querySelector<HTMLElement>('.bookmarks-resize')!;
  const list = () => screen.getByRole('treegrid');
  const shift = () => list().style.getPropertyValue('--column-shift');
  /** The pixels the border has moved from where the default puts it. */
  const moved = () => Number.parseFloat(shift() || '0');
  /** jsdom has no layout: the header is 600 wide, Website 220 (50% - 80). */
  const lay = () => {
    const heads = document.querySelector<HTMLElement>('.bookmarks-heads')!;
    const website = screen.getAllByRole('columnheader')[0]!;
    const rect = (width: number) => ({ width, left: 0, right: width }) as DOMRect;
    vi.spyOn(heads, 'getBoundingClientRect').mockReturnValue(rect(PAGE_WIDTH));
    vi.spyOn(website, 'getBoundingClientRect').mockReturnValue(rect(PAGE_WIDTH / 2 - 80 + moved()));
  };
  const open = () => {
    const started = start();
    started.deliver(rows(true));
    lay();
    return started;
  };
  const drag = (...xs: number[]) => {
    const [first, ...rest] = xs;
    fireEvent.pointerDown(handle(), { button: 0, clientX: first, pointerId: 1 });
    for (const x of rest) fireEvent.pointerMove(handle(), { clientX: x, pointerId: 1 });
    fireEvent.pointerUp(handle(), { clientX: xs[xs.length - 1], pointerId: 1 });
  };

  test('is on the border of the two heads, not a tab stop, with no text', () => {
    open();
    const heads = document.querySelector('.bookmarks-heads')!;
    expect(heads.contains(handle())).toBe(true);
    expect(handle().textContent).toBe('');
    expect(handle().getAttribute('tabindex')).toBeNull();
    expect(screen.getAllByRole('columnheader')).toHaveLength(2);
    // Not one of the heads' spans: their rules and every count of them stay.
    expect(heads.querySelectorAll(':scope > span')).toHaveLength(2);
  });

  test('moves the border with the pointer, to the right and to the left', () => {
    open();
    expect(moved()).toBe(0);
    drag(300, 320, 360);
    expect(moved()).toBe(60);
    lay();
    drag(300, 280, 250);
    expect(moved()).toBe(10);
  });

  test('keeps Website and Address at 100 at the least', () => {
    open();
    drag(300, 100, -500);
    // Website 220 -> 100.
    expect(moved()).toBe(-120);
    lay();
    drag(0, 900);
    // Address 100: Website 500.
    expect(moved()).toBe(500 - 220);
  });

  test('moves the border at once after the page got narrower than the shift allows', () => {
    open();
    drag(300, 100, -500);
    expect(moved()).toBe(-120);
    // A header of 400: the style holds Website at 100 whatever the shift.
    const heads = document.querySelector<HTMLElement>('.bookmarks-heads')!;
    const website = screen.getAllByRole('columnheader')[0]!;
    const rect = (width: number) => ({ width, left: 0, right: width }) as DOMRect;
    vi.spyOn(heads, 'getBoundingClientRect').mockReturnValue(rect(400));
    vi.spyOn(website, 'getBoundingClientRect').mockReturnValue(rect(100));
    drag(300, 350);
    // Website 150 at 400: 400 / 2 - 80 + shift = 150.
    expect(moved()).toBe(30);
  });

  test('is one property on the list, which the heads and the rows both read', () => {
    open();
    drag(300, 340);
    expect(list().contains(document.querySelector('.bookmarks-heads'))).toBe(true);
    expect(list().contains(screen.getAllByRole('row')[1]!)).toBe(true);
    expect(shift()).toBe('40px');
  });

  test('goes on when the pointer leaves the header, and ends at the release', () => {
    open();
    const capture = vi.fn();
    handle().setPointerCapture = capture;
    fireEvent.pointerDown(handle(), { button: 0, clientX: 300, pointerId: 7 });
    expect(capture).toHaveBeenCalledWith(7);
    fireEvent.pointerMove(handle(), { clientX: 330, pointerId: 7 });
    expect(moved()).toBe(30);
    fireEvent.pointerUp(handle(), { clientX: 330, pointerId: 7 });
    fireEvent.pointerMove(handle(), { clientX: 500, pointerId: 7 });
    expect(moved()).toBe(30);
  });

  test('a press and release without a move changes nothing, and keeps the selection', () => {
    open();
    press('News');
    expect(selected()).toEqual(['News']);
    drag(300);
    expect(shift()).toBe('');
    expect(selected()).toEqual(['News']);
  });

  test('a press on it selects no row and opens no menu', () => {
    open();
    expect(fireEvent.mouseDown(handle())).toBe(true);
    expect(selected()).toEqual([]);
    fireEvent.contextMenu(handle());
    expect(screen.queryByRole('menu')).toBeNull();
  });

  test('a page mounted again has the default columns', () => {
    open();
    drag(300, 380);
    expect(moved()).toBe(80);
    cleanup();
    open();
    expect(shift()).toBe('');
  });
});
