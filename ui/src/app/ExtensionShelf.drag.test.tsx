// Copyright 2026 Phinomenon Inc.
// Licensed under the Apache License, Version 2.0; see the LICENSE file.

// Dragging a pinned extension's icon in the row above the pinned tabs, in the whole
// sidebar: the row takes the drag over the upper half of the pinned tabs' first row too.
// What the address row's icons do in the same way is in AddressControls.drag.test.tsx,
// where a point falls in extension-drag.test.ts.
import { act, createEvent, fireEvent, render } from '@testing-library/react';
import { afterEach, beforeEach, describe, expect, it, vi } from 'vitest';
import type { BookmarkRowState, PinnedCell, ShellState } from '../bridge';
import { App } from './App';
import { EXTENSION_DRAG_TYPE } from './extension-drag';
import { endSidebarDrag } from './sidebar-drag';
import { makeClient, makeTab, pressAt, shellFocusedAt } from './test-helpers';

/** The parts of a DataTransfer the sidebar uses (jsdom has none). */
class Transfer {
  types: string[] = [];
  effectAllowed = 'uninitialized';
  dropEffect = 'none';
  setData(type: string) {
    if (!this.types.includes(type)) this.types.push(type);
  }
}

const idOf = (letter: string) => letter.toLowerCase().repeat(32);
/** A pinned extension per letter: a capital is pinned by policy. */
const extensions = (letters: string): Pick<ShellState, 'extensions'> => ({
  extensions: {
    items: Array.from(letters, (letter, index) => ({
      id: idOf(letter),
      name: letter,
      pinned: true,
      pinned_index: index,
      badge_text: '',
      badge_background: '',
      badge_text_color: '',
      visible: true,
      enabled: true,
      grayscale: false,
      force_pinned: letter !== letter.toLowerCase(),
      icon: '/exticon/3/x/1.png',
    })),
  },
});
/** A pinned tab per letter. */
const pins = (letters: string): Pick<ShellState, 'pinned'> => ({
  pinned: {
    items: Array.from(letters, (guid): PinnedCell => ({
      guid,
      title: guid,
      url: `https://${guid}.example/`,
      icon: '',
      tab: 0,
      active: false,
      unloaded: false,
      favicon: 0,
      stored: 0,
    })),
  },
});
const BOOKMARK: BookmarkRowState = {
  guid: 'mark',
  title: 'mark',
  url: 'https://mark.example/',
  folder: false,
  level: 1,
  expanded: false,
  tab: 0,
  active: false,
  unloaded: false,
  audible: false,
  muted: false,
  favicon: 0,
  stored: 0,
};

/*
 * The sidebar is 258 wide. The row of icons is at 8, 100: cells 42 by 28, 8 apart, five
 * in a row; with eight icons it ends at 164. The pinned tabs' cells are from 172, their
 * first row's middle at 194.5; the tab area is from 300.
 */
const WIDTH = 258;
const LEFT = 8;
const TOP = 100;
const GRID_TOP = 172;
const TABS_TOP = 300;
const BOXES: readonly (readonly [string, DOMRect])[] = [
  ['.sidebar', new DOMRect(0, 0, WIDTH, 800)],
  ['.extension-shelf', new DOMRect(LEFT, TOP, WIDTH - 16, 64)],
  // Without a pinned tab and with its drop zone closed the region has no box.
  ['.pinned[data-empty]', new DOMRect()],
  ['.pinned', new DOMRect(LEFT, GRID_TOP - 5, WIDTH - 16, 56)],
  ['.pin-grid', new DOMRect(LEFT, GRID_TOP, WIDTH - 16, 45)],
  ['.tabs', new DOMRect(LEFT, TABS_TOP, WIDTH - 16, 400)],
];
type Point = readonly [x: number, y: number];
/** The page's point in the left or the right half of the cell at `index`. */
const cellAt = (index: number, x: number): Point => [
  LEFT + (index % 5) * 50 + x,
  TOP + Math.floor(index / 5) * 36 + 14,
];
const leftOf = (index: number) => cellAt(index, 5);
const rightOf = (index: number) => cellAt(index, 35);
/** Right of the last row's middles: over the pinned tabs' first row, above and below its middle. */
const UPPER_HALF: Point = [240, 194];
const LOWER_HALF: Point = [240, 195];

let frames: Map<number, FrameRequestCallback>;
const requestFrame = vi.fn<typeof window.requestAnimationFrame>();
const animate = vi.fn<Element['animate']>();
const runFrames = () => {
  act(() => {
    const due = [...frames.values()];
    frames.clear();
    for (const callback of due) callback(0);
  });
};

function setup(letters = 'abcdefgh', state: ShellState = pins('PQ')) {
  const utils = makeClient();
  const { container } = render(<App client={utils.client} />);
  utils.emit({
    sidebar: { width: WIDTH },
    tabs: { items: [makeTab(1), makeTab(2)] },
    bookmarks: { shown: true, title: 'Work', expanded: true, items: [BOOKMARK] },
    ...extensions(letters),
    ...state,
  });
  utils.bridge.sent.length = 0;
  const one = (selector: string) => container.querySelector<HTMLElement>(selector)!;
  const icons = () => [...container.querySelectorAll<HTMLElement>('.extension-cell')];
  const icon = (letter: string) => icons().find((cell) => cell.title === letter)!;
  const order = () =>
    icons()
      .map((cell) => cell.title)
      .join('');
  const pinned = () =>
    [...container.querySelectorAll('.pin-grid > *')]
      .map((cell) => cell.getAttribute('data-guid') ?? '_')
      .join('');
  /** A drag event at a point of the page; false when it was accepted. */
  const send = (
    type: 'dragEnter' | 'dragOver' | 'dragLeave' | 'drop',
    [x, y]: Point,
    data: Transfer,
    { on = one('.extension-shelf'), to = null }: { on?: Element; to?: Element | null } = {},
  ) => {
    const event = createEvent[type](on, { dataTransfer: data });
    Object.defineProperties(event, {
      clientX: { value: x },
      clientY: { value: y },
      relatedTarget: { value: to },
    });
    return fireEvent(on, event);
  };
  /** Starts the drag of an element, by default an icon. */
  const start = (what: string | Element) => {
    const data = new Transfer();
    fireEvent.dragStart(typeof what === 'string' ? icon(what) : what, { dataTransfer: data });
    return data;
  };
  const end = (letter: string, data: Transfer) =>
    fireEvent.dragEnd(icon(letter), { dataTransfer: data });
  const sent = (type: string) => utils.bridge.sent.filter((message) => message.type === type);
  return { ...utils, one, icons, icon, order, pinned, send, start, end, sent };
}

beforeEach(() => {
  vi.stubGlobal(
    'ResizeObserver',
    class {
      observe = vi.fn();
      unobserve = vi.fn();
      disconnect = vi.fn();
    },
  );
  vi.spyOn(HTMLElement.prototype, 'getBoundingClientRect').mockImplementation(function (
    this: HTMLElement,
  ) {
    return BOXES.find(([selector]) => this.matches(selector))?.[1] ?? new DOMRect();
  });
  frames = new Map();
  let id = 0;
  requestFrame.mockReset().mockImplementation((callback) => {
    frames.set(++id, callback);
    return id;
  });
  vi.stubGlobal('requestAnimationFrame', requestFrame);
  vi.spyOn(window, 'cancelAnimationFrame').mockImplementation((frame) => {
    frames.delete(frame);
  });
  animate.mockReset();
  Object.defineProperty(Element.prototype, 'animate', { value: animate, configurable: true });
});

afterEach(() => {
  endSidebarDrag();
  shellFocusedAt(Number.NEGATIVE_INFINITY);
  Reflect.deleteProperty(Element.prototype, 'animate');
  vi.unstubAllGlobals();
  vi.restoreAllMocks();
  vi.useRealTimers();
});

// Mac PinnedTabViewController.swift:1310-1328, ExtensionManager.swift:156-176.
describe('which icons above the pinned tabs can be dragged', () => {
  const draggable = (icons: readonly HTMLElement[]) =>
    icons
      .filter((cell) => cell.getAttribute('draggable') === 'true')
      .map((cell) => cell.title)
      .join('');

  it('are those not pinned by policy, never the pictures in them', () => {
    const { icons } = setup('abcdF');
    expect(draggable(icons())).toBe('abcd');
    for (const cell of icons()) {
      expect(cell.querySelector('img')!.getAttribute('draggable')).toBe('false');
    }
  });

  it('are none in an Incognito Space', () => {
    const space = {
      id: 'i',
      name: 'i',
      color: '',
      icon: '',
      theme: '',
      profile: '',
      profile_id: '',
      kind: 'incognito' as const,
    };
    const { icons } = setup('abcde', { spaces: { items: [space], current: 'i', profiles: [] } });
    expect(icons()).toHaveLength(5);
    expect(draggable(icons())).toBe('');
  });
});

describe('a press on an icon above the pinned tabs', () => {
  // Blink starts no drag from a press whose default was prevented.
  it('is left to the browser when it can start a drag, and only then', () => {
    const { icon } = setup('abcdF');
    expect(fireEvent.mouseDown(icon('a'), { button: 0 })).toBe(true);
    expect(fireEvent.mouseDown(icon('F'), { button: 0 })).toBe(false);
    for (const button of [1, 2]) {
      expect(fireEvent.mouseDown(icon('a'), { button })).toBe(false);
    }
  });

  it('gives the web page its keyboard back, runs once and leaves no focus', () => {
    const { icon, bridge } = setup();
    shellFocusedAt(3000);
    pressAt(icon('a'), 0, 2999);
    // What the browser does with it: the button gets the focus, not a visible one.
    const matches = icon('a').matches.bind(icon('a'));
    vi.spyOn(icon('a'), 'matches').mockImplementation(
      (selector) => selector !== ':focus-visible' && matches(selector),
    );
    act(() => {
      icon('a').focus();
    });
    expect(document.activeElement).toBe(icon('a'));
    fireEvent.pointerUp(document.body);
    fireEvent.click(icon('a'));
    expect(document.activeElement).toBe(document.body);
    expect(bridge.sent.map((message) => message.type)).toEqual([
      'focus_content',
      'extension_action',
    ]);
  });
});

// Mac PinnedTabViewController.swift:1231-1285.
describe('a drag over the icons above the pinned tabs', () => {
  it('makes way in both rows and sends one move with the drop', () => {
    const { start, end, send, order, icon, sent, emit } = setup();
    const source = icon('g');
    const data = start('g');
    expect(data.types).toEqual([EXTENSION_DRAG_TYPE]);
    expect(icon('g').style.opacity).toBe('');
    runFrames();
    expect(icon('g').style.opacity).toBe('0');
    expect(send('dragOver', leftOf(1), data)).toBe(false);
    expect(data.dropEffect).toBe('move');
    expect(order()).toBe('agbcdefh');
    expect(icon('g')).toBe(source);
    // An element that comes under the pointer may get a dragenter alone.
    expect(send('dragEnter', rightOf(7), data)).toBe(false);
    expect(order()).toBe('abcdefhg');
    send('dragOver', leftOf(0), data);
    expect(send('drop', leftOf(0), data)).toBe(false);
    end('g', data);
    expect(sent('extension_move')).toEqual([
      { type: 'extension_move', extension: idOf('g'), target: idOf('a'), after: false },
    ]);
    expect(order()).toBe('gabcdefh');
    expect(icon('g').style.opacity).toBe('');
    emit(extensions('gabcdefh'));
    expect(order()).toBe('gabcdefh');
  });

  it('goes on over the upper half of the first pinned row, and drops there', () => {
    const { start, end, send, order, pinned, one, bridge } = setup();
    const data = start('a');
    const on = one('.pin-cell');
    expect(send('dragOver', UPPER_HALF, data, { on })).toBe(false);
    expect(order()).toBe('bcdefgha');
    expect(send('drop', UPPER_HALF, data, { on })).toBe(false);
    end('a', data);
    expect(bridge.sent).toEqual([
      { type: 'extension_move', extension: idOf('a'), target: idOf('h'), after: true },
    ]);
    expect(pinned()).toBe('PQ');
  });

  it.each(['dragOver', 'dragEnter'] as const)(
    'is over nothing below that half: the listed order, the slot still empty (%s)',
    (type) => {
      const { start, end, send, order, pinned, icon, one, bridge } = setup();
      const data = start('a');
      runFrames();
      send('dragOver', UPPER_HALF, data, { on: one('.pin-cell') });
      expect(send(type, LOWER_HALF, data, { on: one('.pin-cell') })).toBe(true);
      expect(order()).toBe('abcdefgh');
      expect(icon('a').style.opacity).toBe('0');
      expect(pinned()).toBe('PQ');
      // Above the rows is the address row.
      send('dragOver', rightOf(1), data);
      expect(order()).toBe('bacdefgh');
      expect(send('dragOver', [20, TOP - 5], data, { on: one('.header') })).toBe(true);
      expect(order()).toBe('abcdefgh');
      send('dragOver', rightOf(1), data);
      expect(order()).toBe('bacdefgh');
      end('a', data);
      expect(order()).toBe('abcdefgh');
      expect(bridge.sent).toEqual([]);
    },
  );

  it('ends 4 below the rows without a pinned tab, whose drop zone stays closed', () => {
    const { start, send, order, one } = setup('abcdefgh', pins(''));
    const data = start('a');
    expect(send('dragOver', [240, 168], data, { on: one('.sidebar') })).toBe(false);
    expect(order()).toBe('bcdefgha');
    expect(send('dragOver', [240, 169], data, { on: one('.sidebar') })).toBe(true);
    expect(order()).toBe('abcdefgh');
    expect(one('.pin-zone')).toBeNull();
  });

  it('shows the listed order out of the sidebar and after Escape', () => {
    const { start, end, send, order, one, bridge } = setup();
    const data = start('a');
    send('dragOver', rightOf(1), data);
    send('dragLeave', rightOf(1), data, { to: one('.pin-cell') });
    expect(order()).toBe('bacdefgh');
    send('dragLeave', rightOf(1), data);
    expect(order()).toBe('abcdefgh');
    send('dragOver', rightOf(1), data);
    end('a', data);
    expect(order()).toBe('abcdefgh');
    expect(bridge.sent).toEqual([]);
  });

  it('is nothing to the bookmark section and the tab list', () => {
    const { start, send, one } = setup();
    const data = start('a');
    expect(send('dragOver', rightOf(1), data)).toBe(false);
    for (const selector of ['.bm-row', '.bookmarks', '.tab-row', '.tab-list']) {
      expect(send('dragOver', [60, 400], data, { on: one(selector) })).toBe(true);
    }
    expect(one('.bm-drop-line')).toBeNull();
    expect(one('.tab-drop-line')).toBeNull();
    expect(one('[data-drop-target]')).toBeNull();
  });
});

/** On an icon, on the row's box beside the last icon, in the 5 above the row and below it. */
const ON_ICONS: readonly (readonly [string, string, Point])[] = [
  ['an icon', '.extension-cell', leftOf(0)],
  ['the row beside its icons', '.extension-shelf', [220, 150]],
  ['the 5 above the row', '.sidebar', [100, TOP - 5]],
  ['the gap below the row', '.sidebar', [100, TOP + 65]],
];
const ICON = leftOf(0);
/** The first and the second place of a grid of three, and the end of its row. */
const FIRST: Point = [LEFT + 10, GRID_TOP + 20];
const SECOND: Point = [LEFT + 110, GRID_TOP + 20];
const LAST: Point = [LEFT + 235, GRID_TOP + 20];

const SPLIT_TABS: ShellState = {
  tabs: {
    items: [makeTab(1), makeTab(2, { split: 's' }), makeTab(3, { split: 's' })],
    splits: [{ id: 's', layout: 'vertical', tabs: [2, 3] }],
  },
};
const GROUPED_TABS: ShellState = {
  tabs: {
    items: [makeTab(5, { group: 'g' })],
    groups: [{ id: 'g', title: 'g', color: 'blue', collapsed: false }],
  },
};
const PANES = ['one', 'two'].map((title) => ({
  title,
  url: `https://${title}.example/`,
  stored: 0,
}));
const marks = (over: Partial<BookmarkRowState>): ShellState => ({
  bookmarks: { shown: true, title: 'Work', expanded: true, items: [{ ...BOOKMARK, ...over }] },
});

/** What the page asks for with a drop of each row before `before`. */
const ROWS: readonly (readonly [string, string, ShellState, object])[] = [
  ['a tab', '.tab-row', {}, { type: 'tab_pin', id: 1 }],
  ['a tab of a group', '.tab-group .tab-row', GROUPED_TABS, { type: 'tab_pin', id: 5 }],
  ['a split', '.split-row', SPLIT_TABS, { type: 'tab_pin', id: 2 }],
  ['a bookmark', '.bm-row', {}, { type: 'bm_pin', guid: 'mark' }],
  ['a split bookmark', '.bm-row', marks({ panes: PANES }), { type: 'bm_pin', guid: 'mark' }],
];

/** The page with its pinned tabs, and the moves of a drag between them and the icons. */
function setupAcross(state: ShellState = {}, pinned = 'PQ') {
  const utils = setup('abcdefgh', { ...pins(pinned), ...state });
  const { one, send, sent } = utils;
  /** From the pinned tabs onto the icons, as the browser tells it: the new element first. */
  const ontoIcons = (data: Transfer, on = '.extension-cell', at: Point = ICON) => {
    const taken = !send('dragEnter', at, data, { on: one(on) });
    send('dragLeave', at, data, { on: one('.pinned'), to: one(on) });
    return taken && !send('dragOver', at, data, { on: one(on) });
  };
  const overGrid = (data: Transfer, at: Point) =>
    send('dragOver', at, data, { on: one('.pinned') });
  const pinsSent = () => [...sent('tab_pin'), ...sent('bm_pin'), ...sent('pin_move')];
  return { ...utils, ontoIcons, overGrid, pinsSent };
}

// Mac has the icons and the pinned tabs in one view: over the icons the pinned tabs stay
// as they last were, and a drop there lands at the place they show
// (PinnedTabViewController.swift:1533-1539, :1573-1592, :1764-1765); a slot goes when the
// drag leaves the view (:1744-1752).
describe('a tab or a bookmark row over the icons above the pinned tabs', () => {
  describe.each(ROWS)('%s', (_, source, state, message) => {
    it.each([
      ['first', [FIRST], '_PQ', 'P'],
      ['between two', [FIRST, SECOND], 'P_Q', 'Q'],
      ['last', [LAST], 'PQ_', ''],
    ] as const)('keeps the slot it had and takes it: %s', (_where, way, shown, before) => {
      const { start, ontoIcons, overGrid, send, order, pinned, one, pinsSent } = setupAcross(state);
      const data = start(one(source));
      for (const at of way) overGrid(data, at);
      expect(pinned()).toBe(shown);
      data.dropEffect = 'none';
      expect(ontoIcons(data)).toBe(true);
      expect(data.dropEffect).toBe('move');
      expect(pinned()).toBe(shown);
      expect(send('drop', ICON, data, { on: one('.extension-cell') })).toBe(false);
      expect(pinsSent()).toEqual([{ ...message, before_guid: before }]);
      expect(order()).toBe('abcdefgh');
    });

    it('goes last when no slot is shown', () => {
      const { start, send, pinned, one, pinsSent } = setupAcross(state);
      const data = start(one(source));
      const on = one('.extension-cell');
      expect(send('dragEnter', ICON, data, { on })).toBe(false);
      expect(send('dragOver', ICON, data, { on })).toBe(false);
      expect(pinned()).toBe('PQ');
      send('drop', ICON, data, { on });
      expect(pinsSent()).toEqual([{ ...message, before_guid: '' }]);
      expect(pinned()).toBe('PQ_');
    });
  });

  it.each(ON_ICONS)('is over them on %s', (_, on, at) => {
    const { start, ontoIcons, overGrid, send, pinned, one, sent } = setupAcross();
    const data = start(one('.tab-row'));
    overGrid(data, FIRST);
    expect(ontoIcons(data, on, at)).toBe(true);
    expect(pinned()).toBe('_PQ');
    expect(send('drop', at, data, { on: one(on) })).toBe(false);
    expect(sent('tab_pin')).toEqual([{ type: 'tab_pin', id: 1, before_guid: 'P' }]);
  });

  it.each([
    ['the tab list', '.tab-list', [60, 400]],
    ['the address row', '.header', [60, TOP - 20]],
    ['the sidebar beside them', '.sidebar', [3, TOP + 10]],
    ['nothing of the page', null, [0, 0]],
  ] as const)('closes the slot on leaving them for %s, for good', (_, to, at) => {
    const { start, ontoIcons, overGrid, send, pinned, one, pinsSent } = setupAcross();
    const data = start(one('.tab-row'));
    overGrid(data, FIRST);
    ontoIcons(data);
    expect(pinned()).toBe('_PQ');
    if (to) send('dragEnter', at, data, { on: one(to) });
    send('dragLeave', at, data, { on: one('.extension-cell'), to: to && one(to) });
    expect(pinned()).toBe('PQ');
    expect(ontoIcons(data)).toBe(true);
    expect(pinned()).toBe('PQ');
    expect(pinsSent()).toEqual([]);
  });

  // The gap is the sidebar's own: no other element, so no dragleave.
  it('closes the slot further above them than 5, where it is not taken', () => {
    const { start, ontoIcons, overGrid, send, pinned, one } = setupAcross();
    const data = start(one('.tab-row'));
    overGrid(data, FIRST);
    ontoIcons(data, '.sidebar', [100, TOP - 5]);
    expect(pinned()).toBe('_PQ');
    expect(send('dragOver', [100, TOP - 6], data, { on: one('.sidebar') })).toBe(true);
    expect(pinned()).toBe('PQ');
  });

  it('moves the slot on back among the pinned tabs', () => {
    const { start, ontoIcons, overGrid, send, pinned, one } = setupAcross();
    const data = start(one('.tab-row'));
    overGrid(data, FIRST);
    ontoIcons(data);
    send('dragEnter', SECOND, data, { on: one('.pinned') });
    send('dragLeave', SECOND, data, { on: one('.extension-cell'), to: one('.pinned') });
    expect(pinned()).toBe('P_Q');
  });

  it('keeps the slot after the drop until the next pinned tabs, not after Escape', () => {
    const { start, ontoIcons, overGrid, send, pinned, one, emit } = setupAcross();
    const row = one('.tab-row');
    let data = start(row);
    overGrid(data, FIRST);
    ontoIcons(data);
    fireEvent.dragEnd(row, { dataTransfer: data });
    expect(pinned()).toBe('PQ');
    data = start(row);
    overGrid(data, FIRST);
    ontoIcons(data);
    send('drop', ICON, data, { on: one('.extension-cell') });
    fireEvent.dragEnd(row, { dataTransfer: data });
    expect(pinned()).toBe('_PQ');
    emit(pins('NPQ'));
    expect(pinned()).toBe('NPQ');
  });

  it('is the first pinned tab, its drop zone open and not lit', () => {
    const { start, ontoIcons, send, one, emit, sent } = setupAcross({}, '');
    const row = one('.tab-row');
    const data = start(row);
    const on = one('.extension-cell');
    // By a jump: the zone opens with this event.
    expect(send('dragEnter', ICON, data, { on })).toBe(false);
    expect(one('.pin-zone')).not.toBeNull();
    send('dragOver', FIRST, data, { on: one('.pinned') });
    expect(one('.pin-zone[data-over]')).not.toBeNull();
    expect(ontoIcons(data)).toBe(true);
    expect(one('.pin-zone')).not.toBeNull();
    expect(one('.pin-zone[data-over]')).toBeNull();
    expect(send('drop', ICON, data, { on })).toBe(false);
    fireEvent.dragEnd(row, { dataTransfer: data });
    expect(sent('tab_pin')).toEqual([{ type: 'tab_pin', id: 1, before_guid: '' }]);
    expect(one('.pin-zone')).not.toBeNull();
    emit(pins('N'));
    expect(one('.pin-zone')).toBeNull();
  });
});

describe('a pinned tab over the icons above the pinned tabs', () => {
  it.each([
    ['P', LAST, 'QRP', ''],
    ['R', FIRST, 'RPQ', 'P'],
  ] as const)('takes the place it is shown at, a split too: %s', (guid, at, shown, before) => {
    const [first, ...rest] = pins('PQR').pinned!.items;
    const split = { ...first!, panes: pins('S').pinned!.items };
    const { start, ontoIcons, overGrid, send, pinned, one, pinsSent, emit } = setupAcross({
      pinned: { items: [split, ...rest] },
    });
    const cell = one(`.pin-cell[data-guid=${guid}]`);
    const data = start(cell);
    overGrid(data, at);
    expect(ontoIcons(data)).toBe(true);
    expect(pinned()).toBe(shown);
    expect(send('drop', ICON, data, { on: one('.extension-cell') })).toBe(false);
    fireEvent.dragEnd(cell, { dataTransfer: data });
    expect(pinsSent()).toEqual([{ type: 'pin_move', guid, before_guid: before }]);
    expect(pinned()).toBe(shown);
    emit(pins(shown));
    expect(pinned()).toBe(shown);
  });

  it('stays where it was when it never made way', () => {
    const { start, ontoIcons, send, pinned, one, pinsSent } = setupAcross();
    const data = start(one('.pin-cell'));
    expect(ontoIcons(data)).toBe(true);
    expect(send('drop', ICON, data, { on: one('.extension-cell') })).toBe(false);
    expect(pinned()).toBe('PQ');
    expect(pinsSent()).toEqual([]);
  });
});

describe('another drag over the icons above the pinned tabs', () => {
  it.each([
    ['a bookmark folder', '.bm-row', marks({ folder: true, url: '' })],
    ['a tab group', '.tab-group-header', GROUPED_TABS],
    ['a file', null, {}],
    ['an icon of another window', null, {}],
  ])('is neither taken nor kept from the others: %s', (what, source, state) => {
    const { start, send, order, pinned, one, bridge } = setupAcross(state);
    const data = source ? start(one(source)) : new Transfer();
    if (what === 'a file') data.setData('Files');
    if (what === 'an icon of another window') data.setData(EXTENSION_DRAG_TYPE);
    expect(data.types).toHaveLength(1);
    const passed = vi.fn();
    for (const type of ['dragenter', 'dragover', 'drop']) window.addEventListener(type, passed);
    for (const on of [one('.extension-cell'), one('.extension-shelf')]) {
      for (const type of ['dragEnter', 'dragOver', 'drop'] as const) {
        expect(send(type, ICON, data, { on })).toBe(true);
      }
    }
    for (const type of ['dragenter', 'dragover', 'drop']) window.removeEventListener(type, passed);
    expect(passed).toHaveBeenCalledTimes(6);
    expect(order()).toBe('abcdefgh');
    expect(pinned()).toBe('PQ');
    expect(bridge.sent).toEqual([]);
  });

  // The pinned tabs' region begins 5 above their cells (Mac PinnedTabViewController.swift:11-17).
  it.each(['dragEnter', 'dragOver'] as const)(
    'is the pinned tabs in the 5 above them (%s)',
    (type) => {
      const { start, send, order, pinned, one, sent } = setup();
      const above: Point = [LEFT + 200, GRID_TOP - 3];
      const cell = start(one('.pin-cell'));
      send('dragOver', [LEFT + 200, GRID_TOP + 20], cell, { on: one('.pinned') });
      expect(send(type, above, cell, { on: one('.pinned') })).toBe(false);
      expect(pinned()).toBe('QP');
      send('drop', above, cell, { on: one('.pinned') });
      expect(sent('pin_move')).toEqual([{ type: 'pin_move', guid: 'P', before_guid: '' }]);
      const tab = start(one('.tab-row'));
      expect(send(type, above, tab, { on: one('.pinned') })).toBe(false);
      expect(pinned()).toContain('_');
      expect(order()).toBe('abcdefgh');
      expect(sent('extension_move')).toEqual([]);
    },
  );
});

// Mac PinnedTabViewController.swift:1278-1285, which reads no Reduce Motion setting.
describe('the slide of the icons that make way above the pinned tabs', () => {
  /** The icons that slid since the last call, each with where it came from. */
  const slides = () => {
    const found = animate.mock.contexts.map((cell, at) => {
      const [keyframes, options] = animate.mock.calls[at]!;
      expect(options).toEqual({ duration: 200, easing: 'ease-in-out' });
      return [(cell as HTMLElement).title, (keyframes as Keyframe[])[0]!['transform']];
    });
    animate.mockClear();
    return found;
  };

  it.each([false, true])(
    'is 200 ms from the old cell, with no timer (reduced motion: %s)',
    (reduced) => {
      vi.stubGlobal('matchMedia', (query: string) => ({
        matches: reduced && query.includes('prefers-reduced-motion'),
        addEventListener: vi.fn(),
        removeEventListener: vi.fn(),
      }));
      vi.useFakeTimers({ toFake: ['setTimeout', 'clearTimeout', 'setInterval', 'clearInterval'] });
      const { start, end, send, emit } = setup('abcdef');
      const timers = vi.getTimerCount();
      requestFrame.mockClear();
      expect(slides()).toEqual([]);
      const data = start('f');
      runFrames();
      expect(slides()).toEqual([]);
      send('dragOver', leftOf(4), data);
      expect(slides()).toEqual([
        ['f', 'translate(-200px, 36px)'],
        ['e', 'translate(200px, -36px)'],
      ]);
      send('dragOver', leftOf(4), data);
      expect(slides()).toEqual([]);
      send('dragLeave', leftOf(4), data);
      expect(slides()).toHaveLength(2);
      send('drop', leftOf(4), data);
      expect(slides()).toEqual([
        ['f', 'translate(-200px, 36px)'],
        ['e', 'translate(200px, -36px)'],
      ]);
      end('f', data);
      emit(extensions('abcdfe'));
      expect(slides()).toEqual([]);
      expect(vi.getTimerCount()).toBe(timers);
      expect(requestFrame).toHaveBeenCalledTimes(1);
    },
  );

  it('is left out where elements cannot be animated', () => {
    Reflect.deleteProperty(Element.prototype, 'animate');
    const { start, send, order } = setup();
    send('dragOver', leftOf(1), start('c'));
    expect(order()).toBe('acbdefgh');
  });
});
