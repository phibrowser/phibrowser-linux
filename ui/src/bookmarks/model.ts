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

/** Case and diacritics folded away, as Mac's .caseInsensitive and .diacriticInsensitive. */
const fold = (text: string) => text.normalize('NFD').replace(/\p{M}/gu, '').toLocaleLowerCase();

/**
 * The rows a search lists: every row of the tree whose name or address, or
 * one of a split bookmark's further pages', holds `query`, in the order of
 * the tree and all at the top level, a folder without what is in it (Mac
 * BookmarkManagerProjection.swift:109-123, :157-172).
 */
export function searchRows(rows: readonly BookmarkRow[], query: string): VisibleRow[] {
  const wanted = fold(query.trim());
  const children = new Map<string, BookmarkRow[]>();
  for (const row of rows) {
    const siblings = children.get(row.parent);
    if (siblings) siblings.push(row);
    else children.set(row.parent, [row]);
  }
  const found: VisibleRow[] = [];
  const walk = (parent: string) => {
    for (const row of children.get(parent) ?? []) {
      const texts = [row.title, row.url, ...row.panes.flatMap((pane) => [pane.title, pane.url])];
      if (texts.some((text) => fold(text).includes(wanted))) {
        found.push({ row, level: 0, childCount: children.get(row.guid)?.length ?? 0 });
      }
      walk(row.guid);
    }
  };
  walk('');
  return found;
}

/** What the page lists for what is in the search field: the tree when it holds only blanks. */
export function shownRows(rows: readonly BookmarkRow[], query: string): VisibleRow[] {
  return query.trim() === '' ? visibleRows(rows) : searchRows(rows, query);
}

/** The folders above the row `guid`, the outermost first. */
export function ancestorsOf(rows: readonly BookmarkRow[], guid: string): BookmarkRow[] {
  const byGuid = new Map(rows.map((row) => [row.guid, row]));
  const above: BookmarkRow[] = [];
  const seen = new Set([guid]);
  for (let parent = byGuid.get(guid)?.parent; parent; parent = byGuid.get(parent)?.parent) {
    const row = byGuid.get(parent);
    if (!row || seen.has(parent)) break;
    seen.add(parent);
    above.unshift(row);
  }
  return above;
}

export interface Tree {
  readonly rows: readonly BookmarkRow[];
  readonly space: BookmarksSpace | null;
}

export interface PageState {
  /** Null until the client has said what there is. */
  readonly tree: Tree | null;
  /** What the search field holds. */
  readonly query: string;
  /** The selected row's guid. */
  readonly selected: string | null;
  /** The bookmark whose menu is open, and where it was pressed. */
  readonly menu: { readonly guid: string; readonly x: number; readonly y: number } | null;
  readonly edit: Edit | null;
  /** The bookmark to select once the tree shows it: "Show in Folder" waits for the client's tree. */
  readonly reveal: string | null;
  /** The bookmark just selected for "Show in Folder": its row is to be shown and the list given the keyboard. */
  readonly revealed: { readonly guid: string } | null;
}

/** The cell that is an edit field. */
export interface Edit {
  readonly guid: string;
  readonly column: 'website' | 'address';
}

/** Its row is listed and no split bookmark's (Mac BookmarkManagerCellView.swift:89-98). */
const canEdit = (tree: Tree, query: string, { guid }: Edit) =>
  shownRows(tree.rows, query).some(({ row }) => row.guid === guid && row.panes.length === 0);

/**
 * The page with a new tree. The selection, the open menu and the edit field
 * stay with their bookmark while its row is listed. When it is not, being
 * deleted or in a folder that closed, they are gone for good, and what was
 * typed is not written (Mac BookmarkManagerViewController.swift:504-544,
 * :583-593). A bookmark to show is waited for until the tree has no row of
 * it at all.
 */
export function withTree(state: PageState, tree: Tree): PageState {
  const { selected, menu, edit, reveal } = state;
  const shown = new Set(shownRows(tree.rows, state.query).map(({ row }) => row.guid));
  return settle({
    ...state,
    tree,
    selected: selected !== null && shown.has(selected) ? selected : null,
    menu: menu && shown.has(menu.guid) ? menu : null,
    edit: edit && canEdit(tree, state.query, edit) ? edit : null,
    reveal: reveal !== null && tree.rows.some((row) => row.guid === reveal) ? reveal : null,
  });
}

/** The bookmark waited for, once its row is listed: selected alone. */
function settle(state: PageState): PageState {
  const { tree, query, reveal } = state;
  if (reveal === null || !tree) return state;
  if (!shownRows(tree.rows, query).some(({ row }) => row.guid === reveal)) return state;
  return { ...state, selected: reveal, menu: null, reveal: null, revealed: { guid: reveal } };
}

/**
 * The page after "Show in Folder" on `guid`: the search is left, and the
 * bookmark is selected as soon as the tree lists its row, at once when
 * every folder above it is open (Mac BookmarkManagerViewController.swift:
 * 1077-1118).
 */
export function withReveal(state: PageState, guid: string): PageState {
  return settle({ ...withQuery(state, ''), reveal: guid });
}

/**
 * The page with new text in the search field: the rows it lists are the
 * rows of the new text, and the selection stays only on a row that is still
 * listed (Mac restoreSelection, BookmarkManagerViewController.swift:
 * 504-544, :583-593). Text typed in the field cancels a pending reveal.
 */
export function withQuery(state: PageState, query: string): PageState {
  const { tree, selected, edit } = state;
  const shown = new Set(tree ? shownRows(tree.rows, query).map(({ row }) => row.guid) : []);
  return {
    ...state,
    query,
    selected: selected !== null && shown.has(selected) ? selected : null,
    menu: null,
    edit: tree && edit && canEdit(tree, query, edit) ? edit : null,
    reveal: null,
  };
}

/** The page editing a cell, its row selected; as it was when that cannot be. */
export function withEdit(state: PageState, edit: Edit): PageState {
  if (!state.tree || !canEdit(state.tree, state.query, edit)) return state;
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
