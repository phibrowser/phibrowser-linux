// Copyright 2026 Phinomenon Inc.
// Licensed under the Apache License, Version 2.0; see the LICENSE file.

/*
 * Where a tab row, a split row or a tab group dragged in the tab list lands (an
 * HTML5 drag: the list judges a drop by its own drop event, never by dragend's
 * dropEffect, which a web page that accepts the drag sets as well).
 */
import { MAX_SPLIT_PANES } from '../bridge/protocol';

/**
 * The one type a tab row's drag carries in its dataTransfer, with an empty
 * value: what is dragged stays in the page (Mac writes only Phi's own
 * pasteboard types, SidebarTabListViewController.swift:1681-1702). A drag
 * without it (a file, a link, text) is no tab drag.
 */
export const TAB_DRAG_TYPE = 'application/x-phi-tab';

/** The one type a tab group's drag carries, as TAB_DRAG_TYPE. */
export const GROUP_DRAG_TYPE = 'application/x-phi-tab-group';

/** A vertical extent in the list's coordinates (top included, bottom not). */
export interface Span {
  readonly top: number;
  readonly bottom: number;
}

/**
 * One item of the list a tab can go before: an ungrouped tab, a split, a group
 * (header and members). `first` is its first tab's id; its span is from its
 * first row's top margin to its last row's bottom margin, so that the edge
 * between two units is the middle of the gap between their rows.
 */
export interface DropUnit extends Span {
  readonly first: number;
  /** A group's id. */
  readonly group?: string | undefined;
}

/**
 * What the pointer can be over. An ungrouped tab row and a split row take a
 * drop by halves; on their middle a tab makes a split instead (splitDrop). A
 * group header takes one in its upper half, the New Tab row (at the top of the
 * tab rows or at their bottom) as the slot next to it. The lower
 * half of a header and a member join the group, which only a single tab's row
 * does; a drop on the bookmark section would make a bookmark: nothing lands
 * there. `divider` is the one under that section while a bookmark is dragged,
 * for which its lower half is the first slot; for the others it is part of
 * `bookmarks`. `other` is a row of no unit kind above (a split's pane drawn as
 * a row of its own).
 */
export type DropTargetKind =
  | 'tab'
  | 'split'
  | 'group-header'
  | 'group-member'
  | 'new-tab-top'
  | 'new-tab-bottom'
  | 'bookmarks'
  | 'divider'
  | 'other';

export interface DropTarget extends Span {
  readonly kind: DropTargetKind;
  /** The index in `units` of the unit it belongs to; -1 for none. */
  readonly unit: number;
  /** The horizontal extent of the row's box. */
  readonly left: number;
  readonly right: number;
  /** The tab id of a tab row, a group's too (a split row's first pane). */
  readonly tab?: number;
  /** How many panes a split row has. */
  readonly panes?: number;
}

export interface DropLayout {
  /** In list order. */
  readonly units: readonly DropUnit[];
  /** Every row the pointer can be over; one drawn over others (a stuck row) first. */
  readonly targets: readonly DropTarget[];
}

export interface DropSlot {
  /** The tab the dragged one is to stand before; 0: after the last, of the
   *  group's members when `group` is there. */
  readonly before: number;
  /** The tab group the slot is in; absent outside every group. */
  readonly group?: string;
  /** Where the line is drawn: the edge between two rows, or below the last. */
  readonly lineY: number;
}

/** A drop on the middle of a row: the dragged tab stands beside its tab or tabs. */
export interface SplitDrop {
  /** The row's tab id (a split row's first pane). */
  readonly target: number;
  /** The dragged tab's place among the panes: 0 before the first. */
  readonly slot: number;
}

/**
 * What a row's upper and lower edge, its margin included (Span), keep of a split
 * drop, for a drop before and after the row. Mac's number for a split row (SidebarTabListViewController
 * .swift:3441); a tab row's band is AppKit's own there.
 */
const SPLIT_DROP_EDGE = 8;

/** The row under the pointer. */
function targetAt({ targets }: DropLayout, y: number): DropTarget | undefined {
  return targets.find(({ top, bottom }) => top <= y && y < bottom);
}

/**
 * The split the tab `source` makes with the pointer at `x`, `y`, or null where
 * it makes none and dropSlot decides. Only the row of a tab in no group and no
 * split does, on the middle of another such row or of a split row with room, in
 * no group either (Mac SidebarTabListViewController.swift:3417-3480,
 * BrowserState+Split.swift:1142-1150). On a tab its left half is the place left
 * of it (:3482-3490); on a split row the nearest boundary of a pane is the slot
 * (TabViewModel.swift:22-34).
 */
export function splitDrop(
  layout: DropLayout,
  x: number,
  y: number,
  source: number | null,
): SplitDrop | null {
  if (!layout.targets.some(({ kind, tab }) => kind === 'tab' && tab === source)) return null;
  const over = targetAt(layout, y);
  if (over?.tab === undefined || over.tab === source) return null;
  if (y < over.top + SPLIT_DROP_EDGE || y >= over.bottom - SPLIT_DROP_EDGE) return null;
  const across = (x - over.left) / (over.right - over.left);
  if (over.kind === 'tab') return { target: over.tab, slot: across < 0.5 ? 0 : 1 };
  const { panes = MAX_SPLIT_PANES } = over;
  if (over.kind !== 'split' || panes >= MAX_SPLIT_PANES) return null;
  return { target: over.tab, slot: Math.max(0, Math.min(panes, Math.round(across * panes))) };
}

function inUpperHalf(over: DropTarget, y: number): boolean {
  return y < (over.top + over.bottom) / 2;
}

/**
 * The index in `units` the dragged unit goes before (`count`: after the
 * last) with the pointer at `y` over `over`, or null where that is no slot
 * between two units.
 */
function slotOver(over: DropTarget, y: number, count: number): number | null {
  const upper = inUpperHalf(over, y);
  switch (over.kind) {
    // By halves (Mac SidebarGroupDropResolver.swift:146-155); a split row is
    // one unit, so a drop never lands between its panes
    // (SidebarTabListViewController.swift:3496-3544).
    case 'tab':
    case 'split':
      return upper ? over.unit : over.unit + 1;
    // Before the group, the tab staying out of it
    // (SidebarGroupDropResolver.swift:263-281); the lower half joins the
    // group (slotInGroup).
    case 'group-header':
      return upper ? over.unit : null;
    // The tab slot next to the row (SidebarTabListViewController.swift:55-70,
    // used at :1874-1880).
    case 'new-tab-top':
      return 0;
    case 'new-tab-bottom':
      return count;
    // The gap under the divider is the first slot
    // (SidebarTabListViewController.swift:3582-3607).
    case 'divider':
      return upper ? null : 0;
    // A member's halves are slots in its group (slotInGroup); a drop on the
    // bookmark section would make a bookmark.
    case 'group-member':
    case 'bookmarks':
    case 'other':
      return null;
  }
}

/**
 * The slot in the tab group whose header's lower half or whose member `over` is:
 * the group's first (Mac SidebarGroupDropResolver.swift:262-281), or by the
 * member's halves, after the last one still in the group (Mac
 * TabGroupCellView.swift:1794-1826). Null for a row of no group and for
 * the two slots next to `source` in its own group, where nothing would change
 * (SidebarGroupDropResolver.swift:170-201). A collapsed group has no member rows.
 */
function slotInGroup(
  { units, targets }: DropLayout,
  over: DropTarget,
  y: number,
  source: number | null,
): DropSlot | null {
  const unit = units[over.unit];
  if (unit?.group === undefined) return null;
  const members = targets.filter(
    (target) => target.kind === 'group-member' && target.unit === over.unit,
  );
  const at = members.indexOf(over);
  const to = at === -1 || inUpperHalf(over, y) ? Math.max(at, 0) : at + 1;
  const next = members[to];
  const before = to === 0 ? unit.first : (next?.tab ?? 0);
  if (before === source || (to > 0 && members[to - 1]?.tab === source)) return null;
  return { before, lineY: next?.top ?? over.bottom, group: unit.group };
}

/**
 * The index in `units` a drop at `y` goes before: over the row `over` as slotOver
 * says; below every row, after the last unit (Mac SidebarTabListViewController
 * .swift:2093-2114).
 */
function unitSlot(
  { units, targets }: DropLayout,
  over: DropTarget | undefined,
  y: number,
): number | null {
  if (over) return slotOver(over, y, units.length);
  return y < Math.max(...targets.map(({ bottom }) => bottom)) ? null : units.length;
}

/** The slot before the unit `to`, after the last one when there is none. */
function slotBefore({ units, targets }: DropLayout, to: number): DropSlot | null {
  const next = units[to];
  if (next) return { before: next.first, lineY: next.top };
  const last = units[units.length - 1];
  if (last) return { before: 0, lineY: last.bottom };
  // A list without a tab: at the side of the New Tab row the tab will be on.
  const newTab = targets.find(({ kind }) => kind === 'new-tab-top' || kind === 'new-tab-bottom');
  if (!newTab) return null;
  return { before: 0, lineY: newTab.kind === 'new-tab-top' ? newTab.bottom : newTab.top };
}

/**
 * Where the tab `source` (a split row's first pane) lands with the pointer at
 * `y`, or null where it cannot: where unitSlot says, or, when it `joins` groups,
 * as slotInGroup does. A slot that leaves an ungrouped row where it is (just
 * before or after it) is none, so it shows no line; a group's member leaves its
 * group at any slot between two units (SidebarGroupDropResolver.swift:170-201).
 * With `source` null what is dragged is no row of the list (a pinned cell, a
 * bookmark): no slot is its own.
 */
export function dropSlot(
  layout: DropLayout,
  y: number,
  source: number | null,
  joins = false,
): DropSlot | null {
  const { units, targets } = layout;
  const own = units.findIndex(({ first }) => first === source);
  const listed = own !== -1 || targets.some(({ tab }) => tab === source);
  if (source !== null && !listed) return null;
  const from = units[own]?.group === undefined ? own : -1;
  const over = targetAt(layout, y);
  const to = unitSlot(layout, over, y);
  if (to === null) return over && joins ? slotInGroup(layout, over, y, source) : null;
  if (from !== -1 && (to === from || to === from + 1)) return null;
  return slotBefore(layout, to);
}

/**
 * Where the tab group `source` lands with the pointer at `y`, or null where it
 * cannot: between two units or at the end as unitSlot says, or, from the lower half of the last
 * row drawn of another group (its last member, a collapsed one's header), after
 * that group. Never inside a group (Mac SidebarTabListViewController.swift:
 * 1998-2005) and never where it stands (BrowserState.swift:7302-7311).
 */
export function groupDropSlot(layout: DropLayout, y: number, source: string): DropSlot | null {
  const own = layout.units.findIndex(({ group }) => group === source);
  if (own === -1) return null;
  const over = targetAt(layout, y);
  let to = unitSlot(layout, over, y);
  if (to === null && over && layout.units[over.unit]?.group !== undefined) {
    const last = layout.targets.findLast(({ unit }) => unit === over.unit);
    if (over === last && !inUpperHalf(over, y)) to = over.unit + 1;
  }
  return to === null || to === own || to === own + 1 ? null : slotBefore(layout, to);
}
