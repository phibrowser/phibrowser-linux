// Copyright 2026 Phinomenon Inc.
// Licensed under the Apache License, Version 2.0; see the LICENSE file.

import { describe, expect, it } from 'vitest';
import {
  dropSlot,
  groupDropSlot,
  splitDrop,
  type DropLayout,
  type DropTarget,
  type DropUnit,
} from './tab-drag';

/*
 * Layouts in the list's coordinates, each box a row's margin box (the 32 px
 * pill and its 2 px margins: a pitch of 36, shell.css). Where a drop lands:
 * Mac SidebarGroupDropResolver.swift:146-155 (an ungrouped tab row by
 * halves), :170-201 (the dragged tab's own slot), :263-281 (a group header by
 * halves: before the group, its first member), TabGroupCellView.swift:1794-1826
 * (a member by halves, after the last one inside the group),
 * SidebarTabListViewController.swift:
 * 2093-2114 (past the last row: the end), :3496-3544 (a split row by halves,
 * never between its panes), :55-70 with :1874-1880 (the New Tab row: the tab
 * slot next to it).
 */

function unit(first: number, top: number, bottom = top + 36): DropUnit {
  return { first, top, bottom };
}

function group(id: string, first: number, top: number, bottom: number): DropUnit {
  return { first, group: id, top, bottom };
}

function member(tab: number, index: number, top: number): DropTarget {
  return { kind: 'group-member', unit: index, tab, top, bottom: top + 36, left: 20, right: 240 };
}

function target(kind: DropTarget['kind'], index: number, top: number, bottom = top + 36) {
  return { kind, unit: index, top, bottom, left: 0, right: 240 };
}

/** A B C D, ungrouped (ids 101 to 104), and the New Tab row after them. */
const FOUR: DropLayout = {
  units: [unit(101, 0), unit(102, 36), unit(103, 72), unit(104, 108)],
  targets: [
    target('new-tab-bottom', -1, 144),
    target('tab', 0, 0),
    target('tab', 1, 36),
    target('tab', 2, 72),
    target('tab', 3, 108),
  ],
};

/*
 * A, a split row S (102, 107), an open group G (header, 103, 104), C (105), a
 * collapsed group H (106).
 */
const MIXED: DropLayout = {
  units: [
    unit(101, 0),
    unit(102, 36),
    group('g', 103, 72, 180),
    unit(105, 180),
    group('h', 106, 216, 252),
  ],
  targets: [
    target('tab', 0, 0),
    target('split', 1, 36),
    target('group-header', 2, 72),
    member(103, 2, 108),
    member(104, 2, 144),
    target('tab', 3, 180),
    target('group-header', 4, 216),
  ],
};

/* The bookmark section and the New Tab row above two tabs (101, 102). */
const TOP: DropLayout = {
  units: [unit(101, 136), unit(102, 172)],
  targets: [
    target('bookmarks', -1, 0, 100),
    target('new-tab-top', -1, 100),
    target('tab', 0, 136),
    target('tab', 1, 172),
  ],
};

/* A (101), a split row S (102, 103), C (104), a split row T (105, 106) last. */
const SPLITS: DropLayout = {
  units: [unit(101, 0), unit(102, 36), unit(104, 72), unit(105, 108)],
  targets: [
    target('tab', 0, 0),
    target('split', 1, 36),
    target('tab', 2, 72),
    target('split', 3, 108),
    target('new-tab-bottom', -1, 144),
  ],
};

describe('where a dragged tab lands', () => {
  it.each([
    // Over an ungrouped row: the upper half before it, the lower half after it.
    ['A upper', FOUR, 10, 102, { before: 101, lineY: 0 }],
    ['C lower', FOUR, 100, 102, { before: 104, lineY: 108 }],
    ['D lower: the end', FOUR, 130, 102, { before: 0, lineY: 144 }],
    ['B upper, dragging D', FOUR, 40, 104, { before: 102, lineY: 36 }],
    // The blank area below the list: the end, after the last tab.
    ['the blank area', FOUR, 200, 102, { before: 0, lineY: 144 }],
    ['the blank area, dragging A', FOUR, 181, 101, { before: 0, lineY: 144 }],
    // Before a split or a group, from the row above it.
    ['A lower, the split next', MIXED, 30, 105, { before: 102, lineY: 36 }],
    ['C lower, a group next', MIXED, 200, 101, { before: 106, lineY: 216 }],
    ['C upper, after a group', MIXED, 185, 101, { before: 105, lineY: 180 }],
    ['the blank area after a collapsed group', MIXED, 300, 101, { before: 0, lineY: 252 }],
    ['the last row, the New Tab row at the top', TOP, 200, 101, { before: 0, lineY: 208 }],
    // A split row by halves: before the split, after it; never between its panes.
    ['a split row, upper half', MIXED, 50, 105, { before: 102, lineY: 36 }],
    ['a split row, lower half, a group next', MIXED, 60, 105, { before: 103, lineY: 72 }],
    ['a split row, lower half, a tab next', SPLITS, 60, 101, { before: 104, lineY: 72 }],
    ['a split row, upper half, from below', SPLITS, 40, 104, { before: 102, lineY: 36 }],
    ['the last unit a split row, lower half', SPLITS, 130, 101, { before: 0, lineY: 144 }],
    // A group header's upper half: before the group, its first tab named.
    ["an open group header's upper half", MIXED, 80, 105, { before: 103, lineY: 72 }],
    ["a collapsed group header's upper half", MIXED, 220, 101, { before: 106, lineY: 216 }],
    // The New Tab row: the slot next to it, the last at the bottom, the
    // first at the top.
    ['the New Tab row at the bottom', FOUR, 150, 102, { before: 0, lineY: 144 }],
    ['the New Tab row at the top', TOP, 110, 102, { before: 101, lineY: 136 }],
    ['the New Tab row after a split row', SPLITS, 160, 104, { before: 0, lineY: 144 }],
  ])('%s', (_name, layout, y, source, slot) => {
    expect(dropSlot(layout, y, source)).toEqual(slot);
  });

  it.each([
    // The dragged tab's own two slots: a drop there would change nothing.
    ['its own upper half', FOUR, 40, 102],
    ['its own lower half', FOUR, 60, 102],
    ['the lower half of the row above it', FOUR, 30, 102],
    ['the upper half of the row below it', FOUR, 74, 102],
    ['the blank area, dragging the last tab', FOUR, 200, 104],
    ['the last row, dragging the last tab', FOUR, 130, 104],
    ['the lower half of the split row above it', SPLITS, 60, 104],
    ['the upper half of the header of the group below it', MIXED, 220, 105],
    ['the New Tab row at the bottom, dragging the last tab', FOUR, 150, 104],
    ['the New Tab row at the top, dragging the first tab', TOP, 110, 101],
    // Not a place for a drag that joins no group (the last argument left out):
    // a group header's lower half and a member. The bookmark section would make
    // a bookmark.
    ["a group header's lower half", MIXED, 100, 105],
    ['a group member, upper half', MIXED, 110, 105],
    ['a group member, lower half', MIXED, 170, 105],
    ["a collapsed group header's lower half", MIXED, 245, 101],
    ['the bookmark section', TOP, 50, 102],
    // A tab that is not in the list any more (closed during the drag).
    ['a dragged tab no longer listed', FOUR, 10, 999],
  ])('refuses %s', (_name, layout, y, source) => {
    expect(dropSlot(layout, y, source)).toBeNull();
  });

  // A tab's or a split's row over a group (the last argument): each slot in it names
  // the group, 0 the place after its last member.
  it.each([
    ["A, a header's lower half", 101, 100, { before: 103, lineY: 108, group: 'g' }],
    ['A, the first member, upper half', 101, 110, { before: 103, lineY: 108, group: 'g' }],
    ['A, the first member, lower half', 101, 140, { before: 104, lineY: 144, group: 'g' }],
    ['A, the last member, upper half', 101, 150, { before: 104, lineY: 144, group: 'g' }],
    ['A, the last member, lower half', 101, 170, { before: 0, lineY: 180, group: 'g' }],
    ["A, a collapsed header's lower half", 101, 245, { before: 106, lineY: 252, group: 'h' }],
    // The height of the slot after the last member, but outside the group.
    ['A, the row after the group, upper half', 101, 185, { before: 105, lineY: 180 }],
    ["A, a header's upper half", 101, 80, { before: 103, lineY: 72 }],
    ['C, right below the group', 105, 170, { before: 0, lineY: 180, group: 'g' }],
    ['the split, right above the group', 102, 100, { before: 103, lineY: 108, group: 'g' }],
    // A member in its own group and into another one.
    ["the last member, its header's lower half", 104, 100, { before: 103, lineY: 108, group: 'g' }],
    ['the last member, the first one', 104, 110, { before: 103, lineY: 108, group: 'g' }],
    ["the last member, another group's header", 104, 245, { before: 106, lineY: 252, group: 'h' }],
    ['the first member, after the last one', 103, 170, { before: 0, lineY: 180, group: 'g' }],
    // Around its own group a member takes both slots: it leaves the group.
    ["the first member, its header's upper half", 103, 80, { before: 103, lineY: 72 }],
    ['the first member, the split above', 103, 60, { before: 103, lineY: 72 }],
    ['the last member, the row below', 104, 185, { before: 105, lineY: 180 }],
    ['the only member of a collapsed group, above it', 106, 200, { before: 106, lineY: 216 }],
  ])('a row that may join a group: %s', (_name, source, y, slot) => {
    expect(dropSlot(MIXED, y, source, true)).toEqual(slot);
  });

  // The same place in the same group (Mac SidebarGroupDropResolver.swift:
  // 170-201).
  it.each([
    ['the last member, the lower half of the one above', 104, 140],
    ['the last member, its own upper half', 104, 150],
    ['the last member, its own lower half', 104, 170],
    ["the first member, its header's lower half", 103, 100],
    ['the first member, its own upper half', 103, 110],
    ['the first member, its own lower half', 103, 140],
    ['the first member, the upper half of the one below', 103, 150],
    ["a collapsed group's only member, its header's lower half", 106, 245],
    ['a tab no longer listed', 999, 110],
  ])('is no slot in the group: %s', (_name, source, y) => {
    expect(dropSlot(MIXED, y, source, true)).toBeNull();
  });

  // A pinned cell dragged into the list is no unit of it (source null): the
  // same places, none of them its own.
  it.each([
    ['A upper', FOUR, 10, { before: 101, lineY: 0 }],
    ['B upper', FOUR, 40, { before: 102, lineY: 36 }],
    ['B lower', FOUR, 60, { before: 103, lineY: 72 }],
    ['the blank area', FOUR, 200, { before: 0, lineY: 144 }],
    ['a split row, lower half', MIXED, 60, { before: 103, lineY: 72 }],
    ["a group header's upper half", MIXED, 80, { before: 103, lineY: 72 }],
    ["a group header's lower half", MIXED, 100, null],
    ['a group member', MIXED, 110, null],
    ['the bookmark section', TOP, 50, null],
  ])('a pinned cell over %s', (_name, layout, y, slot) => {
    expect(dropSlot(layout, y, null)).toEqual(slot);
  });

  // The line of a list without a tab stands at the New Tab row's side.
  it.each([
    ['the New Tab row', 110, { before: 0, lineY: 100 }],
    ['the blank area', 200, { before: 0, lineY: 100 }],
    ['the bookmark section', 50, null],
  ])('a pinned cell over %s of a list without a tab', (_name, y, slot) => {
    const empty: DropLayout = {
      units: [],
      targets: [target('new-tab-bottom', -1, 100), target('bookmarks', -1, 0, 100)],
    };
    expect(dropSlot(empty, y, null)).toEqual(slot);
  });

  // The divider under the bookmarks, whatever is dragged: its lower half is the
  // first slot.
  it.each([
    ['upper half', TOP.units, 105, null],
    ['lower half', TOP.units, 125, { before: 101, lineY: 136 }],
    ['lower half in a list without a tab', [], 125, { before: 0, lineY: 172 }],
  ])("a drag over the divider's %s", (_name, units, y, slot) => {
    const layout: DropLayout = {
      units,
      targets: [
        target('bookmarks', -1, 0, 100),
        target('divider', -1, 100, 136),
        target('new-tab-top', -1, 136),
      ],
    };
    expect(dropSlot(layout, y, null)).toEqual(slot);
  });

  it('draws the line below a New Tab row at the top of a list without a tab', () => {
    const empty: DropLayout = { units: [], targets: [target('new-tab-top', -1, 100)] };
    expect(dropSlot(empty, 110, null)).toEqual({ before: 0, lineY: 136 });
    expect(dropSlot(empty, 110, 101)).toBeNull();
  });

  it('takes the first target that holds the point: a row drawn over others wins', () => {
    // The New Tab row stuck at the bottom of the region, over the last row
    // (the upper half of D there would be before D).
    const stuck: DropLayout = {
      units: FOUR.units,
      targets: [target('new-tab-bottom', -1, 120), ...FOUR.targets.slice(1)],
    };
    expect(dropSlot(stuck, 125, 102)).toEqual({ before: 0, lineY: 144 });
    expect(dropSlot(stuck, 115, 102)).toEqual({ before: 104, lineY: 108 });
  });

  it('refuses a point in a hole between two targets that is not below the list', () => {
    const holed: DropLayout = {
      units: [unit(101, 0), unit(102, 50)],
      targets: [target('tab', 0, 0), target('tab', 1, 50)],
    };
    expect(dropSlot(holed, 40, 102)).toBeNull();
  });
});

/*
 * MIXED while G is dragged, drawn as its header alone: A, S (102, 107), G
 * (103), C (105), the collapsed H (106).
 */
const FOLDED: DropLayout = {
  units: [
    unit(101, 0),
    unit(102, 36),
    group('g', 103, 72, 108),
    unit(105, 108),
    group('h', 106, 144, 180),
  ],
  targets: [
    target('tab', 0, 0),
    target('split', 1, 36),
    target('group-header', 2, 72),
    target('tab', 3, 108),
    target('group-header', 4, 144),
    target('new-tab-bottom', -1, 180),
  ],
};

/* The group G (103) first, as its header alone, then A (101) and B (102). */
const FIRST: DropLayout = {
  units: [group('g', 103, 0, 36), unit(101, 36), unit(102, 72)],
  targets: [target('group-header', 0, 0), target('tab', 1, 36), target('tab', 2, 72)],
};

/* The New Tab row, A (101), the collapsed H (106). */
const NEW_TAB_TOP: DropLayout = {
  units: [unit(101, 36), group('h', 106, 72, 108)],
  targets: [target('new-tab-top', -1, 0), target('tab', 0, 36), target('group-header', 1, 72)],
};

/*
 * Mac moves a whole group between two rows of the list's top level
 * (SidebarTabListViewController.swift:1946-2008) and refuses its own place
 * (BrowserState.swift:7302-7311) and another group's rows (:1998-2005).
 */
describe('where a dragged tab group lands', () => {
  it.each([
    ['a tab row, upper half', FOLDED, 10, 'g', { before: 101, lineY: 0 }],
    ['a tab row, lower half', FOLDED, 30, 'g', { before: 102, lineY: 36 }],
    ['the middle of a tab row: no split', FOLDED, 16, 'g', { before: 101, lineY: 0 }],
    ['a split row, upper half', FOLDED, 40, 'g', { before: 102, lineY: 36 }],
    ['a split row, lower half', MIXED, 60, 'h', { before: 103, lineY: 72 }],
    ['the row after it, lower half', FOLDED, 130, 'g', { before: 106, lineY: 144 }],
    ["a collapsed group's header, upper half", FOLDED, 150, 'g', { before: 106, lineY: 144 }],
    ["a collapsed group's header, lower half", FOLDED, 170, 'g', { before: 0, lineY: 180 }],
    ["an open group's header, upper half", MIXED, 80, 'h', { before: 103, lineY: 72 }],
    ['the New Tab row at the bottom', FOLDED, 190, 'g', { before: 0, lineY: 180 }],
    ['the blank area', FOLDED, 400, 'g', { before: 0, lineY: 180 }],
    ['the last group to the top', FOLDED, 10, 'h', { before: 101, lineY: 0 }],
    ['the first group to the end', FIRST, 130, 'g', { before: 0, lineY: 108 }],
    ['the New Tab row at the top', NEW_TAB_TOP, 10, 'h', { before: 101, lineY: 36 }],
  ])('%s', (_name, layout, y, source, slot) => {
    expect(groupDropSlot(layout, y, source)).toEqual(slot);
  });

  it.each([
    ['its own header, upper half', FOLDED, 80, 'g'],
    ['its own header, lower half', FOLDED, 100, 'g'],
    ['the lower half of the row before it', FOLDED, 60, 'g'],
    ['the upper half of the row after it', FOLDED, 112, 'g'],
    ['its own rows, before they are gone', MIXED, 130, 'g'],
    ["an open group's header, lower half", MIXED, 100, 'h'],
    ["an open group's first row, upper half", MIXED, 115, 'h'],
    ["an open group's first row, lower half", MIXED, 135, 'h'],
    ["an open group's last row, upper half", MIXED, 150, 'h'],
    ['the lower half of the row before it, itself last', MIXED, 210, 'h'],
    ['the blank area, itself last', FOLDED, 400, 'h'],
    ['its own header, itself first', FIRST, 10, 'g'],
    ['the upper half of the row after it, itself first', FIRST, 40, 'g'],
    ['the bookmark section', TOP, 50, 'g'],
    ['a group that is not in the list', FOLDED, 10, 'x'],
  ])('nowhere over %s', (_name, layout, y, source) => {
    expect(groupDropSlot(layout, y, source)).toBeNull();
  });

  it("goes after an open group from its last row's lower half", () => {
    const layout: DropLayout = {
      units: [...MIXED.units, unit(108, 252)],
      targets: [...MIXED.targets, target('tab', 5, 252)],
    };
    expect(groupDropSlot(layout, 170, 'h')).toEqual({ before: 105, lineY: 180 });
    // Where it stands: right after that group.
    const next: DropLayout = {
      units: [group('g', 103, 0, 108), group('h', 106, 108, 144)],
      targets: [
        target('group-header', 0, 0),
        member(103, 0, 36),
        member(104, 0, 72),
        target('group-header', 1, 108),
      ],
    };
    expect(groupDropSlot(next, 100, 'h')).toBeNull();
  });
});

/*
 * On the middle of a row (Mac SidebarTabListViewController.swift:3417-3490,
 * TabViewModel.swift:22-34): a tab row's two sides, a split row's slots by its
 * panes' boundaries; 8 px at each edge of a row stay the reorder's (:3441).
 * Rows from x 0 to 240: A (101), a split of two (102, 103), B (104), a split of
 * three (105 to 107), a split of four (108 to 111), an open group (112, and the
 * split 113, 114), a pane drawn as a row (115), C (116).
 */
describe('where a dragged tab makes a split', () => {
  const at = (
    kind: DropTarget['kind'],
    index: number,
    top: number,
    tab: number,
    panes?: number,
  ) => ({
    ...target(kind, index, top),
    tab,
    ...(panes !== undefined && { panes }),
  });
  const ROWS: DropLayout = {
    units: [
      unit(101, 0),
      unit(102, 36),
      unit(104, 72),
      unit(105, 108),
      unit(108, 144),
      group('g', 112, 180, 288),
      unit(115, 288),
      unit(116, 324),
    ],
    targets: [
      target('new-tab-bottom', -1, 360),
      at('tab', 0, 0, 101),
      at('split', 1, 36, 102, 2),
      at('tab', 2, 72, 104),
      at('split', 3, 108, 105, 3),
      at('split', 4, 144, 108, 4),
      target('group-header', 5, 180),
      member(112, 5, 216),
      { ...member(113, 5, 252), panes: 2 },
      at('other', 6, 288, 115),
      at('tab', 7, 324, 116),
    ],
  };

  it.each([
    ['a tab, its left half', 0, 90, { target: 104, slot: 0 }],
    ['a tab, just left of its middle', 119, 90, { target: 104, slot: 0 }],
    ['a tab, its middle', 120, 90, { target: 104, slot: 1 }],
    ['a tab, its right edge', 239, 90, { target: 104, slot: 1 }],
    ['a tab, the first px of the band', 10, 80, { target: 104, slot: 0 }],
    ['a tab, the last px of the band', 10, 99, { target: 104, slot: 0 }],
    ['a pair, before the first pane', 59, 54, { target: 102, slot: 0 }],
    ['a pair, after the first pane', 60, 54, { target: 102, slot: 1 }],
    ['a pair, before the second pane', 179, 54, { target: 102, slot: 1 }],
    ['a pair, after the second pane', 180, 54, { target: 102, slot: 2 }],
    ['three panes, first', 10, 126, { target: 105, slot: 0 }],
    ['three panes, second', 80, 126, { target: 105, slot: 1 }],
    ['three panes, third', 160, 126, { target: 105, slot: 2 }],
    ['three panes, last', 230, 126, { target: 105, slot: 3 }],
    ['a point left of a split row', -5, 54, { target: 102, slot: 0 }],
    ['a point right of a split row', 300, 54, { target: 102, slot: 2 }],
  ])('%s', (_name, x, y, drop) => {
    expect(splitDrop(ROWS, x, y, 101)).toEqual(drop);
  });

  it.each([
    ["a tab's upper edge", 79],
    ["a tab's lower edge", 100],
    ["a split's upper edge", 43],
    ["a split's lower edge", 64],
    ['a split of four', 162],
    ['its own row', 18],
    ["a group's header", 198],
    ["a group's tab", 234],
    ["a group's split row", 270],
    ["a split's pane drawn as a row", 306],
    ['the New Tab row', 378],
    ['the blank area', 500],
  ])('is none over %s', (_name, y) => {
    expect(splitDrop(ROWS, 60, y, 101)).toBeNull();
  });

  it.each([
    ["a group's member", 112],
    ['a split row', 102],
    ['a pinned cell or a bookmark', null],
    ['a tab no longer listed', 999],
  ])('takes a lone tab outside every group only: none for %s', (_name, source) => {
    expect(splitDrop(ROWS, 60, 90, source)).toBeNull();
    expect(splitDrop(ROWS, 60, 126, source)).toBeNull();
  });

  it('is none under a row drawn over the target', () => {
    const stuck = {
      ...ROWS,
      targets: [target('new-tab-bottom', -1, 72), ...ROWS.targets.slice(1)],
    };
    expect(splitDrop(stuck, 60, 90, 101)).toBeNull();
  });
});
