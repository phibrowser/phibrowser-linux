// Copyright 2026 Phinomenon Inc.
// Licensed under the Apache License, Version 2.0; see the LICENSE file.

import { describe, expect, it } from 'vitest';
import type { PinnedCell } from '../bridge';
import {
  bookmarkSlot,
  isBookmarkable,
  type BookmarkLayout,
  type LaidBookmark,
} from './bookmark-drag';

/** A row of the tree below: its guid, level and kind (`+` open, `-` closed folder). */
type Row = readonly [guid: string, level: number, kind?: '+' | '-'];

// The header from 0 to 36, then the rows at a pitch of 36, then the divider.
const TREE: readonly Row[] = [
  ['A', 1],
  ['F', 1, '+'],
  ['F1', 2],
  ['G', 2, '-'],
  ['H', 2, '+'],
  ['H1', 3],
  ['E', 2, '+'],
  ['S', 1],
  ['C', 1, '-'],
  ['D', 1],
];

const LAYOUT: BookmarkLayout = {
  header: { top: 0, bottom: 36 },
  rows: TREE.map(([guid, level, kind], index): LaidBookmark => ({
    guid,
    level,
    folder: kind !== undefined,
    expanded: kind === '+',
    top: 36 * (index + 1),
    bottom: 36 * (index + 2),
  })),
  divider: { top: 396, bottom: 424 },
};

const line = (parent: string, before: string, lineY: number, level: number, moves: boolean) => ({
  kind: 'line',
  parent,
  before,
  lineY,
  level,
  moves,
});
const into = (parent: string) => ({ kind: 'into', parent, before: '', moves: true });

type Case = readonly [y: number, slot: ReturnType<typeof line> | ReturnType<typeof into> | null];

function check(source: string | null, cases: readonly Case[], layout = LAYOUT) {
  for (const [y, slot] of cases) {
    expect([y, bookmarkSlot(layout, y, source)]).toEqual([y, slot]);
  }
}

describe('where a dragged bookmark row lands', () => {
  it('takes every row, the header and the upper half of the divider', () => {
    check('D', [
      [10, line('', 'A', 36, 1, true)],
      [50, line('', 'A', 36, 1, true)],
      [60, line('', 'F', 72, 1, true)],
      // The open folder F: its top quarter, then its first child.
      [75, line('', 'F', 72, 1, true)],
      [95, line('F', 'F1', 108, 2, true)],
      [120, line('F', 'F1', 108, 2, true)],
      [130, line('F', 'G', 144, 2, true)],
      // The closed folder G: before it, into it, after it.
      [148, line('F', 'G', 144, 2, true)],
      [157, into('G')],
      [170, line('F', 'H', 180, 2, true)],
      [185, line('F', 'H', 180, 2, true)],
      [200, line('H', 'H1', 216, 3, true)],
      [240, line('H', '', 252, 3, true)],
      // The open folder E holds nothing: its first child is its end.
      [255, line('F', 'E', 252, 2, true)],
      [270, line('E', '', 288, 3, true)],
      [290, line('', 'S', 288, 1, true)],
      [310, line('', 'C', 324, 1, true)],
      [337, into('C')],
      // D's own place: a line, and no move.
      [350, line('', 'D', 360, 1, false)],
      [362, line('', 'D', 360, 1, false)],
      [390, line('', '', 396, 1, false)],
      [400, line('', '', 396, 1, false)],
      [415, null],
      [430, null],
      [-5, null],
    ]);
  });

  it('shows a line without a move at the place of the first row, and moves it to the end', () => {
    check('A', [
      [10, line('', 'A', 36, 1, false)],
      [50, line('', 'A', 36, 1, false)],
      [60, line('', 'F', 72, 1, false)],
      [350, line('', 'D', 360, 1, true)],
      [390, line('', '', 396, 1, true)],
      [400, line('', '', 396, 1, true)],
      [415, null],
    ]);
  });

  it('takes nothing below the rows without a divider', () => {
    check('A', [[400, null]], { ...LAYOUT, divider: null });
  });

  it('never puts an open folder into itself or its own subtree', () => {
    check('F', [
      ...[95, 120, 130, 148, 157, 170, 200, 240, 255, 270].map((y): Case => [y, null]),
      [75, line('', 'F', 72, 1, false)],
      [60, line('', 'F', 72, 1, false)],
      [290, line('', 'S', 288, 1, false)],
      [310, line('', 'C', 324, 1, true)],
      [10, line('', 'A', 36, 1, true)],
      [337, into('C')],
    ]);
  });

  it('never puts a closed folder into itself', () => {
    check('G', [
      [130, line('F', 'G', 144, 2, false)],
      [148, line('F', 'G', 144, 2, false)],
      [157, null],
      [170, line('F', 'H', 180, 2, false)],
      [337, into('C')],
      [50, line('', 'A', 36, 1, true)],
    ]);
  });

  it('knows the own place of a row that is alone in its folder', () => {
    check('H1', [
      [200, line('H', 'H1', 216, 3, false)],
      [240, line('H', '', 252, 3, false)],
      [270, line('E', '', 288, 3, true)],
      [157, into('G')],
    ]);
  });

  it('knows the own place of a nested open folder', () => {
    check('H', [
      [240, null],
      [200, null],
      [255, line('F', 'E', 252, 2, false)],
      [170, line('F', 'H', 180, 2, false)],
      [337, into('C')],
    ]);
  });

  it('has no own place and no own subtree for what comes from outside', () => {
    check(null, [
      [10, line('', 'A', 36, 1, true)],
      [50, line('', 'A', 36, 1, true)],
      [60, line('', 'F', 72, 1, true)],
      [75, line('', 'F', 72, 1, true)],
      [95, line('F', 'F1', 108, 2, true)],
      [120, line('F', 'F1', 108, 2, true)],
      [157, into('G')],
      [240, line('H', '', 252, 3, true)],
      [270, line('E', '', 288, 3, true)],
      [337, into('C')],
      [350, line('', 'D', 360, 1, true)],
      [362, line('', 'D', 360, 1, true)],
      [390, line('', '', 396, 1, true)],
      [400, line('', '', 396, 1, true)],
      [415, null],
      [430, null],
      [-5, null],
    ]);
  });

  // Mac SidebarTabListViewController.swift:1924-1928, :4781-4799.
  it('takes what comes from outside on a folded header and under it', () => {
    const folded = { ...LAYOUT, rows: [], divider: { top: 36, bottom: 64 } };
    check(
      null,
      [
        [-5, null],
        [0, into('')],
        [35, into('')],
        [36, line('', '', 36, 1, true)],
        [49, line('', '', 36, 1, true)],
        [50, null],
        [70, null],
      ],
      folded,
    );
    check(
      'A',
      [10, 40].map((y): Case => [y, null]),
      folded,
    );
  });

  // Mac SidebarTabListViewController.swift:3384-3394.
  it('takes it above the divider of a Space without bookmarks', () => {
    const empty = { header: null, rows: [], divider: { top: 100, bottom: 128 } };
    check(
      null,
      [
        [99, null],
        [100, line('', '', 101, 1, true)],
        [113, line('', '', 101, 1, true)],
        [114, null],
        [130, null],
      ],
      empty,
    );
    check('A', [[105, null]], empty);
    check(null, [[105, null]], { ...empty, divider: null });
  });

  it('lands nowhere when the dragged row is not listed', () => {
    check('gone', [[50, null]]);
  });
});

describe('isBookmarkable', () => {
  const cell = (guid: string): PinnedCell => ({
    guid,
    title: guid,
    url: '',
    icon: '',
    tab: 0,
    active: false,
    unloaded: false,
    favicon: 0,
    stored: 0,
  });
  it("takes a listed cell that is no pinned split's", () => {
    const cells = [cell('P'), { ...cell('U'), panes: [cell('U2')] }];
    expect(['P', 'U', 'U2', 'gone'].map((guid) => isBookmarkable(cells, guid))).toEqual([
      true,
      false,
      false,
      false,
    ]);
    expect(isBookmarkable(undefined, 'P')).toBe(false);
  });
});
