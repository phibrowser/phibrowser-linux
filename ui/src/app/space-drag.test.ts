// Copyright 2026 Phinomenon Inc.
// Licensed under the Apache License, Version 2.0; see the LICENSE file.

import { describe, expect, it } from 'vitest';
import type { SpaceItem } from '../bridge';
import { movableAfter, pipAt, spaceOrder, wholePips } from './space-drag';

/** A stored Space per capital, an Incognito one for "i", an agent's for "g". */
const spaces = (ids: string): SpaceItem[] =>
  Array.from(ids, (id) => ({
    id,
    name: id,
    color: '',
    icon: '',
    theme: '',
    profile: '',
    profile_id: 'Default',
    ...(id === 'i' ? { kind: 'incognito' } : id === 'g' ? { kind: 'agent' } : {}),
  }));
const ids = (items: readonly SpaceItem[]) => items.map((item) => item.id).join('');

// Pips 24 wide, 4 apart; the strip starts at 8 in the page.
const VIEW = { left: 8, width: 100, scrollLeft: 0 };

describe('the pip under the pointer', () => {
  it.each([
    ['the first pip, its left edge', 8, 0],
    ['the first pip, its last pixel', 31.9, 0],
    ['the gap after it', 32, null],
    ['the end of that gap', 35.9, null],
    ['the second pip', 36, 1],
    ['the third pip', 76, 2],
    ['a pip that peeks at the end', 95, 3],
    ['past the viewport, where that pip goes on', 108, null],
    ['before the viewport', 7.9, null],
  ])('%s', (_what, x, index) => {
    expect(pipAt(VIEW, 5, x)).toBe(index);
  });

  it('counts from the scrolled row, a pip that peeks at the start too', () => {
    const view = { ...VIEW, scrollLeft: 38 };
    // The second pip shows its last 14.
    expect(pipAt(view, 9, 8)).toBe(1);
    expect(pipAt(view, 9, 21.9)).toBe(1);
    expect(pipAt(view, 9, 22)).toBeNull();
    expect(pipAt(view, 9, 26)).toBe(2);
    expect(pipAt(view, 9, 7)).toBeNull();
  });

  it('is none past the last pip', () => {
    expect(pipAt(VIEW, 2, 59)).toBe(1);
    expect(pipAt(VIEW, 2, 70)).toBeNull();
    expect(pipAt(VIEW, 0, 10)).toBeNull();
  });
});

describe('the pips wholly in the viewport', () => {
  it.each([
    [0, 0, 2],
    [8, 1, 3],
    [28, 1, 3],
    // Between two pixels.
    [28.3, 1, 3],
    [35.7, 2, 4],
  ])('scrolled by %d are %i to %i', (scrollLeft, first, last) => {
    expect(wholePips({ ...VIEW, scrollLeft })).toEqual({ first, last });
  });

  it('are none in a strip without a width', () => {
    const { first, last } = wholePips({ width: 0, scrollLeft: 0 });
    expect(last).toBeLessThan(first);
  });
});

describe('the order shown', () => {
  it.each([
    ['ABCD', 'A', 2, 'BCAD'],
    ['ABCD', 'D', 0, 'DABC'],
    ['ABCD', 'B', 3, 'ACDB'],
    ['ABCD', 'B', 9, 'ACDB'],
    // An Incognito Space moves and is passed; an agent one is not.
    ['ABig', 'i', 0, 'iABg'],
    ['iABg', 'A', 0, 'AiBg'],
    ['ABig', 'A', 3, 'BiAg'],
    ['ABigg', 'i', 9, 'ABigg'],
  ])('%s with %s at %i is %s', (items, id, index, order) => {
    expect(ids(spaceOrder(spaces(items), id, index))).toBe(order);
  });

  it('is the same list when nothing changes', () => {
    const items = spaces('ABCig');
    expect(spaceOrder(items, 'B', 1)).toBe(items);
    expect(spaceOrder(items, 'i', 4)).toBe(items);
    expect(spaceOrder(items, 'X', 1)).toBe(items);
  });
});

describe('the Space a move goes before', () => {
  it('is the next one, an Incognito one too, "" when none or an agent one follows', () => {
    expect(movableAfter(spaces('CABD'), 'C')).toBe('A');
    expect(movableAfter(spaces('ABD'), 'D')).toBe('');
    expect(movableAfter(spaces('AiBg'), 'A')).toBe('i');
    expect(movableAfter(spaces('AiBg'), 'i')).toBe('B');
    expect(movableAfter(spaces('AiBg'), 'B')).toBe('');
  });
});
