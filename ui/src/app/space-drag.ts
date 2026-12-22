// Copyright 2026 Phinomenon Inc.
// Licensed under the Apache License, Version 2.0; see the LICENSE file.

/*
 * Where a pip dragged in the Space strip goes (an HTML5 drag). Worked out from
 * the row's slots, not from the pips' boxes, which move while the pips make
 * way.
 */

import type { SpaceItem } from '../bridge';
import { ITEM, STEP } from './strip-scroll';

/**
 * The one type a Space's drag carries in its dataTransfer, with an empty
 * value: what is dragged stays in the page.
 */
export const SPACE_DRAG_TYPE = 'application/x-phi-space';

/** The part of the row that shows: its left edge in the page, its width and how far it is scrolled. */
export interface StripView {
  readonly left: number;
  readonly width: number;
  readonly scrollLeft: number;
}

/**
 * A Space that can change places: a stored or an Incognito one (Mac
 * SpaceManager.swift:7591-7614). The agent Spaces come after them.
 */
export function isMovable(space: SpaceItem): boolean {
  return space.kind !== 'agent';
}

/**
 * The index of the pip at `x` (in the page) in a row of `count`, whole or
 * peeking past an end of the viewport; null in a gap or outside (Mac
 * SpacesStripRowView.swift:756-761).
 */
export function pipAt(view: StripView, count: number, x: number): number | null {
  const inView = x - view.left;
  if (inView < 0 || inView >= view.width) return null;
  const inRow = inView + view.scrollLeft;
  const index = Math.floor(inRow / STEP);
  return index < count && inRow - index * STEP < ITEM ? index : null;
}

/**
 * The first and the last index that shows whole: only such a pip can be
 * dragged (Mac SpacesStripView.swift:366-372). Half a pixel is a rounded width
 * or scroll position, no cut.
 */
export function wholePips(view: Omit<StripView, 'left'>): {
  readonly first: number;
  readonly last: number;
} {
  return {
    first: Math.max(0, Math.ceil((view.scrollLeft - 0.5) / STEP)),
    last: Math.floor((view.scrollLeft + view.width + 0.5 - ITEM) / STEP),
  };
}

/**
 * `items` with the Space `id` at `index` (at most the last place before the
 * agent Spaces) and those between shifted by one (Mac
 * SpacesStripView.swift:295-301); `items` itself when that changes nothing.
 */
export function spaceOrder(
  items: readonly SpaceItem[],
  id: string,
  index: number,
): readonly SpaceItem[] {
  const from = items.findIndex((item) => item.id === id);
  const source = items[from];
  const to = Math.min(index, items.filter(isMovable).length - 1);
  if (!source || to === from) return items;
  const order = items.filter((item) => item !== source);
  order.splice(to, 0, source);
  return order;
}

/** The id of the Space after `id` in `order`, "" when none but an agent one follows. */
export function movableAfter(order: readonly SpaceItem[], id: string): string {
  const next = order[order.findIndex((item) => item.id === id) + 1];
  return next && isMovable(next) ? next.id : '';
}
