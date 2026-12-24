// Copyright 2026 Phinomenon Inc.
// Licensed under the Apache License, Version 2.0; see the LICENSE file.

import type { BookmarkPane, BookmarkRow, BookmarksSpace } from '../bridge/bookmarks-protocol';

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

export interface Tree {
  readonly rows: readonly BookmarkRow[];
  readonly space: BookmarksSpace | null;
}

export interface PageState {
  /** Null until the client has said what there is. */
  readonly tree: Tree | null;
  /** The selected row's guid. */
  readonly selected: string | null;
  /** The bookmark whose menu is open, and where it was pressed. */
  readonly menu: { readonly guid: string; readonly x: number; readonly y: number } | null;
  readonly edit: Edit | null;
}

/** The cell that is an edit field. */
export interface Edit {
  readonly guid: string;
  readonly column: 'website' | 'address';
}

/** Its row is on screen and no split bookmark's (Mac BookmarkManagerCellView.swift:89-98). */
const canEdit = (tree: Tree, { guid }: Edit) =>
  visibleRows(tree.rows).some(({ row }) => row.guid === guid && row.panes.length === 0);

/**
 * The page with a new tree. The selection, the open menu and the edit field
 * stay with their bookmark while its row is on screen. When it is not, being
 * deleted or in a folder that closed, they are gone for good, and what was
 * typed is not written (Mac BookmarkManagerViewController.swift:504-544,
 * :583-593).
 */
export function withTree({ selected, menu, edit }: PageState, tree: Tree): PageState {
  const shown = new Set(visibleRows(tree.rows).map(({ row }) => row.guid));
  return {
    tree,
    selected: selected !== null && shown.has(selected) ? selected : null,
    menu: menu && shown.has(menu.guid) ? menu : null,
    edit: edit && canEdit(tree, edit) ? edit : null,
  };
}

/** The page editing a cell, its row selected; as it was when that cannot be. */
export function withEdit(state: PageState, edit: Edit): PageState {
  if (!state.tree || !canEdit(state.tree, edit)) return state;
  return { ...state, selected: edit.guid, menu: null, edit };
}

/**
 * The row `step` (1 or -1) from the selected one, the last one at the ends;
 * from no selection the first row down and the last row up.
 */
export function nextRow(
  visible: readonly VisibleRow[],
  selected: string | null,
  step: 1 | -1,
): BookmarkRow | undefined {
  const index = visible.findIndex(({ row }) => row.guid === selected);
  if (index < 0) return visible.at(step > 0 ? 0 : -1)?.row;
  return visible[Math.max(0, Math.min(visible.length - 1, index + step))]?.row;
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
