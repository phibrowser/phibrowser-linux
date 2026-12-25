// Copyright 2026 Phinomenon Inc.
// Licensed under the Apache License, Version 2.0; see the LICENSE file.

/*
 * Drags between the pinned grid, the bookmark section and the tab list, drawn
 * as the sidebar draws them. jsdom has no DataTransfer and no layout: the events carry a
 * plain object and every box is stubbed.
 */

import { act, createEvent, fireEvent, render } from '@testing-library/react';
import { afterEach, beforeEach, describe, expect, it, vi } from 'vitest';
import type { PinnedCell, ShellState } from '../bridge';
import { PinnedGrid } from './PinnedGrid';
import { endSidebarDrag, sidebarDrag } from './sidebar-drag';
import { TabList } from './TabList';
import { makeClient, makeTab } from './test-helpers';

class Transfer {
  types: string[] = [];
  effectAllowed = 'uninitialized';
  dropEffect = 'none';
  setData(type: string) {
    if (!this.types.includes(type)) this.types.push(type);
  }
}

const cells = (guids: string): PinnedCell[] =>
  Array.from(guids, (guid) => ({
    guid,
    title: guid,
    url: `https://${guid}.example/`,
    icon: '',
    tab: 0,
    active: false,
    unloaded: false,
    favicon: 0,
    stored: 0,
  }));

function box(element: Element, left: number, top: number, width: number, height: number) {
  vi.spyOn(element, 'getBoundingClientRect').mockReturnValue(new DOMRect(left, top, width, height));
}

type Point = readonly [number, number];

/*
 * The grid is laid out for a width of 240 (three columns of 69.3 at a pitch of
 * 77.3, rows of 45 at a pitch of 53) from 8, 100; its region ends below its
 * second row. The list is from 0, 300: rows at a pitch of 36.
 */
const cellAt = (index: number): Point => [
  8 + 30 + (index % 3) * 77,
  100 + 20 + Math.floor(index / 3) * 53,
];
const GAP: Point = [8 + 73, 120];
const BAND: Point = [30, 100 + 98 + 3];
const rowAt = (index: number, part: 'upper' | 'lower'): Point => [
  100,
  300 + index * 36 + (part === 'upper' ? 4 : 32),
];
const BLANK: Point = [100, 700];
const OUTSIDE: Point = [600, 400];

const animate = vi.fn();
let frames: FrameRequestCallback[];

function setup(guids = 'ABCD', state: Partial<ShellState> = {}) {
  const utils = makeClient();
  const { container } = render(
    <>
      <PinnedGrid client={utils.client} />
      <div className="tabs">
        <TabList client={utils.client} />
      </div>
    </>,
  );
  utils.emit({
    pinned: { items: cells(guids) },
    tabs: { items: [makeTab(1), makeTab(2), makeTab(3)] },
    ...state,
  });
  const region = container.querySelector<HTMLElement>('.pinned')!;
  const list = container.querySelector<HTMLElement>('.tab-list')!;
  box(region, 8, 95, 224, 109);
  box(region.querySelector('.pin-grid')!, 8, 100, 224, 98);
  box(list.parentElement!, 0, 300, 240, 500);
  box(list, 0, 300, 240, 500);
  const rows = () =>
    list.querySelectorAll('.tab-rows .tab-row, .tab-rows .split-row, .tab-group-header');
  const layRows = () => {
    [...rows(), list.querySelector('.new-tab-row')!].forEach((row, index) => {
      box(row, 0, 300 + index * 36, 240, 36);
    });
  };
  layRows();
  /** The grid's places in order, `_` for the empty slot. */
  const grid = () =>
    Array.from(
      region.querySelector('.pin-grid')!.children,
      (node) => (node as HTMLElement).dataset['guid'] ?? '_',
    ).join('');
  const cell = (guid: string) => region.querySelector<HTMLElement>(`[data-guid="${guid}"]`)!;
  const row = (id: number) => list.querySelector<HTMLElement>(`[data-tab-id="${String(id)}"]`)!;
  const line = () => list.querySelector<HTMLElement>('.tab-drop-line')?.style.top ?? null;
  const send = (
    type: 'dragEnter' | 'dragOver' | 'drop' | 'dragLeave',
    target: Element,
    at: Point,
    data: Transfer,
  ) => {
    const event = createEvent[type](target, { dataTransfer: data });
    Object.defineProperty(event, 'clientX', { value: at[0] });
    Object.defineProperty(event, 'clientY', { value: at[1] });
    return fireEvent(target, event);
  };
  const start = (source: Element) => {
    const data = new Transfer();
    fireEvent.mouseDown(source, { button: 0 });
    fireEvent.dragStart(source, { dataTransfer: data });
    utils.bridge.sent.length = 0;
    return data;
  };
  const end = (source: Element, data: Transfer) =>
    fireEvent.dragEnd(source, { dataTransfer: data });
  return { ...utils, region, list, layRows, grid, cell, row, line, send, start, end };
}

const runFrames = () => {
  act(() => {
    for (const callback of frames.splice(0)) callback(0);
  });
};

beforeEach(() => {
  frames = [];
  vi.stubGlobal('requestAnimationFrame', (callback: FrameRequestCallback) => frames.push(callback));
  animate.mockClear();
  Object.defineProperty(Element.prototype, 'animate', { value: animate, configurable: true });
});

afterEach(() => {
  endSidebarDrag();
  Reflect.deleteProperty(Element.prototype, 'animate');
  vi.unstubAllGlobals();
  vi.restoreAllMocks();
  vi.useRealTimers();
});

describe('a tab row dragged over the pinned grid', () => {
  it('opens an empty slot where the pointer is and the cells make way', () => {
    const { region, row, grid, line, send, start } = setup();
    const data = start(row(2));
    expect(send('dragOver', region, cellAt(1), data)).toBe(false);
    expect(data.dropEffect).toBe('move');
    expect(grid()).toBe('A_BCD');
    expect(line()).toBeNull();
    const slot = region.querySelector('.pin-slot')!;
    expect(slot.getAttribute('aria-hidden')).toBe('true');
    // B, C and D slid from their places; A did not.
    expect(animate).toHaveBeenCalledTimes(3);
    // Over a gap: as it is. Over another cell: there.
    expect(send('dragOver', region, GAP, data)).toBe(false);
    expect(grid()).toBe('A_BCD');
    send('dragOver', region, cellAt(3), data);
    expect(grid()).toBe('ABC_D');
    send('dragOver', region, cellAt(0), data);
    expect(grid()).toBe('_ABCD');
  });

  it('takes the band below the last row, and a gap before any cell, as the end', () => {
    const { region, row, grid, send, start, end } = setup();
    let data = start(row(2));
    send('dragOver', region, BAND, data);
    expect(grid()).toBe('ABCD_');
    end(row(2), data);
    data = start(row(2));
    send('dragOver', region, GAP, data);
    expect(grid()).toBe('ABCD_');
  });

  it('grows by a row for a slot that needs one', () => {
    const { region, row, grid, send, start, end } = setup('ABC');
    expect(region.style.height).toBe('56px');
    const data = start(row(2));
    send('dragOver', region, cellAt(0), data);
    expect(grid()).toBe('_ABC');
    expect(region.style.height).toBe('109px');
    end(row(2), data);
    expect(region.style.height).toBe('56px');
  });

  it('closes the slot when the pointer leaves the grid, not between its cells', () => {
    const { region, list, row, grid, line, send, start } = setup();
    const data = start(row(3));
    send('dragOver', region, cellAt(1), data);
    send('dragLeave', region, cellAt(2), data);
    expect(grid()).toBe('A_BCD');
    send('dragLeave', region, rowAt(0, 'upper'), data);
    expect(grid()).toBe('ABCD');
    send('dragOver', list, rowAt(0, 'upper'), data);
    expect(line()).toBe('-1px');
    // The next visit starts afresh: a gap is the end again.
    send('dragOver', region, GAP, data);
    expect(grid()).toBe('ABCD_');
  });

  it.each(['none', 'move'])('closes the slot at an end without a drop (%s)', (effect) => {
    const { region, row, grid, bridge, send, start, end } = setup();
    const data = start(row(2));
    send('dragOver', region, cellAt(1), data);
    data.dropEffect = effect;
    end(row(2), data);
    expect(grid()).toBe('ABCD');
    expect(bridge.sent).toEqual([]);
  });

  it('closes the slot when the dragged tab is gone', () => {
    const { region, row, grid, emit, send, start } = setup();
    const data = start(row(2));
    send('dragOver', region, cellAt(1), data);
    emit({ tabs: { items: [makeTab(1), makeTab(3)] } });
    expect(grid()).toBe('ABCD');
    expect(send('dragOver', region, cellAt(1), data)).toBe(true);
  });

  it('pins the tab at the slot by one message and keeps the slot until the next slice', () => {
    const { region, row, grid, bridge, emit, send, start, end } = setup();
    const data = start(row(2));
    send('dragOver', region, cellAt(1), data);
    expect(send('drop', region, GAP, data)).toBe(false);
    end(row(2), data);
    expect(bridge.sent).toEqual([{ type: 'tab_pin', id: 2, before_guid: 'B' }]);
    expect(grid()).toBe('A_BCD');
    // The tab leaves the list first.
    emit({ tabs: { items: [makeTab(1), makeTab(3)] } });
    expect(grid()).toBe('A_BCD');
    animate.mockClear();
    emit({ pinned: { items: cells('ANBCD') } });
    expect(grid()).toBe('ANBCD');
    expect(animate).not.toHaveBeenCalled();
  });

  it('names no cell for the end, and closes the slot on a slice that refused', () => {
    const { region, row, grid, bridge, emit, send, start, end } = setup();
    const data = start(row(2));
    send('dragOver', region, BAND, data);
    send('drop', region, BAND, data);
    end(row(2), data);
    expect(bridge.sent).toEqual([{ type: 'tab_pin', id: 2, before_guid: '' }]);
    emit({ pinned: { items: cells('ABCD') } });
    expect(grid()).toBe('ABCD');
  });

  // The event for an element the pointer comes onto is a dragenter alone.
  it('pins at the cell under a release right after the pointer came in', () => {
    const { region, row, bridge, send, start } = setup();
    const data = start(row(2));
    expect(send('dragEnter', region, cellAt(2), data)).toBe(false);
    send('drop', region, cellAt(2), data);
    expect(bridge.sent).toEqual([{ type: 'tab_pin', id: 2, before_guid: 'C' }]);
  });

  it("opens no slot for a tab's marker while no tab row is dragged", () => {
    const { region, cell, grid, send, start } = setup();
    const marked = Object.assign(new Transfer(), { types: ['application/x-phi-tab'] });
    expect(send('dragOver', region, cellAt(1), marked)).toBe(true);
    start(cell('A'));
    expect(send('dragOver', region, cellAt(1), marked)).toBe(true);
    expect(grid()).toBe('ABCD');
  });
});

describe("a tab group's row dragged over the pinned grid", () => {
  const GROUP = {
    tabs: {
      items: [makeTab(1), makeTab(2, { group: 'g' }), makeTab(3, { group: 'g' })],
      groups: [{ id: 'g', title: '', color: 'blue' as const, collapsed: false }],
    },
  };

  it('pins the tab at the slot by one message and keeps the slot until the next slice', () => {
    const { region, row, grid, line, bridge, emit, send, start, end } = setup('ABCD', GROUP);
    const data = start(row(3));
    expect(send('dragOver', region, cellAt(1), data)).toBe(false);
    expect(grid()).toBe('A_BCD');
    expect(line()).toBeNull();
    send('drop', region, cellAt(1), data);
    end(row(3), data);
    expect(bridge.sent).toEqual([{ type: 'tab_pin', id: 3, before_guid: 'B' }]);
    expect(grid()).toBe('A_BCD');
    emit({ pinned: { items: cells('ANBCD') } });
    expect(grid()).toBe('ANBCD');
  });

  it('opens the zone of an empty grid and is its only cell there', () => {
    const utils = makeClient();
    const { container } = render(
      <div className="sidebar">
        <PinnedGrid client={utils.client} />
        <div className="tabs">
          <TabList client={utils.client} />
        </div>
      </div>,
    );
    utils.emit({ pinned: { items: [] }, ...GROUP });
    const sidebar = container.querySelector('.sidebar')!;
    const tabs = container.querySelector('.tabs')!;
    box(sidebar, 0, 0, 240, 800);
    box(tabs, 0, 100, 240, 600);
    const row = container.querySelector('[data-tab-id="3"]')!;
    const data = new Transfer();
    fireEvent.mouseDown(row, { button: 0 });
    fireEvent.dragStart(row, { dataTransfer: data });
    const send = (type: 'dragOver' | 'drop', target: Element) => {
      const event = createEvent[type](target, { dataTransfer: data });
      Object.defineProperty(event, 'clientX', { value: 100 });
      Object.defineProperty(event, 'clientY', { value: 50 });
      return fireEvent(target, event);
    };
    expect(container.querySelector('.pin-zone')).toBeNull();
    send('dragOver', sidebar);
    const zone = container.querySelector('.pin-zone')!;
    expect(zone).not.toBeNull();
    utils.bridge.sent.length = 0;
    expect(send('dragOver', zone)).toBe(false);
    send('drop', zone);
    expect(utils.bridge.sent).toEqual([{ type: 'tab_pin', id: 3, before_guid: '' }]);
    expect(container.querySelector('.pin-zone')).not.toBeNull();
    utils.emit({ pinned: { items: cells('A') } });
    expect(container.querySelector('.pin-zone')).toBeNull();
  });
});

/*
 * Mac pins the whole split as one cell (PinnedTabViewController.swift:1612-1620,
 * BrowserState+Split.swift:1258-1319); the page names it by its first pane.
 */
describe('a split row dragged over the pinned grid', () => {
  const SPLIT = {
    tabs: {
      items: [makeTab(1), makeTab(2, { split: 's' }), makeTab(3, { split: 's' })],
      splits: [{ id: 's', layout: 'vertical' as const, tabs: [2, 3] }],
    },
  };

  const GROUPED = {
    tabs: {
      items: SPLIT.tabs.items.map((tab) => (tab.split ? { ...tab, group: 'g' } : tab)),
      splits: SPLIT.tabs.splits,
      groups: [{ id: 'g', title: '', color: 'blue' as const, collapsed: false }],
    },
  };

  it.each([
    ['in no group', SPLIT],
    ['in a tab group', GROUPED],
  ])('opens one empty slot, and its drop pins the split there: %s', (_what, tabs) => {
    const { region, list, grid, line, bridge, emit, send, start, end } = setup('ABCD', tabs);
    const split = list.querySelector('.split-row')!;
    const data = start(split);
    send('dragOver', list, rowAt(0, 'upper'), data);
    expect(line()).not.toBeNull();
    send('dragLeave', list, cellAt(1), data);
    for (const type of ['dragEnter', 'dragOver'] as const) {
      expect(send(type, region, cellAt(1), data)).toBe(false);
      expect(grid()).toBe('A_BCD');
    }
    expect(line()).toBeNull();
    expect(send('drop', region, cellAt(1), data)).toBe(false);
    end(split, data);
    expect(bridge.sent).toEqual([{ type: 'tab_pin', id: 2, before_guid: 'B' }]);
    expect(grid()).toBe('A_BCD');
    expect(sidebarDrag()).toBeNull();
    emit({ pinned: { items: cells('ABCD') } });
    expect(grid()).toBe('ABCD');
  });

  it('closes the slot at an end without a drop', () => {
    const { region, list, grid, bridge, send, start, end } = setup('ABCD', SPLIT);
    const split = list.querySelector('.split-row')!;
    const data = start(split);
    send('dragOver', region, BAND, data);
    expect(grid()).toBe('ABCD_');
    end(split, data);
    expect(grid()).toBe('ABCD');
    expect(bridge.sent).toEqual([]);
  });

  it('opens the zone of an empty grid, which takes it', () => {
    const utils = makeClient();
    const { container } = render(
      <div className="sidebar">
        <PinnedGrid client={utils.client} />
        <div className="tabs">
          <TabList client={utils.client} />
        </div>
      </div>,
    );
    utils.emit({ pinned: { items: [] }, ...SPLIT });
    const sidebar = container.querySelector('.sidebar')!;
    box(sidebar, 0, 0, 240, 800);
    box(container.querySelector('.tabs')!, 0, 100, 240, 600);
    const split = container.querySelector('.split-row')!;
    const data = new Transfer();
    fireEvent.mouseDown(split, { button: 0 });
    fireEvent.dragStart(split, { dataTransfer: data });
    const send = (type: 'dragOver' | 'drop', target: Element) => {
      const event = createEvent[type](target, { dataTransfer: data });
      Object.defineProperty(event, 'clientX', { value: 100 });
      Object.defineProperty(event, 'clientY', { value: 50 });
      return fireEvent(target, event);
    };
    send('dragOver', sidebar);
    const zone = container.querySelector('.pin-zone')!;
    expect(zone).not.toBeNull();
    utils.bridge.sent.length = 0;
    expect(send('dragOver', zone)).toBe(false);
    expect(container.querySelector('.pin-zone[data-over]')).not.toBeNull();
    send('drop', zone);
    fireEvent.dragEnd(split, { dataTransfer: data });
    expect(utils.bridge.sent).toEqual([{ type: 'tab_pin', id: 2, before_guid: '' }]);
    utils.emit({ pinned: { items: cells('A') } });
    expect(container.querySelector('.pin-zone')).toBeNull();
  });
});

/*
 * The grid takes no tab group (Mac PinnedTabViewController.swift:28, :389); the
 * zone of an empty one opens for every drag (:488-492, :1003-1022).
 */
describe('a tab group dragged over the pinned grid', () => {
  const GROUP = {
    tabs: {
      items: [makeTab(1), makeTab(2, { group: 'g' }), makeTab(3, { group: 'g' })],
      groups: [{ id: 'g', title: 'Work', color: 'blue' as const, collapsed: false }],
    },
  };

  it('opens no slot, moves no cell and pins nothing', () => {
    const { region, list, grid, line, bridge, send, start, end } = setup('ABCD', GROUP);
    const header = list.querySelector('.tab-group-header')!;
    const data = start(header);
    send('dragOver', list, rowAt(0, 'upper'), data);
    expect(line()).not.toBeNull();
    send('dragLeave', list, cellAt(1), data);
    for (const type of ['dragEnter', 'dragOver'] as const) {
      expect(send(type, region, cellAt(1), data)).toBe(true);
    }
    expect(line()).toBeNull();
    expect(grid()).toBe('ABCD');
    expect(send('drop', region, cellAt(1), data)).toBe(true);
    end(header, data);
    expect(grid()).toBe('ABCD');
    expect(animate).not.toHaveBeenCalled();
    expect(bridge.sent).toEqual([]);
    expect(sidebarDrag()).toBeNull();
  });

  it('opens the zone of an empty grid, which takes nothing', () => {
    const utils = makeClient();
    const { container } = render(
      <div className="sidebar">
        <PinnedGrid client={utils.client} />
        <div className="tabs">
          <TabList client={utils.client} />
        </div>
      </div>,
    );
    utils.emit({ pinned: { items: [] }, ...GROUP });
    const sidebar = container.querySelector('.sidebar')!;
    box(sidebar, 0, 0, 240, 800);
    box(container.querySelector('.tabs')!, 0, 100, 240, 600);
    const header = container.querySelector('.tab-group-header')!;
    const data = new Transfer();
    fireEvent.mouseDown(header, { button: 0 });
    fireEvent.dragStart(header, { dataTransfer: data });
    const send = (type: 'dragOver' | 'drop', target: Element) => {
      const event = createEvent[type](target, { dataTransfer: data });
      Object.defineProperty(event, 'clientX', { value: 100 });
      Object.defineProperty(event, 'clientY', { value: 50 });
      return fireEvent(target, event);
    };
    send('dragOver', sidebar);
    const zone = container.querySelector('.pin-zone')!;
    expect(zone).not.toBeNull();
    utils.bridge.sent.length = 0;
    expect(send('dragOver', zone)).toBe(true);
    expect(container.querySelector('[data-over]')).toBeNull();
    send('drop', zone);
    fireEvent.dragEnd(header, { dataTransfer: data });
    expect(utils.bridge.sent).toEqual([]);
    expect(container.querySelector('.pin-zone')).toBeNull();
  });
});

describe('a pinned cell dragged over the tab list', () => {
  it('shows the line where a tab row would land and unpins there by one message', () => {
    const { list, cell, line, bridge, send, start } = setup();
    const data = start(cell('B'));
    expect(send('dragOver', list, rowAt(1, 'lower'), data)).toBe(false);
    expect(data.dropEffect).toBe('move');
    expect(line()).toBe('71px');
    expect(send('drop', list, rowAt(1, 'lower'), data)).toBe(false);
    expect(line()).toBeNull();
    expect(bridge.sent).toEqual([{ type: 'pin_unpin', guid: 'B', before: 3 }]);
  });

  it('goes to the end from the blank area', () => {
    const { list, cell, line, bridge, send, start } = setup();
    const data = start(cell('A'));
    send('dragOver', list, BLANK, data);
    expect(line()).toBe('107px');
    send('drop', list, BLANK, data);
    expect(bridge.sent).toEqual([{ type: 'pin_unpin', guid: 'A', before: 0 }]);
  });

  it('lands nothing over a group member', () => {
    const { bridge, list, cell, line, send, start } = setup('AB', {
      tabs: {
        items: [makeTab(1, { group: 'g' }), makeTab(2)],
        groups: [{ id: 'g', title: '', color: 'blue', collapsed: false }],
      },
    });
    const data = start(cell('A'));
    // The header is the first box, its member the second.
    expect(send('dragOver', list, rowAt(0, 'upper'), data)).toBe(false);
    expect(line()).not.toBeNull();
    // Accepted, as everywhere over the list; no line and no message.
    expect(send('dragOver', list, rowAt(1, 'upper'), data)).toBe(false);
    expect(line()).toBeNull();
    bridge.sent.length = 0;
    send('drop', list, rowAt(1, 'upper'), data);
    expect(bridge.sent).toEqual([]);
  });

  it("lands by a tab row's halves on its middle too: only a tab makes a split", () => {
    const { bridge, list, cell, line, send, start } = setup('AB');
    const data = start(cell('A'));
    // 16 px down the first row, 300 to 336.
    expect(send('dragOver', list, [60, 316], data)).toBe(false);
    expect(line()).toBe('-1px');
    expect(list.querySelector('.split-drop-placeholder')).toBeNull();
    send('drop', list, [60, 316], data);
    expect(bridge.sent).toEqual([{ type: 'pin_unpin', guid: 'A', before: 1 }]);
  });

  it('takes the New Tab row out of its stuck place while it is over the list', () => {
    const { list, cell, send, start, end } = setup();
    const over = () => list.getAttribute('data-drag-over');
    const data = start(cell('A'));
    expect(over()).toBeNull();
    send('dragOver', list, rowAt(0, 'upper'), data);
    expect(over()).toBe('true');
    send('dragLeave', list, OUTSIDE, data);
    expect(over()).toBeNull();
    send('dragOver', list, rowAt(0, 'upper'), data);
    // The end of the drag is told to the cell, not to the list.
    end(cell('A'), data);
    expect(over()).toBeNull();
  });

  it('keeps its slot empty in the grid from the drop until the next slice', () => {
    const { region, list, cell, grid, emit, send, start, end } = setup();
    const data = start(cell('A'));
    runFrames();
    send('dragOver', region, cellAt(2), data);
    expect(grid()).toBe('BCAD');
    send('dragOver', list, BLANK, data);
    expect(grid()).toBe('BCAD');
    send('drop', list, BLANK, data);
    end(cell('A'), data);
    expect(grid()).toBe('BCAD');
    expect(cell('A').style.visibility).toBe('hidden');
    // Refused: the cell is back in its place.
    emit({ pinned: { items: cells('ABCD') } });
    expect(grid()).toBe('ABCD');
    expect(cell('A').style.visibility).toBe('');
  });

  it('keeps its slot empty also when it never moved in the grid', () => {
    const { list, cell, grid, emit, send, start, end } = setup();
    const data = start(cell('B'));
    runFrames();
    send('dragOver', list, BLANK, data);
    send('drop', list, BLANK, data);
    end(cell('B'), data);
    expect(grid()).toBe('ABCD');
    expect(cell('B').style.visibility).toBe('hidden');
    emit({ pinned: { items: cells('ACD') } });
    expect(grid()).toBe('ACD');
  });

  it('puts the grid back at an end without a drop', () => {
    const { region, list, cell, grid, bridge, send, start, end } = setup();
    const data = start(cell('A'));
    runFrames();
    send('dragOver', region, cellAt(2), data);
    send('dragOver', list, BLANK, data);
    data.dropEffect = 'move';
    end(cell('A'), data);
    expect(grid()).toBe('ABCD');
    expect(cell('A').style.visibility).toBe('');
    expect(bridge.sent).toEqual([]);
  });

  it('ends over the list when the cell left the grid', () => {
    const { list, cell, line, emit, bridge, send, start } = setup();
    const data = start(cell('A'));
    send('dragOver', list, BLANK, data);
    emit({ pinned: { items: cells('BCD') } });
    expect(line()).toBeNull();
    expect(send('dragOver', list, BLANK, data)).toBe(true);
    send('drop', list, BLANK, data);
    expect(bridge.sent).toEqual([]);
  });
});

/*
 * The bookmark section takes its own rows, tab rows and pinned cells, a pinned
 * split's too; a folder dropped in the list or the grid does nothing.
 */
describe('a drag between the bookmark section and the others', () => {
  const bookmark = (guid: string, folder = false) => ({
    ...cells(guid)[0]!,
    folder,
    level: 1,
    expanded: false,
    audible: false,
    muted: false,
  });

  /** The section (header, X, Y) from 300, the divider from 408, the tab rows from 436. */
  function withBookmarks(guids = 'ABCD', folder = false) {
    const utils = setup(guids, {
      bookmarks: {
        shown: true,
        title: 'Work',
        expanded: true,
        items: [bookmark('X'), bookmark('Y', folder)],
      },
    });
    const { list } = utils;
    const section = list.querySelector('.bookmarks')!;
    [...section.querySelectorAll('.bm-header, .bm-row')].forEach((el, index) => {
      box(el, 0, 300 + index * 36, 240, 36);
    });
    box(section, 0, 300, 240, 108);
    box(list.querySelector('.bm-divider')!, 0, 408, 240, 28);
    [...list.querySelectorAll('.tab-row, .new-tab-row')].forEach((el, index) => {
      box(el, 0, 436 + index * 36, 240, 36);
    });
    const mark = (guid: string) => list.querySelector<HTMLElement>(`.bm-row[data-guid="${guid}"]`)!;
    const shown = () => list.querySelectorAll('.bm-drop-line, [data-drop-target]').length;
    return { ...utils, mark, shown };
  }
  const ON_X: Point = [100, 340];
  const ON_TAB: Point = [100, 480];

  it('takes a tab, as a bookmark and not as a tab of the list', () => {
    const { row, mark, line, shown, bridge, send, start } = withBookmarks();
    const data = start(row(2));
    send('dragOver', row(1), [100, 440], data);
    expect(line()).not.toBeNull();
    expect(send('dragOver', mark('X'), ON_X, data)).toBe(false);
    expect(line()).toBeNull();
    expect(shown()).toBe(1);
    send('drop', mark('X'), ON_X, data);
    expect(bridge.sent).toEqual([{ type: 'tab_bookmark', id: 2, parent: '', before_guid: 'X' }]);
    expect(shown()).toBe(0);
  });

  it('takes a pinned cell, which stays hidden until the next pinned slice', () => {
    const { row, cell, mark, line, shown, bridge, emit, grid, send, start, end } = withBookmarks();
    const data = start(cell('B'));
    runFrames();
    send('dragOver', row(1), [100, 440], data);
    expect(line()).not.toBeNull();
    expect(send('dragOver', mark('X'), ON_X, data)).toBe(false);
    expect(data.dropEffect).toBe('move');
    expect(line()).toBeNull();
    expect(shown()).toBe(1);
    expect(send('drop', mark('X'), ON_X, data)).toBe(false);
    end(cell('B'), data);
    expect(bridge.sent).toEqual([
      { type: 'pin_bookmark', guid: 'B', parent: '', before_guid: 'X' },
    ]);
    expect(shown()).toBe(0);
    expect(cell('B').style.visibility).toBe('hidden');
    // Refused: the cell is back.
    emit({ pinned: { items: cells('ABCD') } });
    expect(grid()).toBe('ABCD');
    expect(cell('B').style.visibility).toBe('');
  });

  it('unpins the cell to the first place on the lower half of the divider', () => {
    const { list, cell, mark, line, shown, bridge, send, start, end } = withBookmarks();
    const divider = list.querySelector('.bm-divider')!;
    const data = start(cell('B'));
    runFrames();
    send('dragOver', mark('X'), ON_X, data);
    expect(shown()).toBe(1);
    expect(send('dragOver', divider, [100, 430], data)).toBe(false);
    expect(shown()).toBe(0);
    expect(line()).not.toBeNull();
    send('drop', divider, [100, 430], data);
    end(cell('B'), data);
    expect(bridge.sent).toEqual([{ type: 'pin_unpin', guid: 'B', before: 1 }]);
    // Hidden until the next pinned slice, as after any drop on the list.
    expect(cell('B').style.visibility).toBe('hidden');
  });

  it('leaves no timer and asks for no frame but the one that hides the cell', () => {
    vi.useFakeTimers({ toFake: ['setTimeout', 'setInterval'] });
    const { cell, mark, send, start, end } = withBookmarks();
    const data = start(cell('B'));
    send('dragOver', mark('X'), ON_X, data);
    send('drop', mark('X'), ON_X, data);
    end(cell('B'), data);
    expect(frames).toHaveLength(1);
    expect(vi.getTimerCount()).toBe(0);
  });

  /** The first cell becomes the pinned split of A and Z. */
  const split = (utils: ReturnType<typeof withBookmarks>) => {
    const [first, ...others] = cells('ABCD');
    utils.emit({ pinned: { items: [{ ...first!, panes: cells('Z') }, ...others] } });
  };

  it("takes a pinned split's cell, which stays hidden until the next pinned slice", () => {
    const utils = withBookmarks();
    split(utils);
    const { row, cell, mark, line, shown, bridge, send, start, end } = utils;
    const data = start(cell('A'));
    runFrames();
    send('dragOver', row(1), [100, 440], data);
    expect(line()).not.toBeNull();
    expect(send('dragOver', mark('X'), ON_X, data)).toBe(false);
    expect(line()).toBeNull();
    expect(shown()).toBe(1);
    send('drop', mark('X'), ON_X, data);
    end(cell('A'), data);
    expect(bridge.sent).toEqual([
      { type: 'pin_bookmark', guid: 'A', parent: '', before_guid: 'X' },
    ]);
    expect(cell('A').style.visibility).toBe('hidden');
    // Refused: the cell is back.
    split(utils);
    expect(cell('A').style.visibility).toBe('');
  });

  it.each([
    [415, 1],
    [430, 0],
  ])("takes a pinned split's cell on the divider (y %i)", (y, count) => {
    const utils = withBookmarks();
    split(utils);
    const { list, row, cell, line, shown, bridge, send, start } = utils;
    const divider = list.querySelector('.bm-divider')!;
    const data = start(cell('A'));
    send('dragOver', row(1), [100, 440], data);
    expect(line()).not.toBeNull();
    expect(send('dragOver', divider, [100, y], data)).toBe(false);
    // The upper half is the section's, the lower half the list's first place.
    expect(line() !== null).toBe(count === 0);
    expect(shown()).toBe(count);
    send('drop', divider, [100, y], data);
    expect(bridge.sent).toEqual(
      count
        ? [{ type: 'pin_bookmark', guid: 'A', parent: '', before_guid: '' }]
        : [{ type: 'pin_unpin', guid: 'A', before: 1 }],
    );
  });

  it('takes a bookmark over the tab rows, with the New Tab row out of its stuck place', () => {
    const { list, row, mark, line, shown, bridge, send, start, end } = withBookmarks();
    const over = () => list.getAttribute('data-drag-over');
    const data = start(mark('Y'));
    bridge.sent.length = 0;
    expect(send('dragOver', mark('X'), ON_X, data)).toBe(false);
    expect(shown()).toBe(1);
    expect(over()).toBe('true');
    for (const type of ['dragEnter', 'dragOver'] as const) {
      expect(send(type, row(2), ON_TAB, data)).toBe(false);
    }
    expect(shown()).toBe(0);
    expect(line()).not.toBeNull();
    expect(over()).toBe('true');
    send('dragLeave', list, OUTSIDE, data);
    expect(over()).toBeNull();
    expect(line()).toBeNull();
    send('dragOver', row(2), ON_TAB, data);
    send('drop', row(2), ON_TAB, data);
    end(mark('Y'), data);
    expect(over()).toBeNull();
    expect(bridge.sent).toEqual([{ type: 'bm_to_tabs', guid: 'Y', before: 2 }]);
  });

  it('refuses a folder over the pinned grid, whose cells stay', () => {
    const { region, mark, grid, bridge, send, start, end } = withBookmarks('ABCD', true);
    const data = start(mark('Y'));
    bridge.sent.length = 0;
    for (const type of ['dragEnter', 'dragOver'] as const) {
      expect(send(type, region, cellAt(1), data)).toBe(true);
    }
    expect(send('drop', region, cellAt(1), data)).toBe(true);
    end(mark('Y'), data);
    expect(grid()).toBe('ABCD');
    expect(animate).not.toHaveBeenCalled();
    expect(bridge.sent).toEqual([]);
  });

  it('leaves no slot when a bookmark goes back into the section and is dropped there', () => {
    const { region, mark, line, shown, bridge, send, start, end } = withBookmarks();
    const slots = () => region.querySelectorAll('.pin-slot').length;
    const data = start(mark('Y'));
    bridge.sent.length = 0;
    expect(send('dragOver', region, cellAt(1), data)).toBe(false);
    expect(slots()).toBe(1);
    // On Wayland the section's dragenter may come without the grid's dragleave.
    send('dragOver', mark('X'), ON_X, data);
    expect(shown()).toBe(1);
    send('drop', mark('X'), ON_X, data);
    end(mark('Y'), data);
    expect(slots()).toBe(0);
    expect(line()).toBeNull();
    expect(bridge.sent).toEqual([{ type: 'bm_move', guid: 'Y', parent: '', before_guid: 'X' }]);
  });

  it('leaves no line of the section as a bookmark is dropped in the grid', () => {
    vi.useFakeTimers({ toFake: ['setTimeout', 'setInterval'] });
    const { region, mark, shown, bridge, send, start, end } = withBookmarks();
    const data = start(mark('Y'));
    bridge.sent.length = 0;
    send('dragOver', mark('X'), ON_X, data);
    send('dragOver', region, cellAt(1), data);
    send('drop', region, cellAt(1), data);
    end(mark('Y'), data);
    expect(shown()).toBe(0);
    expect(bridge.sent).toEqual([{ type: 'bm_pin', guid: 'Y', before_guid: 'B' }]);
    expect(frames).toHaveLength(0);
    expect(vi.getTimerCount()).toBe(0);
  });

  it('leaves the slots and the lines of the others as a bookmark is dropped', () => {
    const { mark, line, grid, bridge, send, start, end } = withBookmarks();
    const data = start(mark('Y'));
    bridge.sent.length = 0;
    send('dragOver', mark('X'), ON_X, data);
    send('drop', mark('X'), ON_X, data);
    end(mark('Y'), data);
    expect(bridge.sent).toEqual([{ type: 'bm_move', guid: 'Y', parent: '', before_guid: 'X' }]);
    expect(line()).toBeNull();
    expect(grid()).toBe('ABCD');
  });
});

describe('a whole drag between the two', () => {
  it('leaves no timer and asks for one animation frame, for the cell that hides', () => {
    vi.useFakeTimers({ toFake: ['setTimeout', 'setInterval'] });
    const { region, list, cell, row, send, start, end } = setup();
    const tab = start(row(2));
    send('dragOver', region, cellAt(1), tab);
    send('dragLeave', region, OUTSIDE, tab);
    send('dragOver', region, cellAt(1), tab);
    send('drop', region, cellAt(1), tab);
    end(row(2), tab);
    expect(frames).toHaveLength(0);
    const pin = start(cell('A'));
    send('dragOver', list, BLANK, pin);
    send('drop', list, BLANK, pin);
    end(cell('A'), pin);
    expect(frames).toHaveLength(1);
    expect(vi.getTimerCount()).toBe(0);
  });
});
