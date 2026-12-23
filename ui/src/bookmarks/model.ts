// Copyright 2026 Phinomenon Inc.
// Licensed under the Apache License, Version 2.0; see the LICENSE file.

import type { BookmarkPane, BookmarkRow } from '../bridge/bookmarks-protocol';

export interface VisibleRow {
  readonly row: BookmarkRow;
  /** 0 at the top level. */
  readonly level: number;
  /** How many rows are directly in a folder. */
  readonly childCount: number;
}

/** The rows on screen, top to bottom: each open folder followed by what is in it. */
export function visibleRows(rows: readonly BookmarkRow[]): VisibleRow[] {
  const children = new Map<string, BookmarkRow[]>();
  for (const row of rows) {
    const siblings = children.get(row.parent);
    if (siblings) siblings.push(row);
    else children.set(row.parent, [row]);
  }
  const visible: VisibleRow[] = [];
  const add = (parent: string, level: number) => {
    for (const row of children.get(parent) ?? []) {
      visible.push({ row, level, childCount: children.get(row.guid)?.length ?? 0 });
      if (row.folder && row.expanded) add(row.guid, level + 1);
    }
  };
  add('', 0);
  return visible;
}

/** Mac BookmarkManagerCellView.swift:215-222. */
const MAX_LANES = 4;

/** The pages of a row, one above the other: a split bookmark's, else the row itself. */
export function lanesOf(row: BookmarkRow): BookmarkPane[] {
  return [{ title: row.title, url: row.url }, ...row.panes].slice(0, MAX_LANES);
}

const INTERNAL = 'chrome://';

/**
 * An address as the page shows it: phi:// for chrome://, anything else as it
 * is (Mac URLProcessor.swift:105-109). Not the address bar's text, which is
 * empty for the new-tab page.
 */
export function shownAddress(url: string): string {
  return url.startsWith(INTERNAL) ? `phi://${url.slice(INTERNAL.length)}` : url;
}
