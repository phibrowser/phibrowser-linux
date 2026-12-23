// Copyright 2026 Phinomenon Inc.
// Licensed under the Apache License, Version 2.0; see the LICENSE file.

// The Space strip's window of whole pips, with the numbers of Mac's
// SpacesStripRowLayoutTests.swift:73-152 (its row widths less the 28 of the
// trailing slot).
import { describe, expect, it } from 'vitest';
import { startRevealing, stepStart, stripWindow, visiblePipCount } from './strip-scroll';

describe('how many pips show whole', () => {
  it.each([
    [7, 192, 7],
    [8, 192, 5],
    [17, 192, 5],
    [7, 196, 7],
    [8, 196, 6],
    [43, 196, 6],
    [5, 40, 1],
    [0, 196, 0],
  ])('of %i in %i are %i', (count, width, visible) => {
    expect(visiblePipCount(count, width)).toBe(visible);
  });
});

describe('the window', () => {
  it('is the whole row while every pip fits', () => {
    expect(stripWindow(7, 192, 0)).toEqual({
      offset: 0,
      fadeStart: 0,
      fadeEnd: 0,
      overflow: false,
      first: 0,
      last: 6,
    });
  });

  it('has the same number of whole pips wherever it is', () => {
    for (let start = 0; start <= 12; start++) {
      expect(stripWindow(17, 192, start)).toMatchObject({
        overflow: true,
        first: start,
        last: start + 4,
      });
    }
  });

  // Count, width, start; then the offset, both fades, the whole pips.
  it.each([
    [17, 192, 0, 0, 0, 56, 0, 4],
    [17, 192, 6, 152, 16, 40, 6, 10],
    [17, 192, 12, 320, 16, 0, 12, 16],
    [17, 192, 40, 320, 16, 0, 12, 16],
    [10, 196, 0, 0, 0, 32, 0, 5],
    [10, 196, 2, 40, 16, 16, 2, 7],
    [10, 196, 4, 96, 16, 0, 4, 9],
  ])(
    'of %i pips in %i from %i shows half of the pip before it and after it',
    (count, width, from, offset, fadeStart, fadeEnd, first, last) => {
      expect(stripWindow(count, width, from)).toEqual({
        offset,
        fadeStart,
        fadeEnd,
        overflow: true,
        first,
        last,
      });
    },
  );

  it('has no whole pip in a row without one', () => {
    const { first, last } = stripWindow(0, 196, 0);
    expect(last).toBeLessThan(first);
  });
});

describe('the start that reveals a pip', () => {
  it('moves only as far as each switch needs', () => {
    let start = 4;
    const starts = [6, 7, 8, 7, 4, 3, 8, 9, 16, 0].map((index) => {
      start = startRevealing(index, start, 17, 192);
      return start;
    });
    expect(starts).toEqual([4, 4, 4, 4, 4, 3, 4, 5, 12, 0]);
  });

  it.each([
    [4, 192, 4],
    [4, 140, 5],
    [5, 196, 4],
    [4, 292, 0],
  ])('from %i in a row now %i wide is %i', (from, width, start) => {
    expect(startRevealing(8, from, 10, width)).toBe(start);
  });

  it('is the first pip when all fit', () => {
    expect(startRevealing(6, 3, 7, 196)).toBe(0);
  });

  it('counts the slot of a Space being made as a pip', () => {
    expect(startRevealing(8, 2, 11, 196)).toBe(3);
  });
});

// Mac SpacesStripRowView.swift:852-859.
describe('a step of the wheel', () => {
  it.each([
    [0, 3, 10, 3],
    [3, 3, 10, 4],
    [4, -10, 10, 0],
    [2, 1, 7, 0],
  ])('from %i by %i among %i pips goes to %i', (from, steps, count, start) => {
    expect(stepStart(from, steps, count, 196)).toBe(start);
  });
});
