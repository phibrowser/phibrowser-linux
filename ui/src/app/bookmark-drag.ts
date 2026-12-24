// Copyright 2026 Phinomenon Inc.
// Licensed under the Apache License, Version 2.0; see the LICENSE file.

/*
 * Where a row dragged over the bookmark section lands. The rows are the tree in
 * its order, the rows of a closed folder left out, so a row's parent, its next
 * sibling and its subtree follow from the order and the levels.
 */

import type { PinnedCell } from '../bridge';
import type { Span } from './tab-drag';

/**
 * The one type a bookmark row's drag carries in its dataTransfer, with an
 * empty value: what is dragged stays in the page (Mac writes only Phi's own
 * pasteboard types, SidebarTabListViewController.swift:1711-1714).
 */
export const BOOKMARK_DRAG_TYPE = 'application/x-phi-bookmark';

/**
 * Whether the section takes the cell `guid` of `cells`, the grid's: a single
 * pinned tab. A pinned split, which Mac saves as a split bookmark
 * (BrowserState.swift:9354-9363), is not taken yet.
 */
export function isBookmarkable(cells: readonly PinnedCell[] | undefined, guid: string): boolean {
  const cell = cells?.find((one) => one.guid === guid);
  return cell !== undefined && !cell.panes;
}

/** A row of the section as drawn, its margins included. */
export interface LaidBookmark extends Span {
  readonly guid: string;
  /** 1 at the top level. */
  readonly level: number;
  readonly folder: boolean;
  readonly expanded: boolean;
}

export interface BookmarkLayout {
  /** Null in a Space without bookmarks. */
  readonly header: Span | null;
  /** Every row drawn, in order. */
  readonly rows: readonly LaidBookmark[];
  /** The divider between the section and the tab rows, null without one. */
  readonly divider: Span | null;
}

/** A place in the tree: in the folder `parent` ('' for the top level), before its row `before` ('' for its end). */
interface Place {
  readonly parent: string;
  readonly before: string;
}

/**
 * Where a drop goes: a line between two rows, at the `level` of the rows it
 * lands among, or `into` a closed folder, which shows no line but itself; `into`
 * with `parent` '' is the folded section, marked at its header.
 * `moves` is false at the row's own place.
 */
export type BookmarkSlot = Place & { readonly moves: boolean } & (
    | { readonly kind: 'line'; readonly lineY: number; readonly level: number }
    | { readonly kind: 'into' }
  );

/** A line slot; bookmarkSlot takes `moves` back at the row's own place. */
function line(parent: string, before: string, lineY: number, level: number): BookmarkSlot {
  return { kind: 'line', parent, before, lineY, level, moves: true };
}

function parentOf(rows: readonly LaidBookmark[], index: number): string {
  const level = rows[index]?.level ?? 1;
  return rows.slice(0, index).findLast((row) => row.level < level)?.guid ?? '';
}

/** The index after the last row of the subtree of the row at `index`. */
function subtreeEnd(rows: readonly LaidBookmark[], index: number): number {
  const level = rows[index]?.level ?? 1;
  const end = rows.findIndex((row, at) => at > index && row.level <= level);
  return end === -1 ? rows.length : end;
}

/** The row after the one at `index` in its folder, '' for none. */
function nextSibling(rows: readonly LaidBookmark[], index: number): string {
  const next = rows[subtreeEnd(rows, index)];
  return next && next.level === rows[index]?.level ? next.guid : '';
}

/**
 * The slot over the row at `index`. A bookmark takes a drop by halves, before
 * and after it. A closed folder, by its quarters: before it, into it, and in
 * its lower half after it; an open one: before it in the first quarter, else
 * its first child (Mac SidebarTabListViewController.swift:72-122, where AppKit
 * decides what is "on" the folder: taken here as the row's middle half, of
 * which a closed folder's lower part is after it all the same).
 */
function slotOver(rows: readonly LaidBookmark[], index: number, y: number): BookmarkSlot | null {
  const row = rows[index];
  if (!row) return null;
  const parent = parentOf(rows, index);
  const { guid, level } = row;
  const part = (y - row.top) / (row.bottom - row.top);
  if (part < (row.folder ? 0.25 : 0.5)) {
    return line(parent, guid, row.top, level);
  }
  if (row.folder && row.expanded) {
    const child = rows[index + 1];
    const before = child && child.level > level ? child.guid : '';
    return line(guid, before, row.bottom, level + 1);
  }
  if (row.folder && part < 0.5) return { kind: 'into', parent: guid, before: '', moves: true };
  return line(parent, nextSibling(rows, index), row.bottom, level);
}

const holds = (span: Span | null, y: number) => span !== null && span.top <= y && y < span.bottom;
const middle = (span: Span) => (span.top + span.bottom) / 2;

/**
 * Where what comes from outside lands in a section that lists no row: into a
 * folded one on its header, which is marked, and last under it (Mac
 * SidebarTabListViewController.swift:1924-1928, :4781-4799); in a Space without
 * bookmarks above the divider (:3384-3394), the whole line inside the list.
 */
function slotWithoutRows({ header, divider }: BookmarkLayout, y: number): BookmarkSlot | null {
  if (holds(header, y)) return { kind: 'into', parent: '', before: '', moves: true };
  if (!divider || !holds(divider, y) || y >= middle(divider)) return null;
  return line('', '', header ? header.bottom : divider.top + 1, 1);
}

/**
 * Where the row `source` lands with the pointer at `y`, or null where it
 * cannot. With `source` null what is dragged comes from outside the section (a
 * tab row, a pinned cell): it has no place or subtree of its own, so every slot moves it. The
 * header is the first place of the top level
 * (SidebarTabListViewController.swift:4781-4784), the upper half of the divider
 * its end; the lower half is the tab list's (:3386-3390). Nothing goes into
 * itself or its own subtree (BookmarkSectionController.swift:131-158). The
 * row's own place shows its line as well: Mac refuses it only at the drop
 * (:199-212).
 */
export function bookmarkSlot(
  layout: BookmarkLayout,
  y: number,
  source: string | null,
): BookmarkSlot | null {
  const { header, rows, divider } = layout;
  const from = source === null ? null : rows.findIndex((row) => row.guid === source);
  const first = rows[0];
  const last = rows[rows.length - 1];
  if (from === -1) return null;
  if (!first || !last) return slotWithoutRows(layout, y);
  let slot: BookmarkSlot | null;
  if (holds(header, y)) {
    slot = line('', first.guid, first.top, 1);
  } else if (divider && holds(divider, y)) {
    if (y >= middle(divider)) return null;
    slot = line('', '', last.bottom, 1);
  } else {
    const over = rows.findIndex((row) => holds(row, y));
    if (from !== null && over > from && over < subtreeEnd(rows, from)) return null;
    slot = slotOver(rows, over, y);
  }
  if (from === null || !slot) return slot;
  if (slot.parent === source) return null;
  const own =
    slot.kind === 'line' &&
    slot.parent === parentOf(rows, from) &&
    (slot.before === source || slot.before === nextSibling(rows, from));
  return own ? { ...slot, moves: false } : slot;
}
