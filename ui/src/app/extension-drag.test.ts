// Copyright 2026 Phinomenon Inc.
// Licensed under the Apache License, Version 2.0; see the LICENSE file.

import { describe, expect, it } from 'vitest';
import type { ExtensionItem } from '../bridge';
import { anchorAt, extensionOrder, forcePinnedLast, shelfAnchorAt } from './extension-drag';
import { extensionShelfLayout } from './extension-shelf-layout';

/** A pinned extension per letter, a capital one pinned by policy. */
const pinned = (ids: string) =>
  Array.from(ids, (id) => ({ id, force_pinned: id !== id.toLowerCase() }) as ExtensionItem);
const idsOf = (items: readonly ExtensionItem[] | null) => items?.map((item) => item.id).join('');

// Mac SideAddressBar.swift:989-997: the nearest icon by its middle, before or
// after by the pointer's side of it. Buttons 24 wide, 2 apart: middles at 12,
// 38 and 64.
describe('anchorAt', () => {
  it.each<[string, number, string, boolean]>([
    ['the first icon, left half', 11, 'a', false],
    ['the first icon, its middle', 12, 'a', true],
    ['the first icon, right half', 13, 'a', true],
    ['as near to the first as to the second', 25, 'a', true],
    ['the second icon, left half', 26, 'b', false],
    ['the second icon, right half', 39, 'b', true],
    ['the third icon, left half', 63, 'c', false],
    ['the third icon, right half', 65, 'c', true],
    ['left of them all', -40, 'a', false],
    ['right of them all', 400, 'c', true],
  ])('%s', (_, x, target, after) => {
    expect(anchorAt(pinned('abc'), x)).toEqual({ target, after });
  });

  it('is none without an icon', () => {
    expect(anchorAt([], 5)).toBeNull();
  });
});

// Mac PinnedTabViewController.swift:1174-1198, :1220-1229. A sidebar 258 wide: cells
// 42 by 28, 8 apart, a to e with their middles at x 21, 71, 121, 171 and 221
// and y 14, then f to h at y 50; the rows end at 64.
describe('shelfAnchorAt', () => {
  const at = (x: number, y: number, limit?: number) =>
    shelfAnchorAt(pinned('abcdefgh'), extensionShelfLayout(258, 8), { x, y }, limit);

  it.each<[string, number, number, string, boolean]>([
    ['the first cell, left half', 20, 14, 'a', false],
    ['the first cell, its middle', 21, 14, 'a', true],
    ['the first cell, right half', 30, 14, 'a', true],
    ['the third cell, left half', 110, 14, 'c', false],
    ['the last cell of the first row, right half', 230, 14, 'e', true],
    ['the second row, left half', 70, 50, 'g', false],
    ['the second row, right half', 72, 50, 'g', true],
    ['as near to two cells', 46, 14, 'a', true],
    ['between the rows, nearer to the first', 71, 31, 'b', true],
    ['between the rows, as near to both', 71, 32, 'b', true],
    ['between the rows, nearer to the second', 71, 33, 'g', true],
    ['past the end of a short last row', 230, 50, 'h', true],
    ['4 above the first row', 20, -4, 'a', false],
    ['4 below the last row', 20, 68, 'f', false],
    ['left of the cells', -8, 50, 'f', false],
  ])('%s', (_, x, y, target, after) => {
    expect(at(x, y)).toEqual({ target, after });
  });

  it('is none more than 4 above the first row, or below the last', () => {
    expect(at(20, -5)).toBeNull();
    expect(at(20, 69)).toBeNull();
  });

  it('reaches down to a limit further below, never less far than the 4', () => {
    expect(at(230, 94, 94)).toEqual({ target: 'h', after: true });
    expect(at(230, 95, 94)).toBeNull();
    expect(at(20, 68, 60)).toEqual({ target: 'f', after: false });
  });

  it('is none without an icon', () => {
    expect(shelfAnchorAt([], extensionShelfLayout(258, 0), { x: 5, y: 5 })).toBeNull();
  });
});

// Mac ExtensionManager.swift:92-127.
describe('extensionOrder', () => {
  it.each<[string, string, string, string, boolean, string | undefined]>([
    ['the last one before the first', 'abc', 'c', 'a', false, 'cab'],
    ['the first one after the last', 'abc', 'a', 'c', true, 'bca'],
    ['the first one before the last', 'abc', 'a', 'c', false, 'bac'],
    ['the last one after the first', 'abc', 'c', 'a', true, 'acb'],
    ['up to the ones pinned by policy', 'abF', 'a', 'b', true, 'baF'],
    ['one pinned by policy', 'abF', 'F', 'a', false, undefined],
    ['at one pinned by policy', 'abF', 'a', 'F', false, undefined],
    ['at the end, after those pinned by policy', 'abF', 'a', 'F', true, undefined],
    ['where one pinned by policy is not at the end', 'aFb', 'a', 'b', true, undefined],
    ['one that is not pinned', 'abc', 'x', 'a', false, undefined],
    ['at one that is not pinned', 'abc', 'a', 'x', false, undefined],
  ])('moves %s', (_, from, id, target, after, expected) => {
    expect(idsOf(extensionOrder(pinned(from), id, { target, after }))).toBe(expected);
  });

  it('is the same list when nothing moves', () => {
    const list = pinned('abc');
    expect(extensionOrder(list, 'b', { target: 'a', after: true })).toBe(list);
    expect(extensionOrder(list, 'b', { target: 'c', after: false })).toBe(list);
  });
});

// Mac ExtensionManager.swift:135-141.
describe('forcePinnedLast', () => {
  it.each([
    ['', true],
    ['abc', true],
    ['abFG', true],
    ['FG', true],
    ['aFb', false],
    ['Fa', false],
  ])('"%s": %s', (ids, last) => {
    expect(forcePinnedLast(pinned(ids))).toBe(last);
  });
});
