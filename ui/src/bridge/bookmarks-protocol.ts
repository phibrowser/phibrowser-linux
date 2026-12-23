// Copyright 2026 Phinomenon Inc.
// Licensed under the Apache License, Version 2.0; see the LICENSE file.

/**
 * The messages the Bookmarks page (chrome://phi-shell/bookmarks.html) and the
 * client exchange (protocol/README.md, "Bookmarks page"): JSON strings the
 * framework passes on unread, each with the protocol version.
 */
export const BOOKMARKS_PROTOCOL_VERSION = 1;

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
}

/** What the client tells the page: the whole tree, parents before their children. */
export interface BookmarksClientMessage {
  readonly type: 'bookmarks_tree';
  readonly rows: readonly BookmarkRow[];
}

/** What the page tells the client: open or close a folder. */
export interface BookmarksPageMessage {
  readonly type: 'bookmarks_expand';
  readonly guid: string;
  readonly expanded: boolean;
}

/** The JSON text of a page -> client message, version first. */
export function encodeBookmarksMessage(message: BookmarksPageMessage): string {
  return JSON.stringify({ v: BOOKMARKS_PROTOCOL_VERSION, ...message });
}

function isRecord(value: unknown): value is Record<string, unknown> {
  return typeof value === 'object' && value !== null && !Array.isArray(value);
}

function readRow(value: unknown): BookmarkRow | null {
  if (!isRecord(value)) return null;
  const { guid, parent, title, url, folder, expanded } = value;
  if (
    typeof guid !== 'string' ||
    typeof parent !== 'string' ||
    typeof title !== 'string' ||
    typeof url !== 'string' ||
    typeof folder !== 'boolean' ||
    typeof expanded !== 'boolean'
  ) {
    return null;
  }
  return { guid, parent, title, url, folder, expanded };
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
  if (value['type'] !== 'bookmarks_tree' || !Array.isArray(value['rows'])) return null;
  const rows: BookmarkRow[] = [];
  for (const entry of value['rows'] as unknown[]) {
    const row = readRow(entry);
    if (!row) return null;
    rows.push(row);
  }
  return { type: 'bookmarks_tree', rows };
}
