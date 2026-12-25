// Copyright 2026 Phinomenon Inc.
// Licensed under the Apache License, Version 2.0; see the LICENSE file.

/*
 * Dragging a tab row in the list (HTML5 drag and drop). jsdom has no
 * DataTransfer and no DragEvent: the events carry a plain object, the
 * pointer's y is set on the event and every box is stubbed. Where a drop
 * lands is tab-drag.test.ts; this is the list's handling of the events.
 */

import {
  act,
  cleanup,
  createEvent,
  fireEvent,
  render,
  screen,
  within,
} from '@testing-library/react';
import { afterEach, beforeEach, describe, expect, it, vi } from 'vitest';
import type { ShellState, Tab } from '../bridge';
import { endSidebarDrag, sidebarDrag } from './sidebar-drag';
import { GROUP_DRAG_TYPE, TAB_DRAG_TYPE } from './tab-drag';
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
  vi.spyOn(element, 'getBoundingClientRect').mockReturnValue({
    x: 0,
    y: top,
    top,
    bottom: top + height,
    left: 0,
    right: 240,
    width: 240,
    height,
    toJSON: () => ({}),
  });
}

const FOUR = [makeTab(1, { active: true }), makeTab(2), makeTab(3), makeTab(4)];

/**
 * The list of `tabs` (and the rest of the slice, and of the state), each
 * row's box at a pitch of 36 from the top in the order the rows are drawn
 * (the New Tab row after them unless `state` puts it at the top), the list
 * and its scroll box 0 to 400.
 */
function setup(
  tabs: readonly Tab[] = FOUR,
  slice: Partial<NonNullable<ShellState['tabs']>> = {},
  state: Partial<ShellState> = {},
) {
  const utils = makeClient();
  const { container } = render(<TabList client={utils.client} />);
  utils.emit({ tabs: { items: tabs, ...slice }, ...state });
  const list = container.querySelector('.tab-list')!;
  const layout = () => {
    box(container, 0, 400);
    box(list, 0, 400);
    let top = 0;
    for (const row of list.querySelectorAll(
      '.tab-rows .tab-row, .tab-rows .split-row, .tab-group-header, .new-tab-row',
    )) {
      box(row, top);
      top += 36;
    }
  };
  layout();
  const row = (id: number) => screen.getByRole('tab', { name: `Tab ${String(id)}` });
  const line = () => list.querySelector<HTMLElement>('.tab-drop-line');
  return { ...utils, list, row, line, layout };
}

function drag(
  type: 'dragEnter' | 'dragOver' | 'drop' | 'dragLeave',
  target: Element,
  y: number,
  data: Transfer,
  x = 100,
) {
  const event = createEvent[type](target, { dataTransfer: data });
  Object.defineProperty(event, 'clientY', { value: y });
  Object.defineProperty(event, 'clientX', { value: x });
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

describe('dragging a tab row', () => {
  it('lets every tab row and split row be dragged, never a part of one', () => {
    const tabs = [
      makeTab(1, { favicon: 3 }),
      makeTab(2, { group: 'g', favicon: 4 }),
      makeTab(3, { split: 's', favicon: 5 }),
      makeTab(4, { split: 's', favicon: 6, audible: true }),
      // A split the page cannot draw as one row: its pane is a row of its own.
      makeTab(5, { split: 'lone' }),
    ];
    setup(tabs, {
      groups: [{ id: 'g', title: '', color: 'blue', collapsed: false }],
      splits: [
        { id: 's', layout: 'vertical', tabs: [3, 4] },
        { id: 'lone', layout: 'vertical', tabs: [5, 6] },
      ],
    });
    const rows = screen.getAllByRole('tab');
    // The tab row, the group's row, the split row, the lone pane's row.
    expect(rows.map((r) => r.getAttribute('draggable') === 'true')).toEqual([
      true,
      true,
      true,
      false,
    ]);
    for (const row of rows.slice(0, 3)) {
      const images = Array.from(row.querySelectorAll('img'));
      expect(images.length).toBeGreaterThan(0);
      expect(images.map((image) => image.getAttribute('draggable'))).toEqual(
        images.map(() => 'false'),
      );
      expect(row.querySelectorAll('[draggable="true"]')).toHaveLength(0);
    }
  });

  it('lets a split row be dragged in a tab group, out of it and in it again', () => {
    const splits = [{ id: 's', layout: 'vertical' as const, tabs: [1, 2] }];
    const groups = [{ id: 'g', title: '', color: 'blue' as const, collapsed: false }];
    const panes = (group?: string) =>
      [1, 2].map((id) => makeTab(id, group === undefined ? { split: 's' } : { split: 's', group }));
    const { list, emit } = setup([...panes('g'), makeTab(3)], { splits, groups });
    const draggable = () => list.querySelector('.split-row')!.getAttribute('draggable') === 'true';
    expect(list.querySelector('.tab-group .split-row')).not.toBeNull();
    expect(draggable()).toBe(true);
    emit({ tabs: { items: [...panes(), makeTab(3)], splits } });
    expect(draggable()).toBe(true);
    emit({ tabs: { items: [...panes('g'), makeTab(3)], splits, groups } });
    expect(draggable()).toBe(true);
  });

  it('carries only its own empty marker and allows a move', () => {
    const { row } = setup();
    const { data, started } = start(row(2));
    expect(started).toBe(true);
    expect(data.types).toEqual([TAB_DRAG_TYPE]);
    expect(data.values.get(TAB_DRAG_TYPE)).toBe('');
    expect(data.effectAllowed).toBe('move');
  });

  it('is cancelled when the press was on the close or the mute button', () => {
    const { row, line, list } = setup([makeTab(1), makeTab(2, { audible: true }), makeTab(3)]);
    for (const name of ['Close tab', 'Mute tab']) {
      const button = row(2).querySelector(`[aria-label="${name}"]`)!;
      const { data, started } = start(row(2), button);
      expect(started).toBe(false);
      expect(data.types).toEqual([]);
      expect(
        drag('dragOver', list, 100, Object.assign(new Transfer(), { types: [TAB_DRAG_TYPE] })),
      ).toBe(true);
      expect(line()).toBeNull();
    }
  });

  it('starts from a press on the favicon or the title', () => {
    const { row } = setup([makeTab(1), makeTab(2, { favicon: 1 }), makeTab(3)]);
    for (const part of ['img', '.tab-title-text']) {
      const { started, data } = start(row(2), row(2).querySelector(part)!);
      expect(started).toBe(true);
      expect(data.types).toEqual([TAB_DRAG_TYPE]);
    }
  });

  it('accepts a slot with a move and shows the line between the rows', () => {
    const { row, line } = setup();
    const { data } = start(row(2));
    // The lower half of the third row: before the fourth.
    expect(drag('dragOver', row(3), 100, data)).toBe(false);
    expect(data.dropEffect).toBe('move');
    // The edge between rows 3 and 4 (y 108), less half the line's height.
    expect(line()?.style.top).toBe('107px');
  });

  // The browser answers each update with the previous one's result, and the
  // compositor drops by the answer it holds: a refusal here would still be the
  // answer when the pointer has gone on to a slot.
  it("accepts the drag over the dragged tab's own slot, with no line", () => {
    const { row, line } = setup();
    const { data } = start(row(2));
    expect(drag('dragOver', row(3), 100, data)).toBe(false);
    data.dropEffect = 'none';
    expect(drag('dragOver', row(3), 74, data)).toBe(false);
    expect(data.dropEffect).toBe('move');
    expect(line()).toBeNull();
  });

  it('never takes a drag without the marker', () => {
    const { row, line, list } = setup();
    const files = Object.assign(new Transfer(), { types: ['Files'] });
    expect(drag('dragOver', row(3), 100, files)).toBe(true);
    // Not even while one of its own rows is dragged.
    start(row(2));
    expect(drag('dragOver', list, 100, files)).toBe(true);
    expect(line()).toBeNull();
  });

  it('takes the blank area below the list as the end', () => {
    const { row, line, list, bridge } = setup();
    const { data } = start(row(1));
    expect(drag('dragOver', list, 300, data)).toBe(false);
    // Below the fourth row (the New Tab row is the fifth box, 144 to 180).
    expect(line()?.style.top).toBe('143px');
    expect(drag('drop', list, 300, data)).toBe(false);
    expect(bridge.sent).toContainEqual({ type: 'tab_move', id: 1, before: 0 });
  });

  it('accepts the last tab over the blank area below it, with no line and no move', () => {
    const { row, line, list, bridge } = setup();
    const { data } = start(row(4));
    expect(drag('dragOver', list, 300, data)).toBe(false);
    expect(line()).toBeNull();
    bridge.sent.length = 0;
    drag('drop', list, 300, data);
    expect(bridge.sent).toEqual([]);
  });

  it('keeps the line while the pointer moves between rows and drops it outside the list', () => {
    const { row, line, list } = setup();
    const { data } = start(row(4));
    drag('dragOver', row(1), 4, data);
    expect(line()).not.toBeNull();
    // dragleave fires between a list's children: still inside.
    drag('dragLeave', row(1), 30, data);
    expect(line()).not.toBeNull();
    // Out of the list's scroll box; a drag that leaves the page leaves at 0, 0.
    drag('dragLeave', list, 450, data);
    expect(line()).toBeNull();
  });

  it('sends one move for the slot the last dragover showed', () => {
    const { row, bridge } = setup();
    const { data } = start(row(2));
    drag('dragOver', row(1), 10, data);
    drag('dragOver', row(3), 100, data);
    bridge.sent.length = 0;
    expect(drag('drop', row(3), 100, data)).toBe(false);
    expect(bridge.sent).toEqual([{ type: 'tab_move', id: 2, before: 4 }]);
  });

  // The update that brings the pointer onto another element is a dragenter
  // alone; refused, a release soon after it is no drop.
  it('a release right after the pointer enters another row still drops', () => {
    const { row, line, bridge } = setup();
    const { data } = start(row(2));
    expect(drag('dragEnter', row(3), 100, data)).toBe(false);
    expect(data.dropEffect).toBe('move');
    expect(line()?.style.top).toBe('107px');
    bridge.sent.length = 0;
    drag('drop', row(3), 100, data);
    expect(bridge.sent).toEqual([{ type: 'tab_move', id: 2, before: 4 }]);
  });

  it('accepts the entry to a row where nothing can land, and takes the line away', () => {
    const { row, line, bridge } = setup();
    const { data } = start(row(2));
    drag('dragEnter', row(3), 100, data);
    expect(line()).not.toBeNull();
    data.dropEffect = 'none';
    expect(drag('dragEnter', row(2), 40, data)).toBe(false);
    expect(data.dropEffect).toBe('move');
    expect(line()).toBeNull();
    bridge.sent.length = 0;
    drag('drop', row(2), 40, data);
    expect(bridge.sent).toEqual([]);
  });

  it("refuses the entry of a drag that is not the list's own", () => {
    const { row, line } = setup();
    // No own drag in progress, then one without the marker.
    const marked = Object.assign(new Transfer(), { types: [TAB_DRAG_TYPE] });
    expect(drag('dragEnter', row(3), 100, marked)).toBe(true);
    start(row(2));
    const files = Object.assign(new Transfer(), { types: ['Files'] });
    expect(drag('dragEnter', row(3), 100, files)).toBe(true);
    expect(line()).toBeNull();
  });

  it('drops the line on the drop and on the end of the drag', () => {
    const { row, line } = setup();
    let { data } = start(row(2));
    drag('dragOver', row(3), 100, data);
    drag('drop', row(3), 100, data);
    expect(line()).toBeNull();
    ({ data } = start(row(2)));
    drag('dragOver', row(3), 100, data);
    fireEvent.dragEnd(row(2), { dataTransfer: data });
    expect(line()).toBeNull();
  });

  it('sends nothing for a drop where nothing can land', () => {
    const { row, bridge } = setup();
    const { data } = start(row(2));
    drag('dragOver', row(3), 100, data);
    drag('dragOver', row(2), 40, data);
    bridge.sent.length = 0;
    drag('drop', row(2), 40, data);
    expect(bridge.sent).toEqual([]);
  });

  it('sends nothing when a web page took the drop', () => {
    const { row, bridge } = setup();
    const { data } = start(row(2));
    drag('dragOver', row(3), 100, data);
    bridge.sent.length = 0;
    // The drag went on over the web content, whose page accepted it.
    data.dropEffect = 'move';
    fireEvent.dragEnd(row(2), { dataTransfer: data });
    expect(bridge.sent).toEqual([]);
  });

  it('leaves the order of its rows to the client', () => {
    const { row, emit } = setup();
    const { data } = start(row(1));
    drag('dragOver', row(3), 100, data);
    drag('drop', row(3), 100, data);
    const labels = () => screen.getAllByRole('tab').map((r) => r.getAttribute('aria-label'));
    expect(labels()).toEqual(['Tab 1', 'Tab 2', 'Tab 3', 'Tab 4']);
    emit({ tabs: { items: [FOUR[1]!, FOUR[2]!, FOUR[0]!, FOUR[3]!] } });
    expect(labels()).toEqual(['Tab 2', 'Tab 3', 'Tab 1', 'Tab 4']);
  });

  it('ends a drag whose tab left the list', () => {
    const { row, line, list, emit, bridge, layout } = setup();
    const { data } = start(row(2));
    drag('dragOver', row(3), 100, data);
    expect(line()).not.toBeNull();
    emit({ tabs: { items: [FOUR[0]!, FOUR[2]!, FOUR[3]!] } });
    layout();
    expect(line()).toBeNull();
    bridge.sent.length = 0;
    expect(drag('dragOver', list, 100, data)).toBe(true);
    drag('drop', list, 100, data);
    expect(bridge.sent).toEqual([]);
  });

  it('runs no timer and asks for no animation frame', () => {
    vi.useFakeTimers();
    const frame = vi.spyOn(window, 'requestAnimationFrame');
    const { row, list } = setup();
    const { data } = start(row(1));
    drag('dragOver', row(2), 50, data);
    drag('dragOver', row(3), 100, data);
    drag('dragLeave', row(2), 50, data);
    drag('drop', list, 100, data);
    fireEvent.dragEnd(row(1), { dataTransfer: data });
    expect(vi.getTimerCount()).toBe(0);
    expect(frame).not.toHaveBeenCalled();
  });
});

describe("a pinned cell's marker over the tab list", () => {
  it('is not accepted while no pinned cell is dragged', () => {
    const { row, line, bridge } = setup();
    // Its type alone refuses it, also when a row's drag has not ended.
    start(row(1));
    bridge.sent.length = 0;
    const pin = Object.assign(new Transfer(), { types: ['application/x-phi-pin'] });
    expect(drag('dragOver', row(3), 100, pin)).toBe(true);
    expect(drag('drop', row(3), 100, pin)).toBe(true);
    expect(line()).toBeNull();
    expect(bridge.sent).toEqual([]);
  });
});

/*
 * The edges of the list: beside a group, a split row and the New Tab row
 * (Mac SidebarGroupDropResolver.swift:263-281, SidebarTabListViewController
 * .swift:3496-3544, :55-70 with :1874-1880), and the New Tab row taken out of
 * its stuck place while a tab is dragged over the list (:6163-6176 calling
 * :5155-5166).
 */
describe('dropping a tab at the edges of the list', () => {
  const GROUPED = [makeTab(1), makeTab(2, { group: 'g' }), makeTab(3, { group: 'g' }), makeTab(4)];

  it.each([false, true])(
    'goes before a group from the upper half of its header (collapsed: %s)',
    (collapsed) => {
      const { list, row, line, bridge } = setup(GROUPED, {
        groups: [{ id: 'g', title: '', color: 'blue', collapsed }],
      });
      const header = list.querySelector('.tab-group-header')!;
      // The header is the second box, 36 to 72.
      const { data } = start(row(4));
      expect(drag('dragOver', header, 40, data)).toBe(false);
      expect(line()?.style.top).toBe('35px');
      bridge.sent.length = 0;
      drag('drop', header, 40, data);
      // Before the group's first tab: the client keeps the tab out of the group.
      expect(bridge.sent).toEqual([{ type: 'tab_move', id: 4, before: 2 }]);
    },
  );

  /*
   * Into the group (Mac SidebarGroupDropResolver.swift:262-281,
   * TabGroupCellView.swift:1794-1826). The boxes: 1 at 0, the header at 36, 2 at
   * 72, 3 at 108, 4 at 144, the New Tab row at 180.
   */
  it.each([
    ["its header's lower half", 60, '71px', 2],
    ['the first member, upper half', 80, '71px', 2],
    ['the first member, lower half', 100, '107px', 3],
    ['the last member, lower half', 140, '143px', 0],
  ])('joins an open group over %s, with the line of a member', (_what, y, top, before) => {
    for (const id of [1, 4]) {
      const { list, row, line, bridge } = setup(GROUPED, {
        groups: [{ id: 'g', title: '', color: 'blue', collapsed: false }],
      });
      const { data } = start(row(id));
      expect(drag('dragOver', list, y, data)).toBe(false);
      expect(line()?.style.top).toBe(top);
      expect(line()?.getAttribute('data-in-group')).toBe('true');
      bridge.sent.length = 0;
      drag('drop', list, y, data);
      fireEvent.dragEnd(row(id), { dataTransfer: data });
      expect(bridge.sent).toEqual([{ type: 'tab_move', id, before, group: 'g' }]);
      expect(line()).toBeNull();
      cleanup();
    }
  });

  it('joins a collapsed group first, over the lower half of its header', () => {
    const { list, row, line, bridge } = setup(GROUPED, {
      groups: [{ id: 'g', title: '', color: 'blue', collapsed: true }],
    });
    const { data } = start(row(4));
    drag('dragOver', list, 60, data);
    expect(line()?.style.top).toBe('71px');
    expect(line()?.getAttribute('data-in-group')).toBe('true');
    bridge.sent.length = 0;
    drag('drop', list, 60, data);
    expect(bridge.sent).toEqual([{ type: 'tab_move', id: 4, before: 2, group: 'g' }]);
  });

  it('tells the end of a group from the place after it, both at one height', () => {
    const { list, row, line, bridge } = setup(GROUPED, {
      groups: [{ id: 'g', title: '', color: 'blue', collapsed: false }],
    });
    const { data } = start(row(1));
    drag('dragOver', list, 140, data);
    expect(line()?.getAttribute('data-in-group')).toBe('true');
    drag('dragOver', list, 150, data);
    expect(line()?.style.top).toBe('143px');
    expect(line()?.hasAttribute('data-in-group')).toBe(false);
    bridge.sent.length = 0;
    drag('drop', list, 150, data);
    expect(bridge.sent).toEqual([{ type: 'tab_move', id: 1, before: 4 }]);
  });

  it('names a split row in a group by its first pane, never a place between its panes', () => {
    const tabs = [
      makeTab(1),
      makeTab(2, { group: 'g', split: 's' }),
      makeTab(3, { group: 'g', split: 's' }),
      makeTab(4, { group: 'g' }),
    ];
    // 1 at 0, the header at 36, the split row at 72, 4 at 108.
    for (const [y, before] of [
      [80, 2],
      [100, 4],
    ] as const) {
      const { list, row, bridge } = setup(tabs, {
        groups: [{ id: 'g', title: '', color: 'blue', collapsed: false }],
        splits: [{ id: 's', layout: 'vertical', tabs: [2, 3] }],
      });
      const { data } = start(row(1));
      drag('dragOver', list, y, data);
      bridge.sent.length = 0;
      drag('drop', list, y, data);
      expect(bridge.sent).toEqual([{ type: 'tab_move', id: 1, before, group: 'g' }]);
      cleanup();
    }
  });

  /*
   * A member's own row dragged (Mac SidebarGroupDropResolver.swift:170-201: a
   * slot is its own only when the group is the same too, so no slot outside the
   * group is). The boxes: 1 at 0, the header at 36, 2 at 72, 3 at 108, 4 at 144,
   * the New Tab row at 180.
   */
  describe("a group member's row", () => {
    const GROUPS = {
      groups: [{ id: 'g', title: '', color: 'blue' as const, collapsed: false }],
    };

    it.each([
      ['the first, above the row over the group', 2, 10, '-1px', 1],
      ['the first, right before its own group', 2, 40, '35px', 2],
      ['the first, right after its own group', 2, 150, '143px', 4],
      ['the first, at the end', 2, 190, '179px', 0],
      ['the last, under the row over the group', 3, 30, '35px', 2],
      ['the last, right before its own group', 3, 40, '35px', 2],
      ['the last, right after its own group', 3, 150, '143px', 4],
      ['the last, below the last row', 3, 175, '179px', 0],
    ])('lands at every slot outside a group: %s', (_what, id, y, top, before) => {
      const { list, row, line, bridge } = setup(GROUPED, GROUPS);
      const { data, started } = start(row(id));
      expect(started).toBe(true);
      expect(data.types).toEqual([TAB_DRAG_TYPE]);
      expect(drag('dragOver', list, y, data)).toBe(false);
      expect(line()?.style.top).toBe(top);
      bridge.sent.length = 0;
      drag('drop', list, y, data);
      fireEvent.dragEnd(row(id), { dataTransfer: data });
      expect(bridge.sent).toEqual([{ type: 'tab_move', id, before }]);
      expect(line()).toBeNull();
    });

    it.each([
      ['the first, after the last member', 2, 140, '143px', 0],
      ["the last, its header's lower half", 3, 60, '71px', 2],
      ['the last, the upper half of the first member', 3, 80, '71px', 2],
    ])('moves inside its group: %s', (_what, id, y, top, before) => {
      const { list, row, line, bridge } = setup(GROUPED, GROUPS);
      const { data } = start(row(id));
      drag('dragOver', list, y, data);
      expect(line()?.style.top).toBe(top);
      expect(line()?.getAttribute('data-in-group')).toBe('true');
      bridge.sent.length = 0;
      drag('drop', list, y, data);
      expect(bridge.sent).toEqual([{ type: 'tab_move', id, before, group: 'g' }]);
    });

    it.each([
      ["the first, its header's lower half", 2, 60],
      ['the first, its own upper half', 2, 80],
      ['the first, its own lower half', 2, 100],
      ['the first, the upper half of the next member', 2, 115],
      ['the last, the lower half of the member above', 3, 100],
      ['the last, its own upper half', 3, 115],
      ['the last, its own lower half', 3, 140],
    ])('shows no line and does nothing at its own place: %s', (_what, id, y) => {
      const { list, row, line, bridge } = setup(GROUPED, GROUPS);
      const { data } = start(row(id));
      drag('dragOver', list, 10, data);
      expect(line()).not.toBeNull();
      expect(drag('dragOver', list, y, data)).toBe(false);
      expect(line()).toBeNull();
      bridge.sent.length = 0;
      drag('drop', list, y, data);
      expect(bridge.sent).toEqual([]);
    });

    it('leaves a list of its group alone by the header and the New Tab row', () => {
      const { list, row, line, bridge } = setup([makeTab(2, { group: 'g' })], GROUPS);
      // The header at 0, the row at 36, the New Tab row at 72.
      for (const [y, before] of [
        [10, 2],
        [80, 0],
      ] as const) {
        const { data } = start(row(2));
        drag('dragOver', list, y, data);
        expect(line()).not.toBeNull();
        bridge.sent.length = 0;
        drag('drop', list, y, data);
        expect(bridge.sent).toEqual([{ type: 'tab_move', id: 2, before }]);
      }
    });
  });

  const SPLIT = { splits: [{ id: 's', layout: 'vertical' as const, tabs: [2, 3] }] };

  it('goes before a split row from its upper half, after it from its lower half', () => {
    const tabs = [makeTab(1), makeTab(2, { split: 's' }), makeTab(3, { split: 's' }), makeTab(4)];
    const { list, row, line, bridge } = setup(tabs, SPLIT);
    const split = list.querySelector('.split-row')!;
    // The split row is the second box, 36 to 72; the tab after it is 4.
    let { data } = start(row(1));
    expect(drag('dragOver', split, 66, data)).toBe(false);
    expect(line()?.style.top).toBe('71px');
    bridge.sent.length = 0;
    drag('drop', split, 66, data);
    expect(bridge.sent).toEqual([{ type: 'tab_move', id: 1, before: 4 }]);
    ({ data } = start(row(4)));
    expect(drag('dragOver', split, 40, data)).toBe(false);
    expect(line()?.style.top).toBe('35px');
    bridge.sent.length = 0;
    drag('drop', split, 40, data);
    expect(bridge.sent).toEqual([{ type: 'tab_move', id: 4, before: 2 }]);
  });

  /*
   * A split row dragged: one unit named by its first pane, wherever it was
   * pressed (Mac SidebarTabListViewController.swift:1748-1756). The boxes: 1 at
   * 0, the split 2 | 3 at 36, 4 at 72, the header at 108, 5 at 144, 6 at 180,
   * the New Tab row at 216.
   */
  describe('a split row', () => {
    const AROUND = {
      splits: SPLIT.splits,
      groups: [{ id: 'g', title: '', color: 'blue' as const, collapsed: false }],
    };
    const TABS = [
      makeTab(1),
      makeTab(2, { split: 's' }),
      makeTab(3, { split: 's' }),
      makeTab(4),
      makeTab(5, { group: 'g' }),
      makeTab(6),
    ];
    const splitOf = (list: Element) => list.querySelector('.split-row')!;
    const segment = (list: Element, id: number) =>
      list.querySelector(`.split-segment[data-tab-id="${String(id)}"]`)!;

    it.each([2, 3])('selects the pressed pane %i and drags the whole split', (id) => {
      const { list, bridge } = setup(TABS, AROUND);
      const { data, started } = start(splitOf(list), segment(list, id));
      expect(started).toBe(true);
      expect(bridge.sent).toEqual([{ type: 'tab_select', id }]);
      expect([...data.values]).toEqual([[TAB_DRAG_TYPE, '']]);
      expect(data.effectAllowed).toBe('move');
      expect(sidebarDrag()).toMatchObject({ kind: 'tab', id: 2, split: true });
    });

    it.each([
      ['above the first row', 10, '-1px', 1],
      ["after the next row, from that row's lower half", 100, '107px', 5],
      ["before a group, from its header's upper half", 115, '107px', 5],
      ['before the last row', 185, '179px', 6],
      ['after the last row, from its lower half', 210, '215px', 0],
      ['at the New Tab row', 225, '215px', 0],
      ['below the list', 350, '215px', 0],
    ])('lands at every slot but its own two: %s', (_what, y, top, before) => {
      const { list, line, bridge } = setup(TABS, AROUND);
      const { data } = start(splitOf(list), segment(list, 3));
      expect(drag('dragOver', list, y, data)).toBe(false);
      expect(line()?.style.top).toBe(top);
      bridge.sent.length = 0;
      drag('drop', list, y, data);
      fireEvent.dragEnd(splitOf(list), { dataTransfer: data });
      expect(bridge.sent).toEqual([{ type: 'tab_move', id: 2, before }]);
      expect(line()).toBeNull();
    });

    it.each([
      ['the lower half of the row before it', 30],
      ['its own upper half', 40],
      ['its own lower half', 66],
      ['the upper half of the row after it', 76],
    ])('shows no line and does nothing over %s', (_what, y) => {
      const { list, line, bridge } = setup(TABS, AROUND);
      const { data } = start(splitOf(list), segment(list, 2));
      drag('dragOver', list, 10, data);
      expect(line()).not.toBeNull();
      expect(drag('dragOver', list, y, data)).toBe(false);
      expect(line()).toBeNull();
      bridge.sent.length = 0;
      drag('drop', list, y, data);
      expect(bridge.sent).toEqual([]);
    });

    // Mac SidebarTabListViewController.swift:5976-6043: every pane joins.
    it.each([
      ["its header's lower half", 135, '143px', 5],
      ["its row's upper half", 150, '143px', 5],
      ["its row's lower half", 175, '179px', 0],
    ])('joins a group over %s', (_what, y, top, before) => {
      const { list, line, bridge } = setup(TABS, AROUND);
      const { data } = start(splitOf(list), segment(list, 3));
      drag('dragOver', list, y, data);
      expect(line()?.style.top).toBe(top);
      expect(line()?.getAttribute('data-in-group')).toBe('true');
      bridge.sent.length = 0;
      drag('drop', list, y, data);
      expect(bridge.sent).toEqual([{ type: 'tab_move', id: 2, before, group: 'g' }]);
    });

    it('goes first from the New Tab row at the top', () => {
      const { list, line, bridge } = setup(TABS, AROUND, { new_tabs_at_top: true });
      const { data } = start(splitOf(list), segment(list, 2));
      drag('dragOver', list, 10, data);
      expect(line()?.style.top).toBe('35px');
      bridge.sent.length = 0;
      drag('drop', list, 10, data);
      expect(bridge.sent).toEqual([{ type: 'tab_move', id: 2, before: 1 }]);
    });

    it('goes beside another split row by its halves, and is one unit with three panes', () => {
      const tabs = [
        ...[1, 2, 3].map((id) => makeTab(id, { split: 'a' })),
        makeTab(4),
        ...[5, 6].map((id) => makeTab(id, { split: 'b' })),
      ];
      const splits = [
        { id: 'a', layout: 'vertical' as const, tabs: [1, 2, 3] },
        { id: 'b', layout: 'vertical' as const, tabs: [5, 6] },
      ];
      // The wide split at 0, 4 at 36, the pair at 72.
      for (const [y, top, before] of [
        [20, undefined, null],
        [40, undefined, null],
        [80, '71px', 5],
        [102, '107px', 0],
      ] as const) {
        const { list, line, bridge } = setup(tabs, { splits });
        const { data } = start(splitOf(list), segment(list, 3));
        drag('dragOver', list, y, data);
        expect(line()?.style.top).toBe(top);
        bridge.sent.length = 0;
        drag('drop', list, y, data);
        expect(bridge.sent).toEqual(before === null ? [] : [{ type: 'tab_move', id: 1, before }]);
        cleanup();
      }
    });

    it('starts no drag from the close or the mute button of a segment', () => {
      const audible = TABS.map((tab) => (tab.id === 3 ? { ...tab, audible: true } : tab));
      const { list, line, bridge } = setup(audible, AROUND);
      for (const button of ['.split-close', '.tab-mute']) {
        const { data, started } = start(splitOf(list), segment(list, 3).querySelector(button)!);
        expect(started).toBe(false);
        expect(data.types).toEqual([]);
        expect(sidebarDrag()).toBeNull();
        const marked = Object.assign(new Transfer(), { types: [TAB_DRAG_TYPE] });
        expect(drag('dragOver', list, 10, marked)).toBe(true);
        expect(line()).toBeNull();
      }
      expect(bridge.sent).toEqual([]);
    });

    it('ends when the split does, and goes on when one of three panes closes', () => {
      const wide = [1, 2, 3].map((id) => makeTab(id, { split: 'a' }));
      const splits = (tabs: number[]) => [{ id: 'a', layout: 'vertical' as const, tabs }];
      const { list, line, emit, layout } = setup([...wide, makeTab(4), makeTab(5)], {
        splits: splits([1, 2, 3]),
      });
      const { data } = start(splitOf(list), segment(list, 1));
      drag('dragOver', list, 60, data);
      emit({
        tabs: { items: [wide[0]!, wide[1]!, makeTab(4), makeTab(5)], splits: splits([1, 2]) },
      });
      layout();
      expect(drag('dragOver', list, 60, data)).toBe(false);
      expect(line()).not.toBeNull();
      // The row is gone, a tab row stands there: no dragend will come from it.
      emit({ tabs: { items: [makeTab(1), makeTab(4), makeTab(5)] } });
      expect(line()).toBeNull();
      expect(sidebarDrag()).toBeNull();
    });

    it('ends when its first pane closes', () => {
      const { list, line, emit, layout, bridge } = setup(TABS, AROUND);
      const { data } = start(splitOf(list), segment(list, 3));
      drag('dragOver', list, 10, data);
      expect(line()).not.toBeNull();
      emit({ tabs: { items: TABS.filter((tab) => tab.id !== 2) } });
      layout();
      expect(line()).toBeNull();
      bridge.sent.length = 0;
      expect(drag('dragOver', list, 10, data)).toBe(true);
      drag('drop', list, 10, data);
      expect(bridge.sent).toEqual([]);
    });
  });

  /*
   * A split row of a tab group dragged (Mac TabGroupCellView.swift:1162-1186: it
   * carries its first pane). The boxes: 1 at 0, the header at 36, 2 at 72, the
   * split 3 | 4 at 108, 5 at 144, 6 at 180, the New Tab row at 216.
   */
  describe("a tab group's split row", () => {
    const GROUPS = {
      groups: [{ id: 'g', title: '', color: 'blue' as const, collapsed: false }],
      splits: [{ id: 's', layout: 'vertical' as const, tabs: [3, 4] }],
    };
    const TABS = [
      makeTab(1),
      makeTab(2, { group: 'g' }),
      makeTab(3, { group: 'g', split: 's' }),
      makeTab(4, { group: 'g', split: 's' }),
      makeTab(5, { group: 'g' }),
      makeTab(6),
    ];

    it.each([
      ['above the row over the group', 10, '-1px', 1],
      ['right before its own group', 40, '35px', 2],
      ['right after its own group', 185, '179px', 6],
      ['at the New Tab row', 225, '215px', 0],
      ['below the list', 350, '215px', 0],
    ])('lands at every slot outside a group: %s', (_what, y, top, before) => {
      const { list, line, bridge } = setup(TABS, GROUPS);
      const split = list.querySelector('.split-row')!;
      const { data, started } = start(split);
      expect(started).toBe(true);
      expect(sidebarDrag()).toMatchObject({ kind: 'tab', id: 3, split: true });
      expect(drag('dragOver', list, y, data)).toBe(false);
      expect(line()?.style.top).toBe(top);
      expect(line()?.hasAttribute('data-in-group')).toBe(false);
      bridge.sent.length = 0;
      drag('drop', list, y, data);
      fireEvent.dragEnd(split, { dataTransfer: data });
      expect(bridge.sent).toEqual([{ type: 'tab_move', id: 3, before }]);
      expect(line()).toBeNull();
    });

    it.each([
      ["its header's lower half", 60, '71px', 2],
      ['the upper half of the first member', 80, '71px', 2],
      ['the lower half of the last member', 170, '179px', 0],
    ])('moves inside its group: %s', (_what, y, top, before) => {
      const { list, line, bridge } = setup(TABS, GROUPS);
      const { data } = start(list.querySelector('.split-row')!);
      drag('dragOver', list, y, data);
      expect(line()?.style.top).toBe(top);
      expect(line()?.getAttribute('data-in-group')).toBe('true');
      bridge.sent.length = 0;
      drag('drop', list, y, data);
      expect(bridge.sent).toEqual([{ type: 'tab_move', id: 3, before, group: 'g' }]);
    });

    it.each([
      ['the lower half of the member above', 100],
      ['its own upper half', 115],
      ['its own lower half', 135],
      ['the upper half of the member below', 150],
    ])('shows no line and does nothing over %s', (_what, y) => {
      const { list, line, bridge } = setup(TABS, GROUPS);
      const { data } = start(list.querySelector('.split-row')!);
      drag('dragOver', list, 10, data);
      expect(line()).not.toBeNull();
      expect(drag('dragOver', list, y, data)).toBe(false);
      expect(line()).toBeNull();
      bridge.sent.length = 0;
      drag('drop', list, y, data);
      expect(bridge.sent).toEqual([]);
    });

    it('leaves a group it is the only row of by the header', () => {
      const alone = TABS.filter(({ id }) => id !== 2 && id !== 5);
      const { list, line, bridge } = setup(alone, GROUPS);
      const { data } = start(list.querySelector('.split-row')!);
      drag('dragOver', list, 40, data);
      expect(line()?.style.top).toBe('35px');
      bridge.sent.length = 0;
      drag('drop', list, 40, data);
      expect(bridge.sent).toEqual([{ type: 'tab_move', id: 3, before: 3 }]);
    });
  });

  it('goes to the end from the lower half of a split row that is last', () => {
    const tabs = [makeTab(1), makeTab(4), makeTab(2, { split: 's' }), makeTab(3, { split: 's' })];
    const { list, row, line, bridge } = setup(tabs, SPLIT);
    const split = list.querySelector('.split-row')!;
    // The split row is the third box, 72 to 108.
    const { data } = start(row(1));
    expect(drag('dragOver', split, 102, data)).toBe(false);
    expect(line()?.style.top).toBe('107px');
    bridge.sent.length = 0;
    drag('drop', split, 102, data);
    expect(bridge.sent).toEqual([{ type: 'tab_move', id: 1, before: 0 }]);
  });

  it.each([
    // The New Tab row after the four rows (144 to 180): the last slot.
    ['bottom', false, 150, '143px', 0],
    // The New Tab row before them (0 to 36): the first slot.
    ['top', true, 10, '35px', 1],
  ])('takes the New Tab row at the %s as the slot next to it', (_edge, atTop, y, top, before) => {
    const { list, row, line, bridge } = setup(FOUR, {}, { new_tabs_at_top: atTop });
    const newTab = list.querySelector('.new-tab-row')!;
    const { data } = start(row(3));
    expect(drag('dragOver', newTab, y, data)).toBe(false);
    expect(line()?.style.top).toBe(top);
    bridge.sent.length = 0;
    drag('drop', newTab, y, data);
    expect(bridge.sent).toEqual([{ type: 'tab_move', id: 3, before }]);
  });

  it('takes the New Tab row out of its stuck place only while a tab is dragged over the list', () => {
    const { list, row } = setup();
    const over = () => list.getAttribute('data-drag-over');
    // A drag that is no tab's changes nothing.
    drag('dragOver', row(3), 100, Object.assign(new Transfer(), { types: ['Files'] }));
    expect(over()).toBeNull();
    let { data } = start(row(2));
    expect(over()).toBeNull();
    // Over the list, also where nothing can land.
    drag('dragOver', row(2), 40, data);
    expect(over()).toBe('true');
    // dragleave between the list's children: still over it.
    drag('dragLeave', row(2), 30, data);
    expect(over()).toBe('true');
    // Out of the list's scroll box: stuck again until the drag comes back.
    drag('dragLeave', list, 450, data);
    expect(over()).toBeNull();
    drag('dragOver', row(3), 100, data);
    expect(over()).toBe('true');
    drag('drop', row(3), 100, data);
    expect(over()).toBeNull();
    // A drag that ends (Escape, a release elsewhere) puts it back too.
    ({ data } = start(row(2)));
    drag('dragOver', row(3), 100, data);
    expect(over()).toBe('true');
    fireEvent.dragEnd(row(2), { dataTransfer: data });
    expect(over()).toBeNull();
  });
});

/*
 * A lone tab's row on the middle of another row (Mac SidebarTabListViewController
 * .swift:2010-2025, :2705-2741): the boxes, 240 wide: 1 at 0, 2 at 36, the split
 * 3 | 4 at 72, 5 at 108, the split 6 | 7 | 8 | 9 at 144, the header at 180, 10 at
 * 216, the New Tab row at 252.
 */
describe('dropping a tab on the middle of a row', () => {
  const pane = (id: number, split: string) => makeTab(id, { split });
  const TABS = [
    makeTab(1),
    makeTab(2, { audible: true }),
    pane(3, 's'),
    pane(4, 's'),
    makeTab(5),
    ...[6, 7, 8, 9].map((id) => pane(id, 'full')),
    makeTab(10, { group: 'g' }),
  ];
  const SLICE = {
    splits: [
      { id: 's', layout: 'vertical' as const, tabs: [3, 4] },
      { id: 'full', layout: 'vertical' as const, tabs: [6, 7, 8, 9] },
    ],
    groups: [{ id: 'g', title: '', color: 'blue' as const, collapsed: false }],
  };
  const open = () => {
    const utils = setup(TABS, SLICE);
    const { list } = utils;
    /** Each preview: the row it is in and where. */
    const previews = () =>
      Array.from(list.querySelectorAll('.split-drop-placeholder'), (mark) => {
        const at = mark.parentElement!;
        return at.matches('.tab-row')
          ? [at.getAttribute('aria-label'), at.getAttribute('data-split-drop')]
          : [
              at.getAttribute('aria-label'),
              Array.from(at.querySelectorAll('.split-segment, .split-drop-placeholder')).indexOf(
                mark,
              ),
            ];
      });
    return { ...utils, previews };
  };

  it.each([
    ['left', 60, 0],
    ['right', 180, 1],
  ])("shows and makes a split on a tab row's %s", (side, x, slot) => {
    const { list, row, line, previews, bridge } = open();
    const { data } = start(row(1));
    expect(drag('dragOver', row(2), 54, data, x)).toBe(false);
    expect(data.dropEffect).toBe('move');
    expect(previews()).toEqual([['Tab 2', side]]);
    expect(within(row(2)).getAllByText('Tab 2')).toHaveLength(1);
    expect(row(2).querySelector('.split-drop-placeholder svg')).not.toBeNull();
    expect(line()).toBeNull();
    bridge.sent.length = 0;
    expect(drag('drop', list, 54, data, x)).toBe(false);
    fireEvent.dragEnd(row(1), { dataTransfer: data });
    expect(bridge.sent).toEqual([{ type: 'tab_split', id: 1, target: 2, slot }]);
    expect(previews()).toEqual([]);
    expect(row(2).hasAttribute('data-split-drop')).toBe(false);
  });

  it.each([
    [20, 0],
    [120, 1],
    [220, 2],
  ])('shows and adds a pane to a split row at x %i', (x, slot) => {
    const { list, row, line, previews, bridge } = open();
    const { data } = start(row(1));
    drag('dragOver', list, 90, data, x);
    expect(previews()).toEqual([['Tab 3 | Tab 4', slot]]);
    expect(line()).toBeNull();
    bridge.sent.length = 0;
    drag('drop', list, 90, data, x);
    expect(bridge.sent).toEqual([{ type: 'tab_split', id: 1, target: 3, slot }]);
    expect(previews()).toEqual([]);
  });

  it('follows the pointer from slot to slot, and shows the line or the preview, never both', () => {
    const { list, row, line, previews, bridge } = open();
    const { data } = start(row(1));
    drag('dragEnter', list, 54, data, 60);
    expect(previews()).toEqual([['Tab 2', 'left']]);
    drag('dragOver', list, 54, data, 180);
    expect(previews()).toEqual([['Tab 2', 'right']]);
    drag('dragOver', list, 90, data, 180);
    expect(previews()).toEqual([['Tab 3 | Tab 4', 2]]);
    // The edge of the split row: the line after it.
    drag('dragOver', list, 104, data, 180);
    expect([previews(), line()?.style.top]).toEqual([[], '107px']);
    drag('dragOver', list, 126, data, 60);
    expect([previews(), line()]).toEqual([[['Tab 5', 'left']], null]);
    drag('dragOver', list, 110, data, 60);
    expect([previews(), line()?.style.top]).toEqual([[], '107px']);
    bridge.sent.length = 0;
    drag('drop', list, 110, data, 60);
    expect(bridge.sent).toEqual([{ type: 'tab_move', id: 1, before: 5 }]);
  });

  it('offers no fifth pane: a full split is by its halves', () => {
    const { list, row, line, previews, bridge } = open();
    const { data } = start(row(1));
    drag('dragOver', list, 160, data);
    expect([previews(), line()?.style.top]).toEqual([[], '143px']);
    drag('dragOver', list, 164, data);
    expect([previews(), line()?.style.top]).toEqual([[], '179px']);
    bridge.sent.length = 0;
    drag('drop', list, 164, data);
    expect(bridge.sent).toEqual([{ type: 'tab_move', id: 1, before: 10 }]);
  });

  it('leaves its own row and the rows of a group as they were', () => {
    const { list, row, line, previews, bridge } = open();
    const { data } = start(row(5));
    drag('dragOver', list, 126, data);
    expect([previews(), line()]).toEqual([[], null]);
    drag('dragOver', list, 190, data);
    expect([previews(), line()?.style.top]).toEqual([[], '179px']);
    drag('dragOver', list, 230, data);
    expect([previews(), line()?.getAttribute('data-in-group')]).toEqual([[], 'true']);
    bridge.sent.length = 0;
    drag('drop', list, 230, data);
    expect(bridge.sent).toEqual([{ type: 'tab_move', id: 5, before: 10, group: 'g' }]);
  });

  it("is by halves for a group's member and for a split row", () => {
    const { list, row, line, previews, bridge } = open();
    const split = list.querySelector('.split-row')!;
    for (const [source, id] of [
      [row(10), 10],
      [split, 3],
    ] as const) {
      const { data } = start(source);
      drag('dragOver', list, 16, data);
      expect([previews(), line()?.style.top]).toEqual([[], '-1px']);
      bridge.sent.length = 0;
      drag('drop', list, 16, data);
      expect(bridge.sent).toEqual([{ type: 'tab_move', id, before: 1 }]);
    }
  });

  /*
   * Mac merges no split into a tab or another split (SidebarTabListViewController
   * .swift:3434, :3461, TabGroupCellView.swift:1707, :1731). The boxes: 1 at 0, the
   * split 2 | 3 at 36, the header at 72, 4 at 108, the split 5 | 6 at 144.
   */
  it.each([
    ['in no group, over a tab row', 2, 16, '-1px', { before: 1 }],
    ["in no group, over a member's row", 2, 124, '107px', { before: 4, group: 'g' }],
    ["in no group, over a member's split row", 2, 160, '143px', { before: 5, group: 'g' }],
    ['in a group, over a tab row', 5, 16, '-1px', { before: 1 }],
    ["in a group, over a tab row's lower half", 5, 20, '35px', { before: 2 }],
    ["in no group, over a member's lower half", 2, 128, '143px', { before: 5, group: 'g' }],
    ['in a group, over a split row', 5, 52, '35px', { before: 2 }],
    ["in a group, over a member's row", 5, 124, '107px', { before: 4, group: 'g' }],
  ])('makes no split of a split row %s: it goes by the halves', (_what, id, y, top, place) => {
    const own = (tab: number, split: string) => makeTab(tab, { group: 'g', split });
    const tabs = [makeTab(1), pane(2, 's'), pane(3, 's'), makeTab(4, { group: 'g' })];
    const { list, line, bridge } = setup([...tabs, own(5, 't'), own(6, 't')], {
      splits: [
        { id: 's', layout: 'vertical', tabs: [2, 3] },
        { id: 't', layout: 'vertical', tabs: [5, 6] },
      ],
      groups: SLICE.groups,
    });
    const { data } = start(list.querySelector(`.split-row:has([data-tab-id="${String(id)}"])`)!);
    drag('dragOver', list, y, data, 60);
    expect(list.querySelector('.split-drop-placeholder')).toBeNull();
    expect(line()?.style.top).toBe(top);
    bridge.sent.length = 0;
    drag('drop', list, y, data, 60);
    expect(bridge.sent).toEqual([{ type: 'tab_move', id, ...place }]);
  });

  it.each(['leave', 'end', 'elsewhere'])('takes the preview away and sends nothing: %s', (how) => {
    const { list, row, previews, bridge } = open();
    const { data } = start(row(1));
    drag('dragOver', list, 54, data);
    expect(previews()).toHaveLength(1);
    bridge.sent.length = 0;
    if (how === 'leave') {
      drag('dragLeave', list, 450, data);
    } else if (how === 'end') {
      // Escape: the source's dragend.
      fireEvent.dragEnd(row(1), { dataTransfer: data });
    } else {
      // Another surface of the sidebar took the drop.
      act(() => {
        endSidebarDrag('grid');
      });
    }
    expect(previews()).toEqual([]);
    expect(bridge.sent).toEqual([]);
  });

  it('keeps the preview on a row that is drawn again while the pointer rests', () => {
    const { list, row, previews, emit } = open();
    const { data } = start(row(1));
    drag('dragOver', list, 54, data, 60);
    emit({ tabs: { items: TABS.map((tab) => ({ ...tab, title: `${tab.title}!` })), ...SLICE } });
    expect(previews()).toEqual([['Tab 2!', 'left']]);
  });
});

/*
 * A tab group dragged by its header (Mac TabGroupCellView.swift:243-287,
 * SidebarTabListViewController.swift:5800-5847): 1, the open group g of 2 and 3,
 * 4, the group h of 5 and 6, 7. While g is dragged only its header is drawn.
 */
describe('dragging a tab group by its header', () => {
  const ITEMS = [
    makeTab(1, { active: true }),
    makeTab(2, { group: 'g' }),
    makeTab(3, { group: 'g' }),
    makeTab(4),
    makeTab(5, { group: 'h' }),
    makeTab(6, { group: 'h' }),
    makeTab(7),
  ];
  const groups = (collapsed: { readonly g?: boolean; readonly h?: boolean } = {}) =>
    (['g', 'h'] as const).map((id) => ({
      id,
      title: id === 'g' ? 'Work' : 'Home',
      color: 'blue' as const,
      collapsed: collapsed[id] ?? false,
    }));
  const frames = new Map<number, FrameRequestCallback>();
  let lastFrame = 0;

  beforeEach(() => {
    frames.clear();
    vi.stubGlobal('requestAnimationFrame', (callback: FrameRequestCallback) => {
      lastFrame += 1;
      frames.set(lastFrame, callback);
      return lastFrame;
    });
    vi.stubGlobal('cancelAnimationFrame', (id: number) => {
      frames.delete(id);
    });
  });
  afterEach(() => {
    vi.unstubAllGlobals();
  });

  const runFrames = () => {
    act(() => {
      for (const callback of frames.values()) callback(0);
      frames.clear();
    });
  };

  function opened(collapsed: Parameters<typeof groups>[0] = {}, items: readonly Tab[] = ITEMS) {
    const utils = setup(items, { groups: groups(collapsed) });
    const { list, bridge, layout } = utils;
    const header = (title = 'Work') =>
      list.querySelector(`.tab-group-header[aria-label="${title}"]`)!;
    const block = (title = 'Work') => header(title).closest('.tab-group')!;
    const rowsOf = (title = 'Work') => block(title).querySelectorAll('.tab-row').length;
    /** Starts the drag; the frame after it has folded the group. */
    const lift = (title = 'Work') => {
      const { data, started } = start(header(title));
      expect(started).toBe(true);
      runFrames();
      layout();
      bridge.sent.length = 0;
      return data;
    };
    return { ...utils, header, rowsOf, lift };
  }

  it('carries only its own empty marker, from the header alone', () => {
    const { header } = opened();
    expect(header().getAttribute('draggable')).toBe('true');
    const { data, started } = start(header(), header().querySelector('.tab-group-title')!);
    expect(started).toBe(true);
    expect(data.types).toEqual([GROUP_DRAG_TYPE]);
    expect(data.values.get(GROUP_DRAG_TYPE)).toBe('');
    expect(data.effectAllowed).toBe('move');
    expect(sidebarDrag()).toEqual({ kind: 'group', id: 'g' });
  });

  it('starts no drag from the chevron or the close button', () => {
    const { header, rowsOf } = opened();
    for (const part of ['.tab-group-chevron', '.tab-group-chevron svg', '.tab-group-close']) {
      const { data, started } = start(header(), header().querySelector(part)!);
      expect(started).toBe(false);
      expect(data.types).toEqual([]);
      expect(sidebarDrag()).toBeNull();
    }
    runFrames();
    expect(rowsOf()).toBe(2);
  });

  it('draws its header alone one frame after the start, in the state it was', () => {
    const { header, rowsOf } = opened();
    start(header());
    expect(rowsOf()).toBe(2);
    runFrames();
    expect(rowsOf()).toBe(0);
    expect(rowsOf('Home')).toBe(2);
    expect(header().getAttribute('aria-expanded')).toBe('true');
    expect(header().getAttribute('data-collapsed')).toBe('false');
    expect(header().querySelector('.tab-group-chevron')!.getAttribute('data-open')).toBe('true');
  });

  it('draws its rows again after a drop and after an end without one', () => {
    const { header, rowsOf, list, lift } = opened();
    const data = lift();
    drag('dragOver', list, 5, data);
    drag('drop', list, 5, data);
    expect(rowsOf()).toBe(2);
    fireEvent.dragEnd(header(), { dataTransfer: lift() });
    expect(rowsOf()).toBe(2);
    // An end that comes before the frame.
    const { data: early } = start(header());
    fireEvent.dragEnd(header(), { dataTransfer: early });
    runFrames();
    expect(rowsOf()).toBe(2);
  });

  it('leaves a collapsed group collapsed', () => {
    const { header, rowsOf, lift } = opened({ g: true });
    fireEvent.dragEnd(header(), { dataTransfer: lift() });
    expect(rowsOf()).toBe(0);
    expect(header().getAttribute('aria-expanded')).toBe('false');
  });

  // Folded: 1 at 0, g at 36, 4 at 72, h at 108, 5, 6 at 144, 180, 7 at 216, the
  // New Tab row at 252.
  it.each([
    ['above the first row', 5, 1, '-1px'],
    ["above the other group's header", 115, 5, '107px'],
    ["after the other group, from its last row's lower half", 210, 7, '215px'],
    ['after the last row', 245, 0, '251px'],
    ['on the New Tab row', 270, 0, '251px'],
    ['in the blank area', 350, 0, '251px'],
  ])('goes %s by one message', (_name, y, before, top) => {
    const { list, line, bridge, lift } = opened();
    const data = lift();
    expect(drag('dragOver', list, y, data)).toBe(false);
    expect(data.dropEffect).toBe('move');
    expect(line()?.style.top).toBe(top);
    expect(line()?.hasAttribute('data-in-group')).toBe(false);
    expect(drag('drop', list, y, data)).toBe(false);
    expect(bridge.sent).toEqual([{ type: 'group_move', guid: 'g', before }]);
    expect(line()).toBeNull();
    expect(sidebarDrag()).toBeNull();
  });

  it('takes both halves of a collapsed group and stands before or after it', () => {
    for (const [y, before] of [
      [115, 5],
      [135, 7],
    ] as const) {
      const { list, bridge, lift } = opened({ h: true });
      const data = lift();
      drag('dragOver', list, y, data);
      drag('drop', list, y, data);
      expect(bridge.sent).toEqual([{ type: 'group_move', guid: 'g', before }]);
      cleanup();
    }
  });

  it('shows no line and sends nothing at its own place and in another group', () => {
    const { list, line, bridge, lift } = opened();
    for (const y of [30, 45, 65, 80, 135, 150, 170, 185]) {
      const data = lift();
      expect(drag('dragOver', list, y, data)).toBe(false);
      expect(line()).toBeNull();
      drag('drop', list, y, data);
      expect(bridge.sent).toEqual([]);
    }
  });

  it('makes no split on the middle of a row', () => {
    const { list, lift } = opened();
    drag('dragOver', list, 18, lift());
    expect(list.querySelector('[data-split-drop], .split-drop-placeholder')).toBeNull();
  });

  it('ends when the group is gone, not when one of its tabs closes', () => {
    const { list, line, emit, layout, lift } = opened();
    const data = lift();
    drag('dragOver', list, 5, data);
    emit({ tabs: { items: ITEMS.filter(({ id }) => id !== 2), groups: groups() } });
    layout();
    expect(sidebarDrag()).not.toBeNull();
    emit({
      tabs: { items: ITEMS.filter(({ group }) => group !== 'g'), groups: groups().slice(1) },
    });
    expect(sidebarDrag()).toBeNull();
    expect(line()).toBeNull();
  });

  // The header must stay the element the drag started on: dragend goes to it.
  it.each(['its first tab closes', 'its last tab closes'])('ends as usual after %s', (what) => {
    const { list, header, rowsOf, emit, layout, lift } = opened();
    const dragged = header();
    const data = lift();
    const closed = what === 'its first tab closes' ? 2 : 3;
    emit({ tabs: { items: ITEMS.filter(({ id }) => id !== closed), groups: groups() } });
    layout();
    expect(list.contains(dragged)).toBe(true);
    fireEvent.dragEnd(dragged, { dataTransfer: data });
    expect(sidebarDrag()).toBeNull();
    expect(rowsOf()).toBe(1);
  });

  it('takes the New Tab row out of its stuck place while it is over the list', () => {
    const { list, lift } = opened();
    drag('dragOver', list, 45, lift());
    expect(list.getAttribute('data-drag-over')).toBe('true');
  });
});
