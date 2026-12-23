// Copyright 2026 Phinomenon Inc.
// Licensed under the Apache License, Version 2.0; see the LICENSE file.

/*
 * What is dragged in the sidebar (HTML5 drag and drop), shared by the pinned
 * grid, the bookmark section and the tab list: a drag that starts in one passes
 * over the others, and each may be dropped in the two it did not start in (what a
 * surface refuses is its own rule). It stays in the page; the browser's
 * dataTransfer carries only a marker. The page has one pointer, so one drag at
 * a time.
 */

import { BOOKMARK_DRAG_TYPE } from './bookmark-drag';
import { PIN_DRAG_TYPE } from './pin-drag';
import { TAB_DRAG_TYPE } from './tab-drag';

export type SidebarDrag =
  /** `member`: its row stands in a tab group, so no slot of the list is its
   *  own: each one outside the group takes it out. `split`: a split row, all
   *  its panes, named by its first one. */
  | {
      readonly kind: 'tab';
      readonly id: number;
      readonly member?: boolean;
      readonly split?: boolean;
    }
  | { readonly kind: 'pin'; readonly guid: string }
  | { readonly kind: 'bookmark'; readonly guid: string };

/** The surface that took the drop; undefined: an end without one of our drops. */
export type DropSurface = 'grid' | 'list' | 'bookmarks' | undefined;

type EndListener = (drag: SidebarDrag, by: DropSurface) => void;

const MARKERS = { tab: TAB_DRAG_TYPE, pin: PIN_DRAG_TYPE, bookmark: BOOKMARK_DRAG_TYPE } as const;

let current: SidebarDrag | null = null;
const listeners = new Set<EndListener>();

/** At a row's or a cell's dragstart: one empty marker of its kind, a move. */
export function startSidebarDrag(data: DataTransfer, drag: SidebarDrag): void {
  endSidebarDrag();
  data.setData(MARKERS[drag.kind], '');
  data.effectAllowed = 'move';
  current = drag;
}

/** What is dragged now, null for nothing. */
export function sidebarDrag(): SidebarDrag | null {
  return current;
}

/**
 * What `event` drags: the drag that started here, when the event carries its
 * marker; null for anything else (a file, a link, text).
 */
export function dragOf(event: DragEvent): SidebarDrag | null {
  return current && event.dataTransfer?.types.includes(MARKERS[current.kind]) ? current : null;
}

/**
 * The drag is over: a surface's own drop (`by`), the source's dragend, or the
 * source is gone (no dragend comes from an element that is). Each surface is
 * told, once: the source's events do not reach the others. The dragend
 * after a drop finds nothing to end.
 */
export function endSidebarDrag(by?: DropSurface): void {
  const ended = current;
  if (!ended) return;
  current = null;
  for (const listener of listeners) listener(ended, by);
}

/** Calls `listener` at each end; returns the call that stops it. */
export function onSidebarDragEnd(listener: EndListener): () => void {
  listeners.add(listener);
  return () => {
    listeners.delete(listener);
  };
}

/** The point of `event` is inside `element`'s box. */
export function isOver(element: Element, event: MouseEvent): boolean {
  const box = element.getBoundingClientRect();
  const { clientX: x, clientY: y } = event;
  return x >= box.left && x < box.right && y >= box.top && y < box.bottom;
}
