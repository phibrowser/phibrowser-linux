// Copyright 2026 Phinomenon Inc.
// Licensed under the Apache License, Version 2.0; see the LICENSE file.

/*
 * The Space strip's row: pips on a fixed grid and a window of whole pips that
 * slides along them. `width` is the room for the pips, without the "+" or
 * "..." beside them (Mac SpacesStripRowLayout.swift:93).
 */

/** One item and its gap (Mac SpacesStripRowLayout.swift:13-16: 24 wide, 4 apart). */
export const ITEM = 24;
export const GAP = 4;
export const STEP = ITEM + GAP;
/** Half a pip and the gap: what shows of the pip beside the window, and how wide it fades (:17-19). */
const PEEK = ITEM / 2 + GAP;

function pipRowWidth(count: number): number {
  return Math.max(0, count * STEP - GAP);
}

/**
 * How many of `count` pips show whole. A row that does not fit keeps the room
 * of both peeks wherever its window is, so the number stays the same while it
 * slides (Mac SpacesStripRowLayout.swift:31-41).
 */
export function visiblePipCount(count: number, width: number): number {
  if (pipRowWidth(count) <= width) return count;
  const whole = Math.floor((width - 2 * PEEK + GAP) / STEP);
  return Math.min(Math.max(whole, 1), count - 1);
}

/** The furthest start of a window. */
function lastStart(count: number, width: number): number {
  return count - visiblePipCount(count, width);
}

/**
 * The start of the window that shows pip `index` whole: the one it has, or the
 * nearest that does (Mac SpacesStripRowLayout.swift:43-61).
 */
export function startRevealing(index: number, start: number, count: number, width: number): number {
  const last = lastStart(count, width);
  if (last === 0) return 0;
  return Math.max(Math.min(start, last, index), index - visiblePipCount(count, width) + 1);
}

/** The start of the window `steps` pips on, at most at an end (Mac SpacesStripRowView.swift:852-859). */
export function stepStart(start: number, steps: number, count: number, width: number): number {
  const last = lastStart(count, width);
  return Math.min(Math.max(Math.min(start, last) + steps, 0), last);
}

/** What the strip shows of its row. */
export interface StripWindow {
  /** How far the row is scrolled. */
  readonly offset: number;
  /** How wide the ends fade, 0 where nothing is hidden. */
  readonly fadeStart: number;
  readonly fadeEnd: number;
  /** The pips do not fit: "..." takes the place of "+". */
  readonly overflow: boolean;
  /** The pips that show whole; `last` is before `first` when there is none. */
  readonly first: number;
  readonly last: number;
}

/** The window from pip `start`, or from the last start there is (Mac SpacesStripRowLayout.swift:86-119). */
export function stripWindow(count: number, width: number, start: number): StripWindow {
  const visible = visiblePipCount(count, width);
  const first = Math.min(start, count - visible);
  const peek = first > 0 ? PEEK : 0;
  const more = first + visible < count;
  return {
    offset: first * STEP - peek,
    fadeStart: peek,
    fadeEnd: more ? Math.max(0, width - peek - pipRowWidth(visible)) : 0,
    overflow: visible < count,
    first,
    last: first + visible - 1,
  };
}
