// Copyright 2026 Phinomenon Inc.
// Licensed under the Apache License, Version 2.0; see the LICENSE file.

import { describe, expect, it } from 'vitest';
import { rowAt, shownOrder, type RowLayout } from './space-row-drag';

const LAYOUT: RowLayout = { left: 6, right: 274, top: 6, height: 38 };

describe('the row at a point', () => {
  it.each([
    ['the first row', 20, 6, 0],
    ['the end of the first row', 20, 43, 0],
    ['the second row', 20, 44, 1],
    ['the last row', 273, 119, 2],
    ['above the rows', 20, 5, null],
    ['below the rows', 20, 120, null],
    ['left of the rows', 5, 20, null],
    ['right of the rows', 274, 20, null],
  ])('is %s', (_name, x, y, expected) => {
    expect(rowAt(LAYOUT, 3, x, y)).toBe(expected);
  });
});

describe('the order shown while a row is dragged', () => {
  const spaces = Array.from('ABCD', (id) => ({ id }));
  const order = (id: string, index: number) =>
    shownOrder(spaces, id, index)
      .map((space) => space.id)
      .join('');

  // The dragged Space takes the place of the row it is over, up or down (Mac
  // SpacesStripView.swift:194-197).
  it.each([
    ['B', 3, 'ACDB'],
    ['B', 2, 'ACBD'],
    ['D', 0, 'DABC'],
    ['A', 1, 'BACD'],
    ['A', 9, 'BCDA'],
  ])('puts %s at %i', (id, index, expected) => {
    expect(order(id, index)).toBe(expected);
  });

  it.each([
    ['B', 1],
    ['D', 7],
    ['gone', 0],
  ])('is the list itself with %s at %i', (id, index) => {
    expect(shownOrder(spaces, id, index)).toBe(spaces);
  });
});
