// Copyright 2026 Phinomenon Inc.
// Licensed under the Apache License, Version 2.0; see the LICENSE file.

/*
 * Dragging a row in the bookmark section (HTML5 drag and drop), drawn in the
 * tab list as the sidebar draws it. jsdom has no DataTransfer and no layout:
 * the events carry a plain object and every box is stubbed. Where a drop lands
 * is bookmark-drag.test.ts; this is the section's handling of the events.
 */

import { act, cleanup, createEvent, fireEvent, render } from '@testing-library/react';
import { afterEach, describe, expect, it, onTestFinished, vi } from 'vitest';
import type { BookmarkRowState, PinnedCell } from '../bridge';
import { endSidebarDrag, onSidebarDragEnd, sidebarDrag, startSidebarDrag } from './sidebar-drag';
import { TabList } from './TabList';
import { makeClient, makeTab } from './test-helpers';

/** A DataTransfer as far as the page uses one. */
class Transfer {
  types: string[] = [];
  values = new Map<string, string>();
  effectAllowed = 'uninitialized';
  dropEffect = 'none';
  setData(type: string, value: string) {
    if (!this.types.includes(type)) this.types.push(type);
    this.values.set(type, value);
  }
}

function box(element: Element, top: number, height = 36) {
  vi.spyOn(element, 'getBoundingClientRect').mockReturnValue(new DOMRect(0, top, 240, height));
}

function mark(guid: string, over: Partial<BookmarkRowState> = {}): BookmarkRowState {
  return {
    guid,
    title: guid,
    url: `https://${guid.toLowerCase()}.example/`,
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
    ...over,
  };
}

const A = mark('A');
const F = mark('F', { folder: true, expanded: true });
const F1 = mark('F1', { level: 2 });
const S = mark('S', {
  panes: [{ url: 'https://second.example/', title: 'second', stored: 0 }],
});
const C = mark('C', { folder: true });
const D = mark('D');
/*
 * At 100 the header; the rows from 136 at a pitch of 36: A 136, F 172, F1 208,
 * S 244, C 280, D 316; the divider at 352 to 380; the tab rows from 380 and the
 * New Tab row after them.
 */
const ROWS = [A, F, F1, S, C, D];
const SECTION_TOP = 100;

/** `together`: the section is there as the list is first drawn, not later. */
function setup(items: readonly BookmarkRowState[] = ROWS, together = false) {
  const utils = makeClient();
  const show = (rows: readonly BookmarkRowState[]) => {
    utils.emit({
      bookmarks: { shown: true, title: 'Work', expanded: true, items: rows },
      tabs: { items: [makeTab(1), makeTab(2)] },
    });
  };
  if (together) show(items);
  const { container } = render(<TabList client={utils.client} />);
  if (!together) show(items);
  const list = container.querySelector<HTMLElement>('.tab-list')!;
  const layout = () => {
    let top = SECTION_TOP;
    // Without a bookmark an element of no height stands for the section.
    const section = list.querySelector('.bookmarks, .bm-empty')!;
    for (const row of section.querySelectorAll('.bm-header, .bm-row')) {
      box(row, top);
      top += 36;
    }
    box(section, SECTION_TOP, top - SECTION_TOP);
    box(list.querySelector('.bm-divider')!, top, 28);
    top += 28;
    for (const row of list.querySelectorAll('.tab-row, .new-tab-row')) {
      box(row, top);
      top += 36;
    }
    box(container, SECTION_TOP, 500);
    box(list, SECTION_TOP, 500);
  };
  layout();
  const row = (guid: string) => list.querySelector<HTMLElement>(`[data-guid="${guid}"]`)!;
  const tab = (id: number) => list.querySelector<HTMLElement>(`[data-tab-id="${String(id)}"]`)!;
  const line = () => {
    const found = list.querySelector<HTMLElement>('.bm-drop-line');
    return found ? [found.style.top, found.style.getPropertyValue('--bm-level')] : null;
  };
  const targets = () =>
    Array.from(
      list.querySelectorAll('[data-drop-target]'),
      (el) => el.getAttribute('data-guid') ?? el.className,
    );
  utils.bridge.sent.length = 0;
  return { ...utils, show, list, layout, row, tab, line, targets };
}

function drag(
  type: 'dragEnter' | 'dragOver' | 'drop' | 'dragLeave',
  target: Element,
  y: number,
  data: Transfer,
) {
  const event = createEvent[type](target, { dataTransfer: data });
  Object.defineProperty(event, 'clientX', { value: 100 });
  Object.defineProperty(event, 'clientY', { value: y });
  return fireEvent(target, event);
}

/** A left press on `target` and the drag that follows it from `row`. */
function start(row: Element, target: Element = row) {
  fireEvent.mouseDown(target, { button: 0 });
  const data = new Transfer();
  const started = fireEvent.dragStart(row, { dataTransfer: data });
  return { data, started };
}

afterEach(() => {
  endSidebarDrag();
  vi.restoreAllMocks();
  vi.useRealTimers();
});

describe('what of the bookmark section can be dragged', () => {
  it('is every row, not the header, and never a favicon image by itself', () => {
    const { list } = setup([
      mark('A', { stored: 1 }),
      mark('O', { tab: 7, favicon: 3 }),
      F,
      F1,
      mark('S', {
        tab: 8,
        panes: [
          {
            url: 'https://b.example/',
            title: 'b',
            stored: 0,
            live: { tab: 9, favicon: 4, unloaded: false, audible: false, muted: false },
          },
          { url: 'https://c.example/', title: 'c', stored: 5 },
        ],
      }),
      C,
    ]);
    const rows = Array.from(list.querySelectorAll('.bm-row'));
    expect(rows.map((el) => el.getAttribute('draggable'))).toEqual(rows.map(() => 'true'));
    expect(rows.map((el) => el.getAttribute('data-guid'))).toEqual(['A', 'O', 'F', 'F1', 'S', 'C']);
    expect(list.querySelector('.bm-header')!.getAttribute('draggable')).not.toBe('true');
    const images = Array.from(list.querySelectorAll('.bm-row img'));
    expect(images.map((image) => image.getAttribute('src'))).toEqual([
      '/pinfavicon/A/1.png',
      '/favicon/7/3.png',
      '/favicon/9/4.png',
      '/pinfavicon/S~2/5.png',
    ]);
    expect(images.map((image) => image.getAttribute('draggable'))).toEqual(
      images.map(() => 'false'),
    );
  });

  it('is no row in rename', () => {
    const { bridge, row } = setup();
    act(() => {
      bridge.emit({ type: 'bookmark_edit', guid: 'A' });
    });
    expect(row('A').getAttribute('draggable')).not.toBe('true');
    expect(row('D').getAttribute('draggable')).toBe('true');
  });

  it.each(['A', 'S', 'F', 'C'])(
    'carries one empty marker and leaves the row as it was: %s',
    (guid) => {
      const { row } = setup();
      const before = row(guid).outerHTML;
      const { data, started } = start(row(guid));
      expect(started).toBe(true);
      expect([...data.values]).toEqual([['application/x-phi-bookmark', '']]);
      expect(data.effectAllowed).toBe('move');
      expect(sidebarDrag()).toEqual({ kind: 'bookmark', guid });
      expect(row(guid).outerHTML).toBe(before);
    },
  );

  it('starts no drag from a press on the close or the mute button', () => {
    const { row } = setup([mark('A', { tab: 7, audible: true }), D]);
    for (const button of ['.bm-close', '.bm-mute']) {
      const { data, started } = start(row('A'), row('A').querySelector(button)!);
      expect(started).toBe(false);
      expect(data.types).toEqual([]);
      expect(sidebarDrag()).toBeNull();
    }
    expect(start(row('A'), row('A').querySelector('.bm-title-text')!).started).toBe(true);
  });

  it('goes on from a press whose bookmark opened before the drag started', () => {
    const { row, show, layout, line } = setup();
    const pressed = row('A');
    fireEvent.mouseDown(pressed, { button: 0 });
    show([mark('A', { tab: 7, active: true }), ...ROWS.slice(1)]);
    layout();
    expect(row('A')).toBe(pressed);
    const data = new Transfer();
    expect(fireEvent.dragStart(pressed, { dataTransfer: data })).toBe(true);
    drag('dragOver', row('D'), 340, data);
    expect(line()).not.toBeNull();
  });
});

describe('a bookmark row dragged over the section', () => {
  it('shows the line between two rows, indented to the level it lands at', () => {
    const { row, line, targets } = setup();
    const { data } = start(row('D'));
    expect(drag('dragOver', row('A'), 140, data)).toBe(false);
    expect(data.dropEffect).toBe('move');
    // The edge at 136, less the section's top and half the line's height.
    expect(line()).toEqual(['35px', '1']);
    // The lower half of F1: the end of F.
    drag('dragOver', row('F1'), 230, data);
    expect(line()).toEqual(['143px', '2']);
    expect(targets()).toEqual([]);
  });

  it('marks a closed folder it goes into, with no line', () => {
    const { row, line, targets } = setup();
    const { data } = start(row('A'));
    drag('dragOver', row('C'), 293, data);
    expect(line()).toBeNull();
    expect(targets()).toEqual(['C']);
    drag('dragOver', row('C'), 310, data);
    expect(line()).toEqual(['215px', '1']);
    expect(targets()).toEqual([]);
  });

  // The update that brings the pointer onto another element is a dragenter
  // alone, and on Wayland nothing follows while the pointer rests.
  it('takes an entry as it takes a move', () => {
    const { bridge, row, line } = setup();
    const { data } = start(row('D'));
    bridge.sent.length = 0;
    expect(drag('dragEnter', row('A'), 140, data)).toBe(false);
    expect(data.dropEffect).toBe('move');
    expect(line()).toEqual(['35px', '1']);
    drag('drop', row('A'), 140, data);
    expect(bridge.sent).toEqual([{ type: 'bm_move', guid: 'D', parent: '', before_guid: 'A' }]);
  });

  it('is accepted, with nothing shown, where nothing lands', () => {
    const { bridge, row, line, targets } = setup();
    const { data } = start(row('F'));
    bridge.sent.length = 0;
    drag('dragOver', row('C'), 293, data);
    expect(targets()).toEqual(['C']);
    data.dropEffect = 'none';
    expect(drag('dragOver', row('F1'), 230, data)).toBe(false);
    expect(data.dropEffect).toBe('move');
    expect(line()).toBeNull();
    expect(targets()).toEqual([]);
    drag('drop', row('F1'), 230, data);
    expect(bridge.sent).toEqual([]);
    expect(sidebarDrag()).toBeNull();
  });

  it('takes the header as the first place and the upper half of the divider as the last', () => {
    const { list, row, line } = setup();
    const { data } = start(row('S'));
    drag('dragOver', list.querySelector('.bm-header')!, 110, data);
    expect(line()).toEqual(['35px', '1']);
    drag('dragOver', list.querySelector('.bm-divider')!, 358, data);
    expect(line()).toEqual(['251px', '1']);
  });

  it('keeps what it shows between the rows and drops it outside the list', () => {
    const { list, row, line, targets } = setup();
    const { data } = start(row('D'));
    drag('dragOver', row('A'), 140, data);
    drag('dragLeave', row('A'), 150, data);
    expect(line()).not.toBeNull();
    drag('dragLeave', list, 700, data);
    expect(line()).toBeNull();
    drag('dragOver', row('C'), 293, data);
    drag('dragLeave', list, 700, data);
    expect(targets()).toEqual([]);
  });
});

describe('the drop of a bookmark row', () => {
  it.each([
    ['before a row', 'D', 'A', 140, '', 'A'],
    ['among the rows of an open folder', 'D', 'F1', 212, 'F', 'F1'],
    ['at the end of an open folder', 'A', 'F1', 230, 'F', ''],
    ['into a closed folder', 'A', 'C', 293, 'C', ''],
    ['a folder at the end', 'F', 'D', 345, '', ''],
  ])('sends one move: %s', (_what, guid, over, y, parent, before) => {
    const { bridge, row, line, targets, list } = setup();
    const { data } = start(row(guid));
    drag('dragOver', row(over), y, data);
    bridge.sent.length = 0;
    expect(drag('drop', row(over), y, data)).toBe(false);
    fireEvent.dragEnd(row(guid), { dataTransfer: data });
    expect(bridge.sent).toEqual([{ type: 'bm_move', guid, parent, before_guid: before }]);
    expect(line()).toBeNull();
    expect(targets()).toEqual([]);
    expect(sidebarDrag()).toBeNull();
    // The order is the client's: the rows move with its next slice.
    expect(
      Array.from(list.querySelectorAll('.bm-row'), (el) => el.getAttribute('data-guid')),
    ).toEqual(['A', 'F', 'F1', 'S', 'C', 'D']);
  });

  it("shows the line at the row's own place and sends nothing there", () => {
    const { bridge, row, line } = setup();
    const { data } = start(row('S'));
    drag('dragOver', row('S'), 250, data);
    expect(line()).toEqual(['143px', '1']);
    bridge.sent.length = 0;
    drag('drop', row('S'), 250, data);
    expect(bridge.sent).toEqual([]);
    expect(line()).toBeNull();
    expect(sidebarDrag()).toBeNull();
  });

  it.each(['none', 'move'])('sends nothing for an end without a drop here (%s)', (effect) => {
    const { bridge, row, line, targets } = setup();
    for (const [over, y] of [
      ['A', 140],
      ['C', 293],
    ] as const) {
      const { data } = start(row('D'));
      drag('dragOver', row(over), y, data);
      bridge.sent.length = 0;
      // Escape, a release outside the window, or a web page that took it.
      data.dropEffect = effect;
      fireEvent.dragEnd(row('D'), { dataTransfer: data });
      expect(line()).toBeNull();
      expect(targets()).toEqual([]);
      expect(bridge.sent).toEqual([]);
    }
  });

  it('ends the drag of a row that is no longer listed', () => {
    const { bridge, row, show, layout, line } = setup();
    const { data } = start(row('D'));
    drag('dragOver', row('A'), 140, data);
    show(ROWS.filter((item) => item !== D));
    layout();
    expect(line()).toBeNull();
    expect(sidebarDrag()).toBeNull();
    bridge.sent.length = 0;
    expect(drag('dragOver', row('A'), 140, data)).toBe(true);
    drag('drop', row('A'), 140, data);
    expect(bridge.sent).toEqual([]);
  });
});

describe('a section that goes away during a drag', () => {
  it.each([
    ['line', 'A', 140],
    ['marked folder', 'C', 293],
  ])('comes back without the %s', (_what, over, y) => {
    const { emit, row, show, line, targets } = setup();
    const { data } = start(row('D'));
    drag('dragOver', row(over), y, data);
    emit({ bookmarks: { shown: false, title: 'Work', expanded: true, items: [] } });
    expect(sidebarDrag()).toBeNull();
    show(ROWS);
    expect(line()).toBeNull();
    expect(targets()).toEqual([]);
  });
});

describe('a folder and a drag', () => {
  it('neither opens nor closes, dragged or dragged over, with no timer', () => {
    vi.useFakeTimers();
    const frame = vi.spyOn(window, 'requestAnimationFrame');
    const { bridge, row } = setup();
    for (const guid of ['C', 'F']) {
      const { data } = start(row(guid));
      drag('dragEnter', row('S'), 250, data);
      drag('dragOver', row('S'), 250, data);
      drag('drop', row('S'), 250, data);
      fireEvent.dragEnd(row(guid), { dataTransfer: data });
    }
    const { data } = start(row('D'));
    drag('dragOver', row('C'), 293, data);
    vi.advanceTimersByTime(5000);
    expect(row('C').getAttribute('aria-expanded')).toBe('false');
    expect(row('F').getAttribute('aria-expanded')).toBe('true');
    drag('drop', row('C'), 293, data);
    fireEvent.dragEnd(row('D'), { dataTransfer: data });
    expect(vi.getTimerCount()).toBe(0);
    expect(frame).not.toHaveBeenCalled();
    // Only D's own press, which opens it.
    expect(bridge.sent.filter((message) => message.type === 'bm_click')).toEqual([
      { type: 'bm_click', guid: 'D' },
    ]);
  });
});

/*
 * The section and the tab list both listen on the list's element, the one first
 * whose effect ran first: the section's when both are drawn at once, the list's
 * when the section comes later. A drop is one of theirs in either order.
 */
describe.each([
  ['the section listens first', true],
  ['the list listens first', false],
])('a tab row dragged over the section (%s)', (_order, together) => {
  const listLine = (list: Element) => list.querySelector('.tab-drop-line');

  it('is accepted, with the line or the folder a bookmark would show', () => {
    const { list, row, tab, line, targets } = setup(ROWS, together);
    const { data } = start(tab(2));
    for (const type of ['dragEnter', 'dragOver'] as const) {
      data.dropEffect = 'none';
      expect(drag(type, row('F1'), 212, data)).toBe(false);
      expect(data.dropEffect).toBe('move');
      expect(line()).toEqual(['107px', '2']);
      expect(listLine(list)).toBeNull();
    }
    drag('dragOver', row('C'), 293, data);
    expect(line()).toBeNull();
    expect(targets()).toEqual(['C']);
    drag('dragOver', list.querySelector('.bm-divider')!, 358, data);
    expect(line()).toEqual(['251px', '1']);
    expect(targets()).toEqual([]);
    expect(listLine(list)).toBeNull();
  });

  it.each([
    ['between two top-level rows', 'A', 160, { parent: '', before_guid: 'F' }],
    ['before a row of an open folder', 'F1', 212, { parent: 'F', before_guid: 'F1' }],
    ['at the end of an open folder', 'F1', 230, { parent: 'F', before_guid: '' }],
    ['first in a closed folder', 'C', 293, { parent: 'C', before_guid: '', first: true }],
    ['at the end of the top level', 'D', 345, { parent: '', before_guid: '' }],
  ])('drops as one bookmark: %s', (_what, over, y, place) => {
    const { bridge, list, row, tab, line, targets } = setup(ROWS, together);
    const { data } = start(tab(2));
    drag('dragOver', row(over), y, data);
    bridge.sent.length = 0;
    expect(drag('drop', row(over), y, data)).toBe(false);
    fireEvent.dragEnd(tab(2), { dataTransfer: data });
    expect(bridge.sent).toEqual([{ type: 'tab_bookmark', id: 2, ...place }]);
    expect(line()).toBeNull();
    expect(targets()).toEqual([]);
    expect(sidebarDrag()).toBeNull();
    // No preview: the row and the tab list are the client's.
    expect(tab(2)).not.toBeNull();
    expect(list.querySelectorAll('.bm-row')).toHaveLength(ROWS.length);
  });

  // Mac makes one bookmark of the split, on a closed folder its last row
  // (BookmarkSectionController.swift:180, LocalStore+Bookmark.swift:2467-2470),
  // where a tab is the first (:183).
  it.each([
    ['between two rows', 'A', 160, { parent: '', before_guid: 'F' }],
    ['before a row of an open folder', 'F1', 212, { parent: 'F', before_guid: 'F1' }],
    ['last in a closed folder', 'C', 293, { parent: 'C', before_guid: '' }],
    ['from a tab group, between two rows', 'A', 160, { parent: '', before_guid: 'F' }, 'g'],
    ['from a tab group, into a closed folder', 'C', 293, { parent: 'C', before_guid: '' }, 'g'],
  ])('drops a split row as one bookmark: %s', (_what, over, y, place, group = '') => {
    const { bridge, emit, layout, list, row, line, targets } = setup(ROWS, together);
    const pane = group ? { split: 's', group } : { split: 's' };
    emit({
      tabs: {
        items: [makeTab(1), makeTab(2, pane), makeTab(3, pane)],
        splits: [{ id: 's', layout: 'vertical', tabs: [2, 3] }],
        groups: group ? [{ id: group, title: '', color: 'blue', collapsed: false }] : [],
      },
    });
    layout();
    const split = list.querySelector('.split-row')!;
    const { data, started } = start(split);
    expect(started).toBe(true);
    drag('dragOver', list.querySelector('.tab-row')!, 385, data);
    expect(listLine(list)).not.toBeNull();
    for (const type of ['dragEnter', 'dragOver'] as const) {
      expect(drag(type, row(over), y, data)).toBe(false);
      expect([line() !== null, targets()]).toEqual(over === 'C' ? [false, ['C']] : [true, []]);
      expect(listLine(list)).toBeNull();
    }
    bridge.sent.length = 0;
    drag('drop', row(over), y, data);
    expect(sidebarDrag()).toBeNull();
    fireEvent.dragEnd(split, { dataTransfer: data });
    expect(bridge.sent).toEqual([{ type: 'tab_bookmark', id: 2, ...place }]);
    expect([line(), targets()]).toEqual([null, []]);
  });

  it.each([
    ['between two rows', 'A', 160, { parent: '', before_guid: 'F' }],
    ['first in a closed folder', 'C', 293, { parent: 'C', before_guid: '', first: true }],
  ])("drops a tab group's row as one bookmark: %s", (_what, over, y, place) => {
    const { bridge, emit, layout, list, row, tab, line, targets } = setup(ROWS, together);
    emit({
      tabs: {
        items: [makeTab(1), makeTab(2, { group: 'g' })],
        groups: [{ id: 'g', title: '', color: 'blue', collapsed: false }],
      },
    });
    layout();
    const { data } = start(tab(2));
    expect(drag('dragOver', row(over), y, data)).toBe(false);
    expect([line() !== null, targets()]).toEqual(over === 'A' ? [true, []] : [false, ['C']]);
    expect(listLine(list)).toBeNull();
    bridge.sent.length = 0;
    drag('drop', row(over), y, data);
    fireEvent.dragEnd(tab(2), { dataTransfer: data });
    expect(bridge.sent).toEqual([{ type: 'tab_bookmark', id: 2, ...place }]);
    expect([line(), targets()]).toEqual([null, []]);
    expect(sidebarDrag()).toBeNull();
  });

  /*
   * A tab group by its header (Mac convertGroupToBookmarks,
   * BrowserState.swift:9213-9335), a split in it too (:9252-9265).
   */
  describe.each([
    ['without a split', false],
    ['with a split in it', true],
  ])('a tab group %s', (_kind, split) => {
    it.each([
      ['between two rows', 'A', 160, { parent: '', before_guid: 'F' }],
      ['before a row of an open folder', 'F1', 212, { parent: 'F', before_guid: 'F1' }],
      ['first in a closed folder', 'C', 293, { parent: 'C', before_guid: '', first: true }],
      ['at the end of the top level', 'D', 345, { parent: '', before_guid: '' }],
    ])('is dropped as one folder: %s', (_what, over, y, place) => {
      const { bridge, emit, layout, list, row, line, targets } = setup(ROWS, together);
      const pane = split ? { group: 'g', split: 's' } : { group: 'g' };
      emit({
        tabs: {
          items: [makeTab(1), makeTab(2, pane), makeTab(3, pane), makeTab(4, { group: 'g' })],
          groups: [{ id: 'g', title: 'Work', color: 'blue', collapsed: false }],
          splits: split ? [{ id: 's', layout: 'vertical', tabs: [2, 3] }] : [],
        },
      });
      layout();
      const header = list.querySelector('.tab-group-header')!;
      const { data, started } = start(header);
      expect(started).toBe(true);
      for (const type of ['dragEnter', 'dragOver'] as const) {
        expect(drag(type, row(over), y, data)).toBe(false);
        const into = over === 'C';
        expect([line() !== null, targets()]).toEqual([!into, into ? ['C'] : []]);
        expect(listLine(list)).toBeNull();
      }
      bridge.sent.length = 0;
      drag('drop', row(over), y, data);
      fireEvent.dragEnd(header, { dataTransfer: data });
      expect(bridge.sent).toEqual([{ type: 'group_bookmark', guid: 'g', ...place }]);
      expect([line(), targets()]).toEqual([null, []]);
      expect(sidebarDrag()).toBeNull();
    });
  });

  it("takes the upper half of the divider as the end of the top level and the lower as the list's first place", () => {
    const { bridge, list, tab, line } = setup(ROWS, together);
    const divider = list.querySelector('.bm-divider')!;
    for (const [y, sent, inList] of [
      [358, [{ type: 'tab_bookmark', id: 2, parent: '', before_guid: '' }], false],
      [375, [{ type: 'tab_move', id: 2, before: 1 }], true],
    ] as const) {
      const { data } = start(tab(2));
      drag('dragOver', divider, y, data);
      expect(line() !== null).toBe(!inList);
      expect(listLine(list) !== null).toBe(inList);
      bridge.sent.length = 0;
      drag('drop', divider, y, data);
      expect(bridge.sent).toEqual(sent);
      expect(line()).toBeNull();
      expect(listLine(list)).toBeNull();
      expect(sidebarDrag()).toBeNull();
    }
  });

  it("is the list's again below the section", () => {
    const { bridge, list, row, tab, line } = setup(ROWS, together);
    const { data } = start(tab(1));
    drag('dragOver', row('A'), 140, data);
    drag('dragOver', tab(2), 448, data);
    expect(line()).toBeNull();
    expect(listLine(list)).not.toBeNull();
    bridge.sent.length = 0;
    drag('drop', tab(2), 448, data);
    expect(bridge.sent).toEqual([{ type: 'tab_move', id: 1, before: 0 }]);
    expect(sidebarDrag()).toBeNull();
  });

  it.each(['leaving the list', 'an end without a drop', 'its tab closing'])(
    'shows nothing more after %s',
    (what) => {
      const { bridge, emit, list, row, tab, line, targets } = setup(ROWS, together);
      for (const [over, y] of [
        ['A', 140],
        ['C', 293],
      ] as const) {
        const { data } = start(tab(2));
        drag('dragOver', row(over), y, data);
        expect([line() !== null, targets().length]).toEqual(over === 'A' ? [true, 0] : [false, 1]);
        bridge.sent.length = 0;
        if (what === 'leaving the list') {
          drag('dragLeave', list, 700, data);
        } else if (what === 'an end without a drop') {
          fireEvent.dragEnd(tab(2), { dataTransfer: data });
        } else {
          emit({ tabs: { items: [makeTab(1)] } });
        }
        expect(line()).toBeNull();
        expect(targets()).toEqual([]);
        expect(bridge.sent).toEqual([]);
        emit({ tabs: { items: [makeTab(1), makeTab(2)] } });
        endSidebarDrag();
      }
    },
  );

  it('sets no timer and asks for no animation frame', () => {
    vi.useFakeTimers();
    const frame = vi.spyOn(window, 'requestAnimationFrame');
    const { row, tab } = setup(ROWS, together);
    const { data } = start(tab(2));
    drag('dragEnter', row('C'), 293, data);
    drag('dragOver', row('C'), 293, data);
    vi.advanceTimersByTime(5000);
    expect(row('C').getAttribute('aria-expanded')).toBe('false');
    drag('drop', row('C'), 293, data);
    fireEvent.dragEnd(tab(2), { dataTransfer: data });
    expect(vi.getTimerCount()).toBe(0);
    expect(frame).not.toHaveBeenCalled();
  });
});

/*
 * Mac: a pinned tab dropped in the section is a bookmark there
 * (SidebarTabListViewController.swift:2834-2894, :4814-4825). The grid keeps the
 * dropped cell hidden only for an end that names a surface.
 */
describe.each([
  ['the section listens first', true],
  ['the list listens first', false],
])('a pinned cell dragged over the section (%s)', (_order, together) => {
  const listLine = (list: Element) => list.querySelector('.tab-drop-line');
  const pin = (guid: string): PinnedCell => ({
    guid,
    title: guid,
    url: `https://${guid.toLowerCase()}.example/`,
    icon: '',
    tab: 0,
    active: false,
    unloaded: false,
    favicon: 0,
    stored: 0,
  });

  /** The drag of the cell `guid`: P, or U, a pinned split's. */
  function withPins(guid = 'P') {
    const utils = setup(ROWS, together);
    utils.emit({ pinned: { items: [pin('P'), { ...pin('U'), panes: [pin('U2')] }] } });
    const ends: unknown[] = [];
    const stop = onSidebarDragEnd((_dragged, by) => ends.push(by));
    onTestFinished(stop);
    const data = new Transfer();
    startSidebarDrag(data as unknown as DataTransfer, { kind: 'pin', guid });
    utils.bridge.sent.length = 0;
    return { ...utils, data, ends };
  }

  // A pinned split's cell too, whose first pane names it (Mac BrowserState.swift:
  // 9354-9363).
  const PLACES = [
    ['between two top-level rows', 'A', 160, ['71px', '1'], { parent: '', before_guid: 'F' }],
    ['before a row of a folder', 'F1', 212, ['107px', '2'], { parent: 'F', before_guid: 'F1' }],
    ['at the end of an open folder', 'F1', 230, ['143px', '2'], { parent: 'F', before_guid: '' }],
    ['first in a closed folder', 'C', 293, null, { parent: 'C', before_guid: '', first: true }],
    ['at the end of the top level', 'D', 345, ['251px', '1'], { parent: '', before_guid: '' }],
  ] as const;
  it.each(
    (['P', 'U'] as const).flatMap((guid) => PLACES.map((place) => [guid, ...place] as const)),
  )('drops the cell %s as one bookmark: %s', (guid, _what, over, y, shown, place) => {
    const { bridge, list, row, line, targets, data, ends } = withPins(guid);
    for (const type of ['dragEnter', 'dragOver'] as const) {
      data.dropEffect = 'none';
      expect(drag(type, row(over), y, data)).toBe(false);
      expect(data.dropEffect).toBe('move');
      expect(line()).toEqual(shown);
      expect(targets()).toEqual(shown ? [] : [over]);
      expect(listLine(list)).toBeNull();
    }
    expect(drag('drop', row(over), y, data)).toBe(false);
    expect(bridge.sent).toEqual([{ type: 'pin_bookmark', guid, ...place }]);
    expect(line()).toBeNull();
    expect(targets()).toEqual([]);
    expect(ends).toEqual(['bookmarks']);
  });

  it("takes the upper half of the divider as the end of the top level and the lower as the list's first place", () => {
    for (const [y, sent, by, inList] of [
      [358, [{ type: 'pin_bookmark', guid: 'P', parent: '', before_guid: '' }], 'bookmarks', false],
      [375, [{ type: 'pin_unpin', guid: 'P', before: 1 }], 'list', true],
    ] as const) {
      const { bridge, list, row, line, data, ends } = withPins();
      const divider = list.querySelector('.bm-divider')!;
      drag('dragOver', row('A'), 140, data);
      drag('dragOver', divider, y, data);
      expect(line() !== null).toBe(!inList);
      expect(listLine(list) !== null).toBe(inList);
      expect(drag('drop', divider, y, data)).toBe(false);
      expect(bridge.sent).toEqual(sent);
      expect(line()).toBeNull();
      expect(ends).toEqual([by]);
      cleanup();
    }
  });

  it("is the list's again below the section", () => {
    const { bridge, list, row, tab, line, data, ends } = withPins();
    drag('dragOver', row('A'), 140, data);
    drag('dragOver', tab(2), 440, data);
    expect(line()).toBeNull();
    expect(listLine(list)).not.toBeNull();
    drag('drop', tab(2), 440, data);
    expect(bridge.sent).toEqual([{ type: 'pin_unpin', guid: 'P', before: 0 }]);
    expect(ends).toEqual(['list']);
  });

  it.each(['leaving the list', 'an end without a drop'])('shows nothing more after %s', (what) => {
    for (const [over, y] of [
      ['A', 140],
      ['C', 293],
    ] as const) {
      const { bridge, list, row, line, targets, data } = withPins();
      drag('dragOver', row(over), y, data);
      expect([line() !== null, targets().length]).toEqual(over === 'A' ? [true, 0] : [false, 1]);
      act(() => {
        if (what === 'leaving the list') drag('dragLeave', list, 700, data);
        else endSidebarDrag();
      });
      expect(line()).toBeNull();
      expect(targets()).toEqual([]);
      expect(bridge.sent).toEqual([]);
      endSidebarDrag();
      cleanup();
    }
  });
});

/*
 * Mac: a bookmark dropped among the tabs is a normal tab there
 * (SidebarTabListViewController.swift:3133-3156); the gap under the divider is
 * the list's first slot (:3582-3607). A drop is one message in either order of
 * the two listeners.
 */
describe.each([
  ['the section listens first', true],
  ['the list listens first', false],
])('a bookmark row dragged over the tab list (%s)', (_order, together) => {
  const listLine = (list: Element) =>
    list.querySelector<HTMLElement>('.tab-drop-line')?.style.top ?? null;

  it.each([
    ['before a tab', 385, 1, '279px'],
    ['between two tabs', 410, 2, '315px'],
    ['after the last tab', 440, 0, '351px'],
    ['the New Tab row', 460, 0, '351px'],
    ['the blank area', 550, 0, '351px'],
    ['the lower half of the divider', 375, 1, '279px'],
  ])('drops as one tab: %s', (_what, y, before, top) => {
    const { bridge, list, row, line } = setup(ROWS, together);
    const { data } = start(row('F1'));
    drag('dragOver', row('A'), 140, data);
    expect(line()).not.toBeNull();
    for (const type of ['dragEnter', 'dragOver'] as const) {
      data.dropEffect = 'none';
      expect(drag(type, list, y, data)).toBe(false);
      expect(data.dropEffect).toBe('move');
      expect(listLine(list)).toBe(top);
      expect(line()).toBeNull();
    }
    bridge.sent.length = 0;
    expect(drag('drop', list, y, data)).toBe(false);
    fireEvent.dragEnd(row('F1'), { dataTransfer: data });
    expect(bridge.sent).toEqual([{ type: 'bm_to_tabs', guid: 'F1', before }]);
    expect(listLine(list)).toBeNull();
    expect(sidebarDrag()).toBeNull();
    // No preview: the row and the tab list are the client's.
    expect(row('F1')).not.toBeNull();
    expect(list.querySelectorAll('.tab-row')).toHaveLength(2);
  });

  // One row, one line and one message, whatever its pages (Mac
  // SidebarTabListViewController.swift:1533-1537, BrowserState.swift:9588-9591).
  it.each([
    ['between two tabs', 410, 2, '315px'],
    ['the blank area', 550, 0, '351px'],
    ['the lower half of the divider', 375, 1, '279px'],
  ])('drops a split bookmark once: %s', (_what, y, before, top) => {
    const { bridge, list, row, line } = setup(ROWS, together);
    const { data } = start(row('S'));
    for (const type of ['dragEnter', 'dragOver'] as const) {
      expect(drag(type, list, y, data)).toBe(false);
      expect(list.querySelectorAll('.tab-drop-line')).toHaveLength(1);
      expect(listLine(list)).toBe(top);
      expect(line()).toBeNull();
    }
    bridge.sent.length = 0;
    expect(drag('drop', list, y, data)).toBe(false);
    fireEvent.dragEnd(row('S'), { dataTransfer: data });
    expect(bridge.sent).toEqual([{ type: 'bm_to_tabs', guid: 'S', before }]);
    expect(listLine(list)).toBeNull();
    expect(sidebarDrag()).toBeNull();
  });

  it.each(['F1', 'S'])('makes no split on the middle of a tab row: %s', (guid) => {
    const { bridge, list, row } = setup(ROWS, together);
    const { data } = start(row(guid));
    for (const [y, before] of [
      [396, 1],
      [400, 2],
    ] as const) {
      drag('dragOver', list, y, data);
      expect(listLine(list)).toBe(before === 1 ? '279px' : '315px');
      expect(list.querySelector('.split-drop-placeholder')).toBeNull();
    }
    bridge.sent.length = 0;
    drag('drop', list, 400, data);
    expect(bridge.sent).toEqual([{ type: 'bm_to_tabs', guid, before: 2 }]);
  });

  it('is accepted, with no line and no drop, where a tab would join a group', () => {
    const { bridge, emit, list, layout, row } = setup(ROWS, together);
    emit({
      tabs: {
        items: [makeTab(1, { group: 'g' }), makeTab(2)],
        groups: [{ id: 'g', title: '', color: 'blue', collapsed: false }],
      },
    });
    layout();
    const header = list.querySelector('.tab-group-header')!;
    box(header, 380);
    [...list.querySelectorAll('.tab-row')].forEach((el, index) => {
      box(el, 416 + index * 36);
    });
    for (const y of [410, 430]) {
      const { data } = start(row('A'));
      drag('dragOver', list, 385, data);
      expect(listLine(list)).toBe('279px');
      expect(drag('dragOver', list, y, data)).toBe(false);
      expect(listLine(list)).toBeNull();
      bridge.sent.length = 0;
      drag('drop', list, y, data);
      expect(bridge.sent).toEqual([]);
      expect(sidebarDrag()).toBeNull();
    }
  });

  it.each([
    ['a folder', 'F'],
    ['a closed folder', 'C'],
  ])('is not accepted for %s', (_what, guid) => {
    const { bridge, list, row, line } = setup(ROWS, together);
    const { data } = start(row(guid));
    bridge.sent.length = 0;
    for (const y of [375, 385, 440, 550]) {
      drag('dragOver', row('A'), 140, data);
      for (const type of ['dragEnter', 'dragOver'] as const) {
        expect(drag(type, list, y, data)).toBe(true);
        expect(listLine(list)).toBeNull();
        expect(line()).toBeNull();
      }
      drag('drop', list, y, data);
      expect(bridge.sent).toEqual([]);
    }
  });

  it("is the section's on the upper half of the divider and back among its rows", () => {
    const { bridge, list, row, line } = setup(ROWS, together);
    for (const [y, place] of [
      [358, { parent: '', before_guid: '' }],
      [140, { parent: '', before_guid: 'A' }],
    ] as const) {
      const { data } = start(row('F1'));
      drag('dragOver', list, 410, data);
      expect(listLine(list)).not.toBeNull();
      expect(drag('dragOver', list, y, data)).toBe(false);
      expect(listLine(list)).toBeNull();
      expect(line()).not.toBeNull();
      bridge.sent.length = 0;
      drag('drop', list, y, data);
      expect(bridge.sent).toEqual([{ type: 'bm_move', guid: 'F1', ...place }]);
      expect(sidebarDrag()).toBeNull();
    }
  });

  it('shows and sends nothing more after leaving the list or an end without a drop', () => {
    vi.useFakeTimers();
    const frame = vi.spyOn(window, 'requestAnimationFrame');
    const { bridge, list, row } = setup(ROWS, together);
    const { data } = start(row('A'));
    bridge.sent.length = 0;
    drag('dragOver', list, 410, data);
    expect(listLine(list)).not.toBeNull();
    drag('dragLeave', list, 700, data);
    expect(listLine(list)).toBeNull();
    drag('dragOver', list, 410, data);
    data.dropEffect = 'move';
    fireEvent.dragEnd(row('A'), { dataTransfer: data });
    expect(listLine(list)).toBeNull();
    expect(bridge.sent).toEqual([]);
    expect(vi.getTimerCount()).toBe(0);
    expect(frame).not.toHaveBeenCalled();
  });
});

/*
 * Mac: a folded section is a target on its header, which is marked, and in the
 * gap under it (SidebarTabListViewController.swift:1919-1939, :4781-4842); a
 * Space without bookmarks has only the gap above the separator, which is always
 * there (:926-931, :3384-3394). On the header every kind goes first, a split too
 * (:4784, :2683-2689, :4816).
 */
describe.each([
  ['the section listens first', true],
  ['the list listens first', false],
])('a section that lists no row (%s)', (_order, together) => {
  const listLine = (list: Element) => list.querySelector('.tab-drop-line');
  const HEADER = ['bm-header'];
  const DIVIDER_TOP = { folded: 136, empty: 100 } as const;
  /** The line's place: centred under the header, or inside the list's edge. */
  const LINE = { folded: ['35px', '1'], empty: ['0px', '1'] } as const;

  /** The tab 1, the split 2 3, the group g of 4, and the cells P and U, a pinned split. */
  function withoutRows(state: 'folded' | 'empty') {
    const utils = setup(ROWS, together);
    const cell = (guid: string): PinnedCell => ({
      guid,
      title: guid,
      url: `https://${guid.toLowerCase()}.example/`,
      icon: '',
      tab: 0,
      active: false,
      unloaded: false,
      favicon: 0,
      stored: 0,
    });
    utils.emit({
      bookmarks: { shown: state === 'folded', title: 'Work', expanded: false, items: [] },
      pinned: { items: [cell('P'), { ...cell('U'), panes: [cell('U2')] }] },
      tabs: {
        items: [
          makeTab(1),
          makeTab(2, { split: 's' }),
          makeTab(3, { split: 's' }),
          makeTab(4, { group: 'g' }),
        ],
        groups: [{ id: 'g', title: 'Work', color: 'blue', collapsed: false }],
        splits: [{ id: 's', layout: 'vertical', tabs: [2, 3] }],
      },
    });
    utils.layout();
    const begin = (kind: string) => {
      const source = {
        tab: '[data-tab-id="1"]',
        split: '.split-row',
        'grouped tab': '[data-tab-id="4"]',
        group: '.tab-group-header',
      }[kind];
      if (source !== undefined) {
        const { data } = start(utils.list.querySelector(source)!);
        utils.bridge.sent.length = 0;
        return data;
      }
      utils.bridge.sent.length = 0;
      const data = new Transfer();
      const guid = kind === 'cell' ? 'P' : 'U';
      startSidebarDrag(data as unknown as DataTransfer, { kind: 'pin', guid });
      return data;
    };
    const { list } = utils;
    const shown = () => [utils.line(), utils.targets(), listLine(list)];
    return { ...utils, begin, shown, divider: list.querySelector('.bm-divider')! };
  }

  const KINDS = [
    ['tab', { type: 'tab_bookmark', id: 1 }],
    ['split', { type: 'tab_bookmark', id: 2 }],
    ['grouped tab', { type: 'tab_bookmark', id: 4 }],
    ['group', { type: 'group_bookmark', guid: 'g' }],
    ['cell', { type: 'pin_bookmark', guid: 'P' }],
    ['pinned split', { type: 'pin_bookmark', guid: 'U' }],
  ] as const;

  it.each(KINDS)('folded, marks its header and takes a %s there as its first row', (kind, sent) => {
    const { bridge, list, begin, shown } = withoutRows('folded');
    const header = list.querySelector('.bm-header')!;
    const data = begin(kind);
    for (const y of [101, 135]) {
      for (const type of ['dragEnter', 'dragOver'] as const) {
        data.dropEffect = 'none';
        expect(drag(type, header, y, data)).toBe(false);
        expect(data.dropEffect).toBe('move');
        expect(shown()).toEqual([null, HEADER, null]);
      }
    }
    expect(header.getAttribute('aria-expanded')).toBe('false');
    drag('drop', header, 135, data);
    expect(bridge.sent).toEqual([{ ...sent, parent: '', before_guid: '', first: true }]);
    expect(shown()).toEqual([null, [], null]);
    expect(sidebarDrag()).toBeNull();
  });

  it.each(
    (['folded', 'empty'] as const).flatMap((state) =>
      KINDS.map(([kind, sent]) => [state, kind, sent] as const),
    ),
  )('%s, takes a %s on the upper half of the divider', (state, kind, sent) => {
    const { bridge, begin, shown, divider } = withoutRows(state);
    const top = DIVIDER_TOP[state];
    let data = begin(kind);
    for (const type of ['dragEnter', 'dragOver'] as const) {
      expect(drag(type, divider, top + 13, data)).toBe(false);
      expect(shown()).toEqual([LINE[state], [], null]);
    }
    drag('drop', divider, top + 13, data);
    expect(bridge.sent).toEqual([{ ...sent, parent: '', before_guid: '' }]);
    expect(shown()).toEqual([null, [], null]);
    expect(sidebarDrag()).toBeNull();
    // A change of half swaps the two lines and never shows both.
    data = begin(kind);
    drag('dragOver', divider, top + 5, data);
    expect(shown()).toEqual([LINE[state], [], null]);
    expect(drag('dragOver', divider, top + 14, data)).toBe(false);
    expect(shown()[0]).toBeNull();
    expect(shown()[2] !== null || kind === 'tab').toBe(true);
    drag('dragOver', divider, top + 5, data);
    expect(shown()).toEqual([LINE[state], [], null]);
  });

  it('moves a later group by its header to the first place on the lower half', () => {
    const utils = setup(ROWS, together);
    utils.emit({
      tabs: {
        items: [makeTab(1), makeTab(2, { group: 'g' })],
        groups: [{ id: 'g', title: 'Work', color: 'blue', collapsed: false }],
      },
    });
    utils.layout();
    const divider = utils.list.querySelector('.bm-divider')!;
    const lower = divider.getBoundingClientRect().bottom - 3;
    const { data } = start(utils.list.querySelector('.tab-group-header')!);
    utils.bridge.sent.length = 0;
    drag('dragOver', divider, lower, data);
    expect(utils.line()).toBeNull();
    expect(utils.list.querySelector('.tab-drop-line')).not.toBeNull();
    drag('drop', divider, lower, data);
    expect(utils.bridge.sent).toEqual([{ type: 'group_move', guid: 'g', before: 1 }]);
  });

  it('leaves a first group where it is and takes its first tab out of it on the lower half', () => {
    const utils = setup(ROWS, together);
    utils.emit({
      tabs: {
        items: [makeTab(1, { group: 'g' }), makeTab(2, { group: 'g' }), makeTab(3)],
        groups: [{ id: 'g', title: 'Work', color: 'blue', collapsed: false }],
      },
    });
    utils.layout();
    const divider = utils.list.querySelector('.bm-divider')!;
    const lower = divider.getBoundingClientRect().bottom - 3;
    let { data } = start(utils.list.querySelector('.tab-group-header')!);
    drag('dragOver', divider, lower, data);
    expect([utils.line(), utils.list.querySelector('.tab-drop-line')]).toEqual([null, null]);
    utils.bridge.sent.length = 0;
    drag('drop', divider, lower, data);
    expect(utils.bridge.sent).toEqual([]);
    ({ data } = start(utils.tab(1)));
    utils.bridge.sent.length = 0;
    drag('dragOver', divider, lower, data);
    expect(utils.list.querySelector('.tab-drop-line')).not.toBeNull();
    drag('drop', divider, lower, data);
    expect(utils.bridge.sent).toEqual([{ type: 'tab_move', id: 1, before: 1 }]);
  });

  // The lower half is the list's first place for every kind (the first tab,
  // dragged there, is already at it).
  const FIRST = [
    ['tab', null],
    ['split', { type: 'tab_move', id: 2, before: 1 }],
    ['grouped tab', { type: 'tab_move', id: 4, before: 1 }],
    ['group', { type: 'group_move', guid: 'g', before: 1 }],
    ['cell', { type: 'pin_unpin', guid: 'P', before: 1 }],
    ['pinned split', { type: 'pin_unpin', guid: 'U', before: 1 }],
  ] as const;
  it.each(
    (['folded', 'empty'] as const).flatMap((state) =>
      FIRST.map(([kind, sent]) => [state, kind, sent] as const),
    ),
  )(
    "%s, takes a %s on the lower half of the divider as the list's first place",
    (state, kind, sent) => {
      const { bridge, begin, shown, divider } = withoutRows(state);
      const top = DIVIDER_TOP[state];
      const data = begin(kind);
      for (const type of ['dragEnter', 'dragOver'] as const) {
        expect(drag(type, divider, top + 14, data)).toBe(false);
        expect(data.dropEffect).toBe('move');
        expect(shown()).toEqual([null, [], sent ? expect.anything() : null]);
      }
      drag('drop', divider, top + 14, data);
      expect(bridge.sent).toEqual(sent ? [sent] : []);
      expect(shown()).toEqual([null, [], null]);
      expect(sidebarDrag()).toBeNull();
    },
  );

  it.each([
    ['folded', 120, null, HEADER],
    ['folded', 140, LINE.folded, []],
    ['empty', 105, LINE.empty, []],
  ] as const)(
    '%s, shows nothing more once the drag left or ended (y %i)',
    (state, y, shownLine, marked) => {
      const { bridge, list, tab, begin, line, targets } = withoutRows(state);
      const row = tab(4);
      const under = row.getBoundingClientRect().top + 30;
      const leave: Record<string, (data: Transfer) => void> = {
        'for the tab rows': (data) => drag('dragOver', row, under, data),
        'the list': (data) => drag('dragLeave', list, 700, data),
        // Escape ends the drag without a drop.
        'by Escape': (data) => fireEvent.dragEnd(tab(1), { dataTransfer: data }),
      };
      for (const go of Object.values(leave)) {
        const data = begin('tab');
        drag('dragOver', list, y, data);
        expect([line(), targets()]).toEqual([shownLine, marked]);
        go(data);
        expect([line(), targets()]).toEqual([null, []]);
        endSidebarDrag();
      }
      expect(bridge.sent).toEqual([]);
    },
  );

  // On Wayland nothing follows while the pointer rests: what was shown for the
  // other state would stay, and the drop would go there.
  it.each([
    ['the first bookmark comes', 'empty', 105, true],
    ['the last bookmark goes', 'folded', 140, false],
    ['the last bookmark goes from under the header mark', 'folded', 120, false],
  ] as const)('forgets the place when %s from another window', (_what, state, y, now) => {
    const { bridge, emit, list, begin, shown } = withoutRows(state);
    const data = begin('tab');
    drag('dragOver', list, y, data);
    expect(shown()).not.toEqual([null, [], null]);
    emit({ bookmarks: { shown: now, title: 'Work', expanded: now, items: now ? [A] : [] } });
    expect(shown()).toEqual([null, [], null]);
    fireEvent.dragEnd(list.querySelector('[data-tab-id="1"]')!, { dataTransfer: data });
    expect(bridge.sent).toEqual([]);
  });

  it.each(['folded', 'empty'] as const)('%s, takes no file or link', (state) => {
    const { bridge, list, shown } = withoutRows(state);
    for (const type of ['Files', 'text/uri-list']) {
      const data = new Transfer();
      data.setData(type, '');
      for (const y of [105, 140]) {
        expect(drag('dragOver', list, y, data)).toBe(true);
        expect(shown()).toEqual([null, [], null]);
        expect(drag('drop', list, y, data)).toBe(true);
      }
    }
    expect(bridge.sent).toEqual([]);
  });
});

describe('a window that shows no bookmarks', () => {
  it('has no divider and no place for a bookmark', () => {
    const { client, bridge, emit } = makeClient();
    const { container } = render(<TabList client={client} showBookmarks={false} />);
    emit({
      bookmarks: { shown: false, title: 'Work', expanded: true, items: [] },
      tabs: { items: [makeTab(1), makeTab(2)] },
    });
    const list = container.querySelector<HTMLElement>('.tab-list')!;
    expect(list.querySelector('.bm-divider, .bm-empty')).toBeNull();
    box(container, 100, 500);
    box(list, 100, 500);
    [...list.querySelectorAll('.tab-row, .new-tab-row')].forEach((row, index) => {
      box(row, 100 + index * 36);
    });
    const { data } = start(list.querySelector('[data-tab-id="2"]')!);
    bridge.sent.length = 0;
    drag('dragOver', list, 102, data);
    expect(list.querySelector('.bm-drop-line')).toBeNull();
    drag('drop', list, 102, data);
    // The list's own first place.
    expect(bridge.sent).toEqual([{ type: 'tab_move', id: 2, before: 1 }]);
  });
});
