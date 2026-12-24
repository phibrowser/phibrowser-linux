// Copyright 2026 Phinomenon Inc.
// Licensed under the Apache License, Version 2.0; see the LICENSE file.

import { useEffect, useLayoutEffect, useMemo, useRef, useState, type RefObject } from 'react';
import type { ClientStore, PinnedCell } from '../bridge';
import { isPinnable, pinOrder, pinPlace, pinTarget } from './pin-drag';
import { pinnedLayout, type PinnedLayout } from './pinned-layout';
import {
  dragOf,
  endSidebarDrag,
  isOver,
  onSidebarDragEnd,
  sidebarDrag,
  startSidebarDrag,
  type SidebarDrag,
} from './sidebar-drag';

/**
 * How the cells make way. Mac animates each change with AppKit's own timing
 * (PinnedTabViewController.swift:888-955) and sets none; the Windows client's
 * reorder slide is 200 ms, ease in and out (phi_sidebar_drag_session.h:152-154).
 */
const SLIDE = { duration: 200, easing: 'ease-in-out' } as const;

export function reducedMotion(): boolean {
  return (
    typeof window.matchMedia === 'function' &&
    window.matchMedia('(prefers-reduced-motion: reduce)').matches
  );
}

/** What the grid shows for a drag, until the drag ends without a drop. */
interface Preview {
  /** The dragged cell; null: the empty slot a dragged tab or bookmark row would take. */
  readonly guid: string | null;
  readonly index: number;
  /**
   * After our own drop, in the grid, on the icons or of a cell in the tab list: the
   * slice it was dropped on; the next one ends the preview.
   */
  readonly dropped?: readonly PinnedCell[];
  /** The cell was dropped in the tab list: its slot stays empty. */
  readonly away?: true;
}

/** What the grid may take: anything dragged in the sidebar but a tab group. */
type Taken = Exclude<SidebarDrag, { readonly kind: 'group' }>;

/** How far above the extensions' icons a drop still counts (Mac PinnedTabViewController.swift:17). */
const ICONS_ABOVE = 5;

/**
 * The point of `event` is on the extensions' icons above the grid, `node`: beside
 * them and in the gap down to the grid too. Never where there are none.
 */
function isOnIcons(sidebar: Element, node: Element, event: MouseEvent): boolean {
  const icons = sidebar.querySelector('.extension-shelf')?.getBoundingClientRect();
  if (!icons) return false;
  // The grid has no box while nothing is pinned and its drop zone is closed: it
  // opens where the tab area begins.
  const grid = node.getBoundingClientRect();
  const end = grid.height > 0 ? grid : sidebar.querySelector('.tabs')?.getBoundingClientRect();
  const { clientX: x, clientY: y } = event;
  return (
    x >= icons.left &&
    x < icons.right &&
    y >= icons.top - ICONS_ABOVE &&
    y < (end?.top ?? icons.bottom)
  );
}

/**
 * Where a drop on the icons lands: the place the grid shows, `shown`. Without one a
 * row goes last of the `count` cells, a cell stays where it is (Mac
 * PinnedTabViewController.swift:1533-1539, :1463-1476, :1573-1592).
 */
function placeOnIcons(shown: number | null, isNew: boolean, count: number): number | null {
  return shown ?? (isNew ? count : null);
}

/** The grid's places in order: a cell, or null for the empty slot. */
type Places = readonly (PinnedCell | null)[];

/**
 * The grid as the source of a cell's drag and as the target of one, of a tab
 * row's or of a bookmark row's that isPinnable lets in (HTML5 drag and drop;
 * `region` is the element that takes it, its sidebar for a drop on the icons,
 * `width` what its layout is worked out for): the places in the order to show,
 * their layout, the cell whose slot is to be empty, and `tabDrag`: where a tab or
 * bookmark row's drag stands with the grid (over it, or dropped on it and not
 * answered by a slice yet). The other cells make way as the pointer passes over
 * them. A dragged cell leaving the grid keeps the order shown; a dragged row's
 * slot closes (Mac PinnedTabViewController.swift:1736-1753). Over the extensions'
 * icons above the grid both stay as they are, and a drop there is one in the
 * grid: Mac has the icons in the same view (:1764-1765). Only our own drop acts,
 * by one `pin_move`, `tab_pin` or `bm_pin`: a web page that accepts the drag
 * makes dragend say "move" as well. With no cell the place is always the first
 * and there is no slot: the drop zone is shown instead (use-empty-pin-zone.ts).
 */
export function usePinDrag(
  client: ClientStore,
  region: RefObject<HTMLElement | null>,
  items: readonly PinnedCell[],
  width: number,
): {
  readonly places: Places;
  readonly layout: PinnedLayout;
  readonly hidden: string | null;
  readonly tabDrag: 'over' | 'dropped' | null;
} {
  // Where the drag in progress would land, null before it was over a place.
  const place = useRef<number | null>(null);
  // The dragged cell until its dragend, and the frame that empties its slot.
  const source = useRef<{ readonly guid: string; readonly frame: number } | null>(null);
  const latest = useRef({ items, width });
  const [preview, setPreview] = useState<Preview | null>(null);
  const [emptied, setEmptied] = useState<string | null>(null);
  const previewing =
    preview !== null && (preview.dropped === undefined || preview.dropped === items);
  const places = useMemo<Places>(() => {
    if (!previewing || items.length === 0) return items;
    if (preview.guid !== null) return pinOrder(items, preview.guid, preview.index);
    return [...items.slice(0, preview.index), null, ...items.slice(preview.index)];
  }, [previewing, preview, items]);
  const layout = useMemo(() => pinnedLayout(width, places.length), [width, places.length]);

  useLayoutEffect(() => {
    if (items.length === 0 && latest.current.items.length > 0) {
      // The last cell left, and the grid's box with it: no dragleave tells
      // that the pointer is no longer over it.
      place.current = null;
      setPreview(null);
    }
    latest.current = { items, width };
    // The dragged cell left the grid (unpinned elsewhere): the drag ends there;
    // no dragend comes from an element that is gone.
    const cell = source.current;
    if (cell && !items.some((item) => item.guid === cell.guid)) {
      cancelAnimationFrame(cell.frame);
      source.current = null;
      setEmptied(null);
      endSidebarDrag();
    }
  }, [items, width]);

  useEffect(
    () =>
      onSidebarDragEnd((dragged, by) => {
        const index = place.current;
        place.current = null;
        if (by === 'grid') return; // onDrop set what is shown.
        if (by === undefined || dragged.kind !== 'pin') {
          setPreview(null);
          return;
        }
        const { guid } = dragged;
        const dropped = latest.current.items;
        const own = dropped.findIndex((item) => item.guid === guid);
        setPreview({ guid, index: index ?? own, dropped, away: true });
      }),
    [],
  );

  useEffect(() => {
    const node = region.current;
    if (!node) return undefined;
    // The icons are the grid's sibling: their events, and a drag that leaves them,
    // are heard here.
    const sidebar = node.closest<HTMLElement>('.sidebar') ?? node;
    const onStart = (event: DragEvent) => {
      const cell = event.target instanceof Element ? event.target.closest('.pin-cell') : null;
      const guid = cell?.getAttribute('data-guid');
      if (!guid || !event.dataTransfer) return;
      startSidebarDrag(event.dataTransfer, { kind: 'pin', guid });
      setPreview(null);
      // After the drag image was taken (Mac :1379-1386).
      const frame = requestAnimationFrame(() => {
        setEmptied(guid);
      });
      source.current = { guid, frame };
    };
    // The grid's part of a drag: null for a bookmark row it does not take and a
    // tab group (Mac :28, :389). A split row is one tab here and becomes one cell
    // (Mac :1612-1620).
    const taken = (dragged: SidebarDrag | null): Taken | null =>
      !dragged ||
      dragged.kind === 'group' ||
      (dragged.kind === 'bookmark' && !isPinnable(client.getState().bookmarks?.items, dragged.guid))
        ? null
        : dragged;
    const onOver = (event: DragEvent) => {
      const dragged = taken(dragOf(event));
      if (!dragged || !event.dataTransfer) return;
      event.preventDefault();
      event.dataTransfer.dropEffect = 'move';
      const now = latest.current;
      const isNew = dragged.kind !== 'pin';
      if (isNew && now.items.length === 0) {
        if (place.current !== null) return;
        place.current = 0;
        setPreview({ guid: null, index: 0 });
        return;
      }
      const box = node.querySelector('.pin-grid')?.getBoundingClientRect();
      if (!box) return;
      // The places shown: a dragged row's slot is one more than the cells.
      const count = now.items.length + (isNew && place.current !== null ? 1 : 0);
      const target = pinTarget(
        pinnedLayout(now.width, count),
        count,
        event.clientX - box.left,
        event.clientY - box.top,
      );
      const end = isNew ? now.items.length : count - 1;
      // A row that was over no place yet goes to the end (Mac sends a drop it
      // cannot place there, PinnedTabViewController.swift:1463-1476).
      const index = target === 'end' ? end : (target ?? place.current ?? (isNew ? end : null));
      if (index === null || index === place.current) return;
      place.current = index;
      setPreview({ guid: isNew ? null : dragged.guid, index });
    };
    // Closes a row's slot once the pointer is off the grid and the icons. A dragleave
    // is fired between the elements of the sidebar too.
    const closeOffGrid = (event: DragEvent) => {
      const dragged = sidebarDrag();
      if (!dragged || dragged.kind === 'pin' || place.current === null) return;
      if (isOver(node, event)) return;
      // The drop zone of an empty grid is lit only under the pointer (Mac :1916-1920).
      if (latest.current.items.length > 0 && isOnIcons(sidebar, node, event)) return;
      place.current = null;
      setPreview(null);
    };
    const onSidebarOver = (event: DragEvent) => {
      if (event.target instanceof Node && node.contains(event.target)) return; // onOver's.
      // No dragleave tells that the pointer went on within the sidebar's own gaps.
      closeOffGrid(event);
      if (!taken(dragOf(event)) || !event.dataTransfer || !isOnIcons(sidebar, node, event)) return;
      event.preventDefault();
      event.dataTransfer.dropEffect = 'move';
    };
    const drop = (event: DragEvent, dragged: Taken, index: number | null) => {
      event.preventDefault();
      const from = latest.current.items;
      if (index === null) {
        setPreview(null);
      } else if (dragged.kind !== 'pin') {
        const before = from[index]?.guid ?? '';
        client.send(
          dragged.kind === 'tab'
            ? { type: 'tab_pin', id: dragged.id, before_guid: before }
            : { type: 'bm_pin', guid: dragged.guid, before_guid: before },
        );
        setPreview({ guid: null, index, dropped: from });
      } else {
        const { guid } = dragged;
        const order = pinOrder(from, guid, index);
        if (order === from) {
          setPreview(null);
        } else {
          const next = order[order.findIndex((item) => item.guid === guid) + 1];
          client.send({ type: 'pin_move', guid, before_guid: next?.guid ?? '' });
          setPreview({ guid, index, dropped: from });
        }
      }
      endSidebarDrag('grid');
    };
    const onDrop = (event: DragEvent) => {
      const dragged = taken(dragOf(event));
      if (dragged) drop(event, dragged, place.current);
    };
    const onSidebarDrop = (event: DragEvent) => {
      const dragged = taken(dragOf(event));
      if (!dragged || !isOnIcons(sidebar, node, event)) return;
      const count = latest.current.items.length;
      drop(event, dragged, placeOnIcons(place.current, dragged.kind !== 'pin', count));
    };
    const stopHiding = () => {
      if (source.current) cancelAnimationFrame(source.current.frame);
      source.current = null;
    };
    const onEnd = () => {
      stopHiding();
      setEmptied(null);
      endSidebarDrag();
    };
    node.addEventListener('dragstart', onStart);
    // Blink's update for an element that comes under the pointer (as the cells
    // make way, or by a quick move) is a dragenter alone, and on Wayland nothing
    // follows while the pointer rests.
    node.addEventListener('dragenter', onOver);
    node.addEventListener('dragover', onOver);
    node.addEventListener('drop', onDrop);
    node.addEventListener('dragend', onEnd);
    sidebar.addEventListener('dragenter', onSidebarOver);
    sidebar.addEventListener('dragover', onSidebarOver);
    sidebar.addEventListener('dragleave', closeOffGrid);
    sidebar.addEventListener('drop', onSidebarDrop);
    return () => {
      stopHiding();
      node.removeEventListener('dragstart', onStart);
      node.removeEventListener('dragenter', onOver);
      node.removeEventListener('dragover', onOver);
      node.removeEventListener('drop', onDrop);
      node.removeEventListener('dragend', onEnd);
      sidebar.removeEventListener('dragenter', onSidebarOver);
      sidebar.removeEventListener('dragover', onSidebarOver);
      sidebar.removeEventListener('dragleave', closeOffGrid);
      sidebar.removeEventListener('drop', onSidebarDrop);
    };
  }, [client, region]);

  // The cells slide from the places they had, by the layout: a box read now
  // could be in the middle of an earlier slide.
  const before = useRef({ places, layout, previewing });
  useLayoutEffect(() => {
    const was = before.current;
    before.current = { places, layout, previewing };
    if (was.places === places || !(was.previewing || previewing) || reducedMotion()) return;
    for (const cell of region.current?.querySelectorAll<HTMLElement>('.pin-cell') ?? []) {
      const isCell = (item: PinnedCell | null) => item?.guid === cell.dataset['guid'];
      const old = was.places.findIndex(isCell);
      if (old < 0 || typeof cell.animate !== 'function') continue;
      const from = pinPlace(was.layout, old);
      const to = pinPlace(layout, places.findIndex(isCell));
      if (from.x === to.x && from.y === to.y) continue;
      const offset = `translate(${String(from.x - to.x)}px, ${String(from.y - to.y)}px)`;
      cell.animate([{ transform: offset }, { transform: 'none' }], SLIDE);
    }
  }, [region, places, layout, previewing]);

  const tabDrag =
    !previewing || preview.guid !== null
      ? null
      : preview.dropped === undefined
        ? 'over'
        : 'dropped';
  return { places, layout, hidden: previewing && preview.away ? preview.guid : emptied, tabDrag };
}
