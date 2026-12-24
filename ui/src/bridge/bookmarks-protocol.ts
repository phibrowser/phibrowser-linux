// Copyright 2026 Phinomenon Inc.
// Licensed under the Apache License, Version 2.0; see the LICENSE file.

/**
 * The messages the Bookmarks page (chrome://phi-shell/bookmarks.html) and the
 * client exchange (protocol/README.md, "Bookmarks page"): JSON strings the
 * framework passes on unread, each with the protocol version.
 */
export const BOOKMARKS_PROTOCOL_VERSION = 1;

/** One page of a split bookmark after the first. */
export interface BookmarkPane {
  readonly title: string;
  readonly url: string;
}

/** One bookmark or folder of the Space the page's tab is in. */
export interface BookmarkRow {
  readonly guid: string;
  /** The folder's guid, "" at the top level. */
  readonly parent: string;
  readonly title: string;
  /** "" for a folder. */
  readonly url: string;
  readonly folder: boolean;
  /** An open folder. */
  readonly expanded: boolean;
  /** A split bookmark's pages after the first; none for every other row. */
  readonly panes: readonly BookmarkPane[];
  /** "horizontal" (stacked) or "vertical" (side by side); "" without panes. */
  readonly layout: string;
  /** The title as saved, which is what is edited; blank where `title` stands in for it. */
  readonly saved_title: string;
}

/** The Space named beside the heading. */
export interface BookmarksSpace {
  readonly name: string;
  /** The stored icon value (PhiIcon). */
  readonly icon: string;
}

/** What the client tells the page. */
export type BookmarksClientMessage =
  /** The whole tree, parents before their children; no Space: none is named. */
  | {
      readonly type: 'bookmarks_tree';
      readonly rows: readonly BookmarkRow[];
      readonly space: BookmarksSpace | null;
    }
  /** Where the rows' icons are: ask again, under `epoch`, for those not got yet. */
  | { readonly type: 'bookmarks_icons'; readonly panel: number; readonly epoch: number }
  /** Edit the name of this row, a folder the page asked for. */
  | { readonly type: 'bookmarks_edit'; readonly guid: string };

/** What the page tells the client. */
export type BookmarksPageMessage =
  /** Open or close a folder. */
  | { readonly type: 'bookmarks_expand'; readonly guid: string; readonly expanded: boolean }
  /** Go to the bookmark's tab, or open its page bound to it. */
  | { readonly type: 'bookmarks_open'; readonly guid: string }
  /** Open the bookmarks' pages in new tabs bound to nothing. */
  | { readonly type: 'bookmarks_open_new_tab'; readonly guids: readonly string[] }
  /** The name typed for a row; the client decides whether it is written. */
  | { readonly type: 'bookmarks_rename'; readonly guid: string; readonly title: string }
  /** The address typed for a bookmark, as the name. */
  | { readonly type: 'bookmarks_set_url'; readonly guid: string; readonly url: string }
  /** Make a folder in `parent` ("" the top level), its first row or its last. */
  | { readonly type: 'bookmarks_new_folder'; readonly parent: string; readonly first: boolean }
  /** Open the bookmark editor, a dialog of the window. */
  | { readonly type: 'bookmarks_editor'; readonly guid: string }
  /** Delete the rows, a folder with what is in it; the client asks first where it must. */
  | { readonly type: 'bookmarks_delete'; readonly guids: readonly string[] };

/** The JSON text of a page -> client message, version first. */
export function encodeBookmarksMessage(message: BookmarksPageMessage): string {
  return JSON.stringify({ v: BOOKMARKS_PROTOCOL_VERSION, ...message });
}

function isRecord(value: unknown): value is Record<string, unknown> {
  return typeof value === 'object' && value !== null && !Array.isArray(value);
}

function readPanes(value: unknown): BookmarkPane[] | null {
  if (!Array.isArray(value)) return null;
  const panes: BookmarkPane[] = [];
  for (const entry of value as unknown[]) {
    if (!isRecord(entry)) return null;
    const { title, url } = entry;
    if (typeof title !== 'string' || typeof url !== 'string') return null;
    panes.push({ title, url });
  }
  return panes;
}

/** A whole number above 0. */
function isCount(value: unknown): value is number {
  return typeof value === 'number' && Number.isInteger(value) && value > 0;
}

/** undefined for what is neither a Space nor null. */
function readSpace(value: unknown): BookmarksSpace | null | undefined {
  if (value === null) return null;
  if (!isRecord(value)) return undefined;
  const { name, icon } = value;
  return typeof name === 'string' && typeof icon === 'string' ? { name, icon } : undefined;
}

function readRow(value: unknown): BookmarkRow | null {
  if (!isRecord(value)) return null;
  const { guid, parent, title, url, folder, expanded, layout, saved_title } = value;
  const panes = readPanes(value['panes']);
  if (
    !panes ||
    typeof guid !== 'string' ||
    typeof parent !== 'string' ||
    typeof title !== 'string' ||
    typeof url !== 'string' ||
    typeof folder !== 'boolean' ||
    typeof expanded !== 'boolean' ||
    typeof layout !== 'string' ||
    typeof saved_title !== 'string'
  ) {
    return null;
  }
  return { guid, parent, title, url, folder, expanded, panes, layout, saved_title };
}

/**
 * The client message `raw` is, or null when it is not one (not a string, not
 * JSON, another version or type, a row that cannot be read).
 */
export function parseBookmarksMessage(raw: unknown): BookmarksClientMessage | null {
  if (typeof raw !== 'string') return null;
  let value: unknown;
  try {
    value = JSON.parse(raw);
  } catch {
    return null;
  }
  if (!isRecord(value) || value['v'] !== BOOKMARKS_PROTOCOL_VERSION) return null;
  if (value['type'] === 'bookmarks_icons') {
    const { panel, epoch } = value;
    return isCount(panel) && isCount(epoch) ? { type: 'bookmarks_icons', panel, epoch } : null;
  }
  if (value['type'] === 'bookmarks_edit') {
    const { guid } = value;
    return typeof guid === 'string' && guid !== '' ? { type: 'bookmarks_edit', guid } : null;
  }
  const space = readSpace(value['space']);
  if (value['type'] !== 'bookmarks_tree' || !Array.isArray(value['rows']) || space === undefined) {
    return null;
  }
  const rows: BookmarkRow[] = [];
  for (const entry of value['rows'] as unknown[]) {
    const row = readRow(entry);
    if (!row) return null;
    rows.push(row);
  }
  return { type: 'bookmarks_tree', rows, space };
}
