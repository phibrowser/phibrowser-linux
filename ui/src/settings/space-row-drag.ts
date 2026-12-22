// Copyright 2026 Phinomenon Inc.
// Licensed under the Apache License, Version 2.0; see the LICENSE file.

/*
 * Where a row dragged in the Spaces pane's list goes (an HTML5 drag). Worked
 * out from the rows' layout as it was when the drag began, not from their
 * boxes, which move while the rows make way.
 */

/**
 * The one type a row's drag carries in its dataTransfer, with an empty value:
 * what is dragged stays in the page. A file, a link or a text carries another
 * one and is none of the list's.
 */
export const SPACE_ROW_DRAG_TYPE = 'application/x-phi-settings-space';

/** The rows, all of one height, from the top left of the list's content. */
export interface RowLayout {
  readonly left: number;
  readonly right: number;
  readonly top: number;
  readonly height: number;
}

/** The index of the row at `x`, `y` in a list of `count`; null for none there. */
export function rowAt(layout: RowLayout, count: number, x: number, y: number): number | null {
  if (x < layout.left || x >= layout.right || y < layout.top) return null;
  const index = Math.floor((y - layout.top) / layout.height);
  return index < count ? index : null;
}

/**
 * `spaces` with the Space `id` at `index` (at most the last place) and the
 * ones between shifted by one (Mac SpacesStripView.swift:188-199); `spaces`
 * itself when that changes nothing.
 */
export function shownOrder<T extends { readonly id: string }>(
  spaces: readonly T[],
  id: string,
  index: number,
): readonly T[] {
  const from = spaces.findIndex((space) => space.id === id);
  const to = Math.min(index, spaces.length - 1);
  const moved = spaces[from];
  if (!moved || from === to) return spaces;
  const order = spaces.filter((space) => space !== moved);
  order.splice(to, 0, moved);
  return order;
}
