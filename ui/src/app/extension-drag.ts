// Copyright 2026 Phinomenon Inc.
// Licensed under the Apache License, Version 2.0; see the LICENSE file.

/*
 * Where a dragged extension icon goes among the pinned ones (an HTML5 drag).
 */

import type { ExtensionItem } from '../bridge';
import { SHELF_CELL_HEIGHT, SHELF_SPACING, type ShelfLayout } from './extension-shelf-layout';

/**
 * The one type an extension's drag carries in its dataTransfer, with an empty
 * value: what is dragged stays in the page.
 */
export const EXTENSION_DRAG_TYPE = 'application/x-phi-extension';

/** The dragged icon goes right before `target`, or right after it. */
export interface ExtensionAnchor {
  readonly target: string;
  readonly after: boolean;
}

/**
 * An icon's button in the address row and in the web header, and what lies
 * between two (shell.css .extension-icons; Mac HeaderExtensionsView.swift:10-14).
 */
const BUTTON = 24;
export const ICON_STEP = BUTTON + 2;

/**
 * Which of `count` things in a line, each `size` long and `step` from the next,
 * has its middle nearest to `at`; the first of two as near.
 */
function nearestOf(count: number, size: number, step: number, at: number): number {
  const nearest = Math.ceil((at - size / 2) / step - 0.5);
  return Math.min(Math.max(nearest, 0), count - 1);
}

/**
 * The place at `x`, from the left end of the icons `shown`: the icon whose
 * middle is nearest, before or after it by the side `x` is on; past an end it
 * is that end's icon (Mac SideAddressBar.swift:989-997; the header's
 * HeaderExtensionsView.swift:565-574 gives the same order). Null without an icon.
 */
export function anchorAt(shown: readonly ExtensionItem[], x: number): ExtensionAnchor | null {
  const index = nearestOf(shown.length, BUTTON, ICON_STEP, x);
  const target = shown[index];
  return target ? { target: target.id, after: x >= index * ICON_STEP + BUTTON / 2 } : null;
}

/** How far above and below its rows the row above the pinned tabs still counts: half its gap. */
const SHELF_SLOP = SHELF_SPACING / 2;

/**
 * The place at (`x`, `y`), from the top left of the row above the pinned tabs,
 * whose icons `shown` stand as `layout` says: in the row of cells whose middle is
 * nearest the cell whose middle is nearest, before or after it by the side `x` is
 * on. Null above the rows, and below both them and `limit` (Mac
 * PinnedTabViewController.swift:1174-1198).
 */
export function shelfAnchorAt(
  shown: readonly ExtensionItem[],
  { columns, rows, cellWidth, height }: ShelfLayout,
  { x, y }: { readonly x: number; readonly y: number },
  limit = 0,
): ExtensionAnchor | null {
  if (y < -SHELF_SLOP || y > Math.max(height + SHELF_SLOP, limit)) return null;
  const row = nearestOf(rows, SHELF_CELL_HEIGHT, SHELF_CELL_HEIGHT + SHELF_SPACING, y);
  const cells = shown.slice(row * columns, (row + 1) * columns);
  const step = cellWidth + SHELF_SPACING;
  const column = nearestOf(cells.length, cellWidth, step, x);
  const target = cells[column];
  return target ? { target: target.id, after: x >= column * step + cellWidth / 2 } : null;
}

/**
 * Whether those pinned by policy are all at the end: no icon can be moved
 * otherwise (Mac ExtensionManager.swift:135-141).
 */
export function forcePinnedLast(pinned: readonly ExtensionItem[]): boolean {
  const first = pinned.findIndex((item) => item.force_pinned);
  return first < 0 || pinned.slice(first).every((item) => item.force_pinned);
}

/**
 * `pinned` with the extension `id` at `anchor`: `pinned` itself when that
 * changes nothing, null when it may not go there: the two and the result must
 * leave those pinned by policy at the end (Mac ExtensionManager.swift:92-127).
 */
export function extensionOrder(
  pinned: readonly ExtensionItem[],
  id: string,
  { target, after }: ExtensionAnchor,
): readonly ExtensionItem[] | null {
  const dragged = pinned.find((item) => item.id === id);
  const order = pinned.filter((item) => item !== dragged);
  const at = order.findIndex((item) => item.id === target);
  if (!dragged || dragged.force_pinned || !order[at] || order[at].force_pinned) return null;
  order.splice(after ? at + 1 : at, 0, dragged);
  if (!forcePinnedLast(order)) return null;
  return order.every((item, index) => item === pinned[index]) ? pinned : order;
}
