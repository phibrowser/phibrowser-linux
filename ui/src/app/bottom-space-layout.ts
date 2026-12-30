// Copyright 2026 Phinomenon Inc. All rights reserved.
// Licensed under the Apache License, Version 2.0; see the LICENSE file.

// Mac: SidebarSpacePagination.swift:22-35.
const edgeInset = 10;

/**
 * Pass the full row width. Centers and hit coordinates start at the inset viewport.
 * Request a reveal on selection or resize, never on hover or wheel scroll.
 */
export function bottomSpaceLayout(
  count: number,
  rowWidth: number,
  currentOffset = 0,
  revealIndex: number | null = null,
) {
  const viewportWidth = Number.isFinite(rowWidth) ? Math.max(0, rowWidth - 2 * edgeInset) : 0;
  const mode = count * 24 <= viewportWidth ? 'icons' : 'dots';
  // Mac: SidebarSpacePagination.swift:37-47,62-86. A dot needs room for
  // its expanded icon at either end, even when adjacent slots overlap.
  const share = count > 0 ? viewportWidth / count : 32;
  const slotWidth = mode === 'icons' ? Math.min(32, Math.floor(share)) : Math.max(22, share);
  const gaps = count - 1;
  const contentWidth =
    mode === 'icons' ? count * slotWidth : Math.max(viewportWidth, slotWidth + gaps * 14);
  const step = gaps > 0 ? (contentWidth - slotWidth) / gaps : slotWidth;
  const leading = Math.max(0, (viewportWidth - contentWidth) / 2);
  const maxOffset = Math.max(0, contentWidth - viewportWidth);
  // Compute centers and half-index boundaries from the full span, dividing
  // last so a rounded step cannot move a pointer across the midpoint.
  function contentCenter(index: number): number {
    if (mode === 'icons') return leading + (index + 0.5) * slotWidth;
    if (share >= 22) return ((index + 0.5) * viewportWidth) / count;
    const span = contentWidth - slotWidth;
    return slotWidth / 2 + (gaps > 0 ? (index * span) / gaps : 0);
  }

  // Mac: SidebarSpacePagination.swift:98-104.
  let target = currentOffset;
  if (revealIndex !== null && revealIndex >= 0 && revealIndex < count) {
    const start = contentCenter(revealIndex) - slotWidth / 2;
    target = Math.min(start, Math.max(target, start + slotWidth - viewportWidth));
  }
  const offset = Math.min(maxOffset, Math.max(0, target));
  const center = (index: number) => contentCenter(index) - offset;

  // Mac: SidebarSpacePagination.swift:89-96. Clicks and drags use viewport x.
  function indexAt(x: number): number | null {
    if (!(x >= 0 && x < viewportWidth)) return null;
    if (x < leading || x >= leading + contentWidth) return null;
    const before = Math.floor((x - center(0)) / step);
    if (before < 0) return 0;
    if (before >= gaps) return gaps;
    return x < center(before + 0.5) ? before : before + 1;
  }

  const width = slotWidth - 2;
  const background = mode === 'icons' ? { width, height: Math.min(26, width) } : null;
  // Mac: SidebarSpacesStripFooter.swift:371-373,400-409.
  const expandedIndex = (active: number | null, hovered: number | null) =>
    mode === 'dots' ? (hovered ?? active) : null;
  // Mac: SidebarSpacesStripFooter.swift:63,415-426.
  const fade = Math.min(16, viewportWidth / 2);
  return {
    viewportWidth,
    mode,
    slotWidth,
    step,
    maxOffset,
    offset,
    fadeStart: offset > 0.5 ? fade : 0,
    fadeEnd: offset < maxOffset - 0.5 ? fade : 0,
    center,
    indexAt,
    background,
    expandedIndex,
  };
}
