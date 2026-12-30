// Copyright 2026 Phinomenon Inc. All rights reserved.
// Licensed under the Apache License, Version 2.0; see the LICENSE file.

import { describe, expect, it } from 'vitest';
import { bottomSpaceLayout } from './bottom-space-layout';

describe('bottom Space layout', () => {
  // Mac: SidebarSpacePaginationTests.swift:12-17,96-99.
  it('shows icons only when every Space fits between the two insets', () => {
    expect(bottomSpaceLayout(10, 260)).toMatchObject({ viewportWidth: 240, mode: 'icons' });
    expect(bottomSpaceLayout(10, 259).mode).toBe('dots');
    expect(bottomSpaceLayout(11, 260).mode).toBe('dots');
  });

  // Mac: SidebarSpacePaginationTests.swift:19-29,63-70.
  it('centers whole icon slots and sizes their backgrounds to fit', () => {
    const row = bottomSpaceLayout(10, 305);
    expect(row.slotWidth).toBe(28);
    expect(row.center(0)).toBe(16.5);
    expect(row.center(9)).toBe(268.5);
    expect(bottomSpaceLayout(10, 260).background).toEqual({ width: 22, height: 22 });
    const wide = bottomSpaceLayout(3, 400);
    expect(wide.slotWidth).toBe(32);
    expect(wide.center(1)).toBe(190);
    expect(wide.background).toEqual({ width: 30, height: 26 });
  });

  // Mac: SidebarSpacePaginationTests.swift:37-61.
  it('reserves room at both ends and scrolls only at the minimum dot spacing', () => {
    const dots = bottomSpaceLayout(4, 100);
    expect(dots.slotWidth).toBe(22);
    expect(dots.step).toBeCloseTo(19.333333, 5);
    expect(dots.center(0)).toBe(11);
    expect(dots.center(3)).toBe(69);
    expect(dots.maxOffset).toBe(0);
    expect(bottomSpaceLayout(20, 100)).toMatchObject({ step: 14, maxOffset: 208 });
    expect(bottomSpaceLayout(10, 250)).toMatchObject({ step: 23, maxOffset: 0 });
    expect(bottomSpaceLayout(10, 259).center(9)).toBeCloseTo(227.05);
  });

  // Mac: SidebarSpacePaginationTests.swift:31-35, SpaceSwipeTransitionTests.swift:814-844.
  it('moves the expanded icon to the hovered dot without moving either center', () => {
    const dots = bottomSpaceLayout(4, 100);
    expect(dots.expandedIndex(2, null)).toBe(2);
    expect(dots.expandedIndex(2, 0)).toBe(0);
    expect(dots.center(0)).toBe(11);
    expect(dots.center(2)).toBeCloseTo(49.666667, 5);
    expect(dots.expandedIndex(2, null)).toBe(2);
    expect(dots.expandedIndex(null, null)).toBeNull();
    expect(dots.background).toBeNull();
    expect(bottomSpaceLayout(4, 116).expandedIndex(2, 0)).toBeNull();
  });

  // Mac: SidebarSpacesStripFooter.swift:362-367,415-426,496-509.
  it('clamps old offsets after resizing or removing Spaces and fades only hidden ends', () => {
    const end = bottomSpaceLayout(20, 100, 300);
    expect(end.offset).toBe(208);
    expect(end.center(19)).toBe(69);
    expect(end.fadeStart).toBe(16);
    expect(end.fadeEnd).toBe(0);
    expect(bottomSpaceLayout(20, 100, -5)).toMatchObject({ offset: 0, fadeStart: 0, fadeEnd: 16 });
    expect(bottomSpaceLayout(20, 260, 208).offset).toBe(48);
    expect(bottomSpaceLayout(6, 100, 208).offset).toBe(12);
    expect(bottomSpaceLayout(4, 100, 208).offset).toBe(0);
    expect(bottomSpaceLayout(4, 116, 208)).toMatchObject({ offset: 0, fadeStart: 0, fadeEnd: 0 });
    expect(bottomSpaceLayout(6, 40, 0.5)).toMatchObject({ fadeStart: 0, fadeEnd: 10 });
  });

  // Mac: SidebarSpacePagination.swift:89-96, SidebarSpacePaginationTests.swift:63-80.
  it('uses the nearest scrolled center for clicks and drags, giving ties to the right', () => {
    const row = bottomSpaceLayout(20, 100, 28);
    expect(row.center(2)).toBe(11);
    expect(row.center(3)).toBe(25);
    expect(row.indexAt(17.9)).toBe(2);
    expect(row.indexAt(18)).toBe(3);
    expect(row.indexAt(-0.1)).toBeNull();
    expect(row.indexAt(80)).toBeNull();
    expect(bottomSpaceLayout(20, 100).indexAt(0)).toBe(0);
    expect(bottomSpaceLayout(20, 100, 208).indexAt(79.9)).toBe(19);
    const clipped = bottomSpaceLayout(20, 100, 14.5);
    expect(clipped.indexAt(0)).toBe(0);
    expect(clipped.indexAt(3.5)).toBe(1);
    const icons = bottomSpaceLayout(3, 400);
    expect(icons.indexAt(141.9)).toBeNull();
    expect(icons.indexAt(142)).toBe(0);
    expect(icons.indexAt(174)).toBe(1);
    expect(icons.indexAt(238)).toBeNull();
    expect(bottomSpaceLayout(0, 100).indexAt(40)).toBeNull();
  });

  // Mac: SidebarSpacePaginationTests.swift:82-94, SidebarSpacePagination.swift:98-104.
  it('reveals the full icon with the least movement and leaves visible icons in place', () => {
    expect(bottomSpaceLayout(20, 260, 0, 15).offset).toBe(0);
    const revealed = bottomSpaceLayout(20, 260, 0, 16);
    expect(revealed.offset).toBe(6);
    expect(revealed.center(16)).toBe(229);
    expect(bottomSpaceLayout(20, 260, 6, 8).offset).toBe(6);
    expect(bottomSpaceLayout(20, 260, 6, 0).offset).toBe(0);
    expect(bottomSpaceLayout(20, 260, 48, 3).offset).toBe(42);
    expect(bottomSpaceLayout(20, 260, 48, -1).offset).toBe(48);
    expect(bottomSpaceLayout(20, 260, 12, 20).offset).toBe(12);
    expect(bottomSpaceLayout(20, 100, 0, 19).offset).toBe(208);
  });

  // Mac: SidebarSpacePagination.swift:28-30,38-40,75-81,90-93.
  it.each([NaN, Infinity, -Infinity, -1, 15, 20])(
    'keeps geometry finite and rejects hits at an unusable row width of %s',
    (width) => {
      const empty = bottomSpaceLayout(0, width, 30);
      expect(empty).toMatchObject({ viewportWidth: 0, offset: 0, maxOffset: 0, slotWidth: 32 });
      expect(empty.indexAt(0)).toBeNull();
      const single = bottomSpaceLayout(1, width, 30, 0);
      expect(single.viewportWidth).toBe(0);
      expect(single.center(0)).toBe(11);
      expect(single.indexAt(0)).toBeNull();
    },
  );

  // Mac: SidebarSpacePagination.swift:62-104. A very narrow viewport clips the icon.
  it('keeps a single slot centered when possible and clips to the viewport otherwise', () => {
    const single = bottomSpaceLayout(1, 100);
    expect(single.center(0)).toBe(40);
    expect(single.indexAt(40)).toBe(0);
    const narrow = bottomSpaceLayout(2, 21, 0, 1);
    expect(narrow.offset).toBe(14);
    expect(narrow.indexAt(0)).toBe(0);
    expect(narrow.indexAt(1)).toBeNull();
  });

  // Mac: SidebarSpacePagination.swift:89-95. The dots here are 23.9 apart.
  it('keeps fractional midpoints on the right side of the hit boundary', () => {
    const row = bottomSpaceLayout(10, 259);
    expect(row.indexAt(47.7999)).toBe(1);
    expect(row.indexAt(47.8)).toBe(2);
    expect(row.indexAt(119.5)).toBe(5);
    expect(row.indexAt(215.1)).toBe(9);
  });

  // Mac: SidebarSpacePagination.swift:89-95. Adjacent doubles around the
  // midpoint distinguish an exact tie from either side without a tolerance.
  it('splits the middle pair exactly at the center of a 200 pixel viewport', () => {
    const row = bottomSpaceLayout(12, 220);
    expect(row.indexAt(99.99999999999999)).toBe(5);
    expect(row.indexAt(100)).toBe(6);
    expect(row.indexAt(100.00000000000001)).toBe(6);
  });
});
