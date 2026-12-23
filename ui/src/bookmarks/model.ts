// Copyright 2026 Phinomenon Inc.
// Licensed under the Apache License, Version 2.0; see the LICENSE file.

import type { BookmarkRow } from '../bridge/bookmarks-protocol';

export interface VisibleRow {
  readonly row: BookmarkRow;
  /** 0 at the top level. */
  readonly level: number;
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
      visible.push({ row, level });
      if (row.folder && row.expanded) add(row.guid, level + 1);
    }
  };
  add('', 0);
  return visible;
}
