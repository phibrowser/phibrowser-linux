// Copyright 2026 Phinomenon Inc.
// Licensed under the Apache License, Version 2.0; see the LICENSE file.

/*
 * Where a dragged extension icon goes among the pinned ones (an HTML5 drag).
 */

import type { ExtensionItem } from '../bridge';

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
 * The place at `x`, from the left end of the icons `shown`: the icon whose
 * middle is nearest, before or after it by the side `x` is on; past an end it
 * is that end's icon (Mac SideAddressBar.swift:989-997; the header's
 * HeaderExtensionsView.swift:565-574 gives the same order). Null without an icon.
 */
export function anchorAt(shown: readonly ExtensionItem[], x: number): ExtensionAnchor | null {
  const nearest = Math.ceil((x - BUTTON / 2) / ICON_STEP - 0.5);
  const index = Math.min(Math.max(nearest, 0), shown.length - 1);
  const target = shown[index];
  return target ? { target: target.id, after: x >= index * ICON_STEP + BUTTON / 2 } : null;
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
