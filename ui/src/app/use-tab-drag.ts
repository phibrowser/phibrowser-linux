// Copyright 2026 Phinomenon Inc.
// Licensed under the Apache License, Version 2.0; see the LICENSE file.

import { useEffect, useRef, useState, type RefObject } from 'react';
import type { ClientStore, Tab } from '../bridge';
import { isPinnable } from './pin-drag';
import {
  dragOf,
  endSidebarDrag,
  isOver,
  onSidebarDragEnd,
  sidebarDrag,
  startSidebarDrag,
  type SidebarDrag,
} from './sidebar-drag';
import {
  dropSlot,
  splitDrop,
  type DropLayout,
  type DropSlot,
  type DropTarget,
  type DropTargetKind,
  type DropUnit,
  type Span,
  type SplitDrop,
} from './tab-drag';

/** A row the list lets the pointer drag (TabRow and SplitRow draw the attribute). */
const DRAGGABLE_ROW = '.tab-row[draggable="true"], .split-row[draggable="true"]';

/** The bookmark section and the divider under it, children of the tab list. */
const BOOKMARKS = ':scope > .bookmarks, :scope > .bm-divider';

/** A tab whose own row can be dragged: one in no split, a tab group's too. */
export function dragsAlone(tab: Tab): boolean {
  return tab.split === undefined;
}

/** An element's vertical extent with its margins, in the viewport. */
export function span(element: Element): Span {
  const box = element.getBoundingClientRect();
  const style = getComputedStyle(element);
  return {
    top: box.top - (parseFloat(style.marginTop) || 0),
    bottom: box.bottom + (parseFloat(style.marginBottom) || 0),
  };
}

/** The tab id a row names: its own, or its first pane's. */
function tabIdOf(row: Element): number {
  const named = row.matches('[data-tab-id]') ? row : row.querySelector('[data-tab-id]');
  return Number(named?.getAttribute('data-tab-id'));
}

/**
 * The list as tab-drag.ts reads it, measured now (the rows move as the list
 * scrolls): the units of `.tab-rows` and every row the pointer can be over,
 * the New Tab row first (it is drawn over the rows where it sticks). `tabs`
 * says which group a drawn one is, by its first tab.
 */
function measure(
  list: Element,
  dragged: SidebarDrag['kind'],
  tabs: readonly Tab[] | undefined,
): DropLayout {
  const units: DropUnit[] = [];
  const targets: DropTarget[] = [];
  const add = (
    kind: DropTargetKind,
    element: Element,
    unit = -1,
    row: Pick<DropTarget, 'tab' | 'panes'> = {},
  ) => {
    const { left, right } = element.getBoundingClientRect();
    targets.push({ kind, unit, left, right, ...span(element), ...row });
  };
  const newTab = list.querySelector(':scope > .new-tab-row');
  if (newTab) {
    add(newTab.getAttribute('data-edge') === 'top' ? 'new-tab-top' : 'new-tab-bottom', newTab);
  }
  for (const element of list.querySelectorAll(BOOKMARKS)) {
    const divider = dragged === 'bookmark' && element.matches('.bm-divider');
    add(divider ? 'divider' : 'bookmarks', element);
  }
  for (const element of list.querySelector(':scope > .tab-rows')?.children ?? []) {
    const index = units.length;
    if (element.classList.contains('tab-group')) {
      const [head, ...members] = element.children;
      if (!head) continue;
      add('group-header', head, index);
      for (const member of members) {
        add('group-member', member, index, { tab: tabIdOf(member) });
      }
      const last = members[members.length - 1] ?? head;
      const first = Number(element.getAttribute('data-first-tab'));
      units.push({
        first,
        group: tabs?.find(({ id }) => id === first)?.group,
        top: span(head).top,
        bottom: span(last).bottom,
      });
      continue;
    }
    const tab = tabIdOf(element);
    if (element.matches('.split-row'))
      add('split', element, index, { tab, panes: Number(element.getAttribute('data-panes')) });
    else add(element.matches(DRAGGABLE_ROW) ? 'tab' : 'other', element, index, { tab });
    units.push({ first: tab, ...span(element) });
  }
  return { units, targets };
}

/**
 * The pointer is over the bookmark section or the divider under it, both in the
 * tab list `list`: a drop of `dragged` there is the section's
 * (use-bookmark-drag.ts). The divider's lower half is the list's for a bookmark.
 */
export function isOverBookmarks(
  list: Element,
  event: MouseEvent,
  dragged: SidebarDrag['kind'],
): boolean {
  return Array.from(list.querySelectorAll(BOOKMARKS)).some((part) => {
    if (!isOver(part, event)) return false;
    if (dragged !== 'bookmark' || !part.matches('.bm-divider')) return true;
    const { top, bottom } = span(part);
    return event.clientY < (top + bottom) / 2;
  });
}

/** The pointer is inside the list's part its scroll box (its parent) shows. */
export function insideList(list: Element, event: MouseEvent): boolean {
  return isOver(list, event) && (!list.parentElement || isOver(list.parentElement, event));
}

/**
 * The list as the source of a tab row's or a split row's drag (Mac
 * SidebarTabListViewController.swift:1748-1756) and as the target of one, of a
 * pinned cell's or of a bookmark row's (HTML5 drag and drop): the ref for the
 * list's element, where to draw the drop line in it (null for none), whether
 * that is a place in a tab group, the row that shows the place of a new pane
 * instead (null for none), and whether the drag is over the list (the New Tab row then sits in the list instead of sticking to its edge:
 * Mac SidebarTabListViewController.swift:6163-6176 calling :5155-5166 removes
 * the floating New Tab cell while a drag is over the list and puts it back when
 * the drag leaves or ends). Only the list's own drop acts, by one `tab_move`,
 * by one `tab_split` on the middle of a row (Mac :2705-2741) or, for a pinned
 * cell (Mac :461, :1515-1518), one `pin_unpin`, for a bookmark (Mac :1533-1537)
 * one `bm_to_tabs`: a web page that accepts the drag makes dragend say "move" as
 * well. The list is a region, not
 * a control: listeners, not React props.
 */
export function useTabDrag(
  client: ClientStore,
  items: readonly Tab[] | undefined,
): {
  readonly listRef: RefObject<HTMLDivElement | null>;
  readonly lineTop: number | null;
  readonly inGroup: boolean;
  readonly splitAt: SplitDrop | null;
  readonly over: boolean;
} {
  const listRef = useRef<HTMLDivElement>(null);
  /** What a drop does now: the line's slot, or the split a row shows. */
  const landing = useRef<DropSlot | SplitDrop | null>(null);
  const [lineTop, setLineTop] = useState<number | null>(null);
  const [inGroup, setInGroup] = useState(false);
  const [splitAt, setSplitAt] = useState<SplitDrop | null>(null);
  const [over, setOver] = useState(false);
  useEffect(
    () =>
      onSidebarDragEnd(() => {
        landing.current = null;
        setLineTop(null);
        setInGroup(false);
        setSplitAt(null);
        setOver(false);
      }),
    [],
  );
  useEffect(() => {
    const list = listRef.current;
    if (!list) return undefined;
    let pressedControl = false;
    // The line or the row's preview, never both.
    const show = (next: DropSlot | SplitDrop | null) => {
      landing.current = next;
      const pane = next && 'target' in next ? next : null;
      const slot = next && 'before' in next ? next : null;
      // 2 px high, centred on the edge between the two rows.
      setLineTop(slot ? slot.lineY - list.getBoundingClientRect().top - 1 : null);
      setInGroup(slot?.group !== undefined);
      // The same object while nothing changes: no new drawing for each update.
      setSplitAt((shown) =>
        shown?.target === pane?.target && shown?.slot === pane?.slot ? shown : pane,
      );
    };
    // Mac: a press on the row's close button is the button's own
    // (SideTabView.swift:58, an NSButton, :425), so it starts no drag.
    const onDown = (event: MouseEvent) => {
      pressedControl = event.target instanceof Element && event.target.closest('button') !== null;
    };
    const onStart = (event: DragEvent) => {
      const row = event.target;
      if (!(row instanceof Element) || !row.matches(DRAGGABLE_ROW)) return;
      if (pressedControl || !event.dataTransfer) {
        event.preventDefault();
        return;
      }
      const split = row.matches('.split-row');
      startSidebarDrag(event.dataTransfer, { kind: 'tab', id: tabIdOf(row), split });
    };
    // Of the bookmark rows only a single page becomes a tab: no folder (Mac
    // :2351-2358) and, for now, no split bookmark; the grid takes the same ones.
    const takes = (dragged: SidebarDrag) =>
      dragged.kind !== 'bookmark' || isPinnable(client.getState().bookmarks?.items, dragged.guid);
    const onOver = (event: DragEvent) => {
      const dragged = dragOf(event);
      if (!dragged || !event.dataTransfer) return;
      if (!takes(dragged)) {
        // The New Tab row makes way for it as for the others.
        setOver(true);
        return;
      }
      // Accepted everywhere over the list, also where nothing lands (no line;
      // the drop then does nothing). The browser answers each update with the
      // previous one's result, and a Wayland compositor decides the drop by
      // the last answer it got, with no further update while the pointer
      // rests: a refusal over the row's own place would cancel a drop on the
      // slot the next update reached.
      event.preventDefault();
      event.dataTransfer.dropEffect = 'move';
      setOver(true);
      const source = dragged.kind === 'tab' ? dragged.id : null;
      // Of what can be dragged here only a single tab's row joins a group.
      const joins = dragged.kind === 'tab' && !dragged.split;
      const layout = measure(list, dragged.kind, client.getState().tabs?.items);
      show(
        splitDrop(layout, event.clientX, event.clientY, source) ??
          dropSlot(layout, event.clientY, source, joins),
      );
    };
    // Fired between the list's own children too: only a point outside it
    // ends the line (a drag that leaves the page leaves at 0, 0).
    const onLeave = (event: DragEvent) => {
      if (sidebarDrag() && !insideList(list, event)) {
        show(null);
        setOver(false);
      }
    };
    const onDrop = (event: DragEvent) => {
      const dragged = dragOf(event);
      if (!dragged || !takes(dragged)) return;
      // The section's own drop, whichever of the two listeners runs first: this
      // one leaves the drag for it to end.
      if (isOverBookmarks(list, event, dragged.kind)) return;
      event.preventDefault();
      if (!landing.current) {
        endSidebarDrag();
        return;
      }
      if ('target' in landing.current) {
        const { target, slot } = landing.current;
        // Only a tab's row gets one (splitDrop).
        if (dragged.kind === 'tab')
          client.send({ type: 'tab_split', id: dragged.id, target, slot });
        endSidebarDrag('list');
        return;
      }
      const { before, group } = landing.current;
      if (dragged.kind === 'tab')
        client.send({ type: 'tab_move', id: dragged.id, before, ...(group && { group }) });
      else if (dragged.kind === 'pin')
        client.send({ type: 'pin_unpin', guid: dragged.guid, before });
      else client.send({ type: 'bm_to_tabs', guid: dragged.guid, before });
      endSidebarDrag('list');
    };
    const onEnd = () => {
      endSidebarDrag();
    };
    list.addEventListener('mousedown', onDown, true);
    list.addEventListener('dragstart', onStart);
    // Blink's update for an element the pointer has just come onto is a
    // dragenter alone: it is accepted as a dragover is (onOver).
    list.addEventListener('dragenter', onOver);
    list.addEventListener('dragover', onOver);
    list.addEventListener('dragleave', onLeave);
    list.addEventListener('drop', onDrop);
    list.addEventListener('dragend', onEnd);
    return () => {
      list.removeEventListener('mousedown', onDown, true);
      list.removeEventListener('dragstart', onStart);
      list.removeEventListener('dragenter', onOver);
      list.removeEventListener('dragover', onOver);
      list.removeEventListener('dragleave', onLeave);
      list.removeEventListener('drop', onDrop);
      list.removeEventListener('dragend', onEnd);
    };
  }, [client]);
  // A tab closed during its drag, or the split of a dragged split row ended:
  // the drag ends there, no dragend comes from an element that is gone.
  useEffect(() => {
    const dragged = sidebarDrag();
    if (dragged?.kind !== 'tab') return;
    const tab = items?.find(({ id }) => id === dragged.id);
    if (!tab || (dragged.split && tab.split === undefined)) endSidebarDrag();
  }, [items]);
  return { listRef, lineTop, inGroup, splitAt, over };
}
