// Copyright 2026 Phinomenon Inc.
// Licensed under the Apache License, Version 2.0; see the LICENSE file.

import { describe, expect, it } from 'vitest';
import type { ExtensionItem } from '../bridge';
import { anchorAt, extensionOrder, forcePinnedLast } from './extension-drag';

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
