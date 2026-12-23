// Copyright 2026 Phinomenon Inc.
// Licensed under the Apache License, Version 2.0; see the LICENSE file.

import { useEffect, useState, type CSSProperties } from 'react';
import type {
  BookmarkRow,
  BookmarksClientMessage,
  BookmarksPageMessage,
} from '../bridge/bookmarks-protocol';
import type { PageBridge } from '../bridge/page-bridge';
import { t } from './i18n';
import { visibleRows } from './model';

/**
 * The bookmarks of the Space the page's tab is in, as Mac's bookmark manager
 * lists them (BookmarkManagerViewController.swift). The page keeps nothing of
 * its own: it draws the tree the client sent last, open folders included.
 */
export function BookmarksApp({
  bridge,
}: {
  readonly bridge: PageBridge<BookmarksClientMessage, BookmarksPageMessage>;
}) {
  const [rows, setRows] = useState<readonly BookmarkRow[]>([]);
  useEffect(() => {
    const unsubscribe = bridge.subscribe((message) => {
      setRows(message.rows);
    });
    bridge.ready();
    return unsubscribe;
  }, [bridge]);
  return (
    <main className="bookmarks-page">
      <h1 className="bookmarks-title">{t('bookmarkManager.header.title')}</h1>
      <ul className="bookmarks-list">
        {visibleRows(rows).map(({ row, level }) => (
          <li key={row.guid} style={{ '--level': level } as CSSProperties}>
            {row.folder ? (
              <button
                type="button"
                className="bookmarks-row"
                aria-expanded={row.expanded}
                data-guid={row.guid}
                onClick={() => {
                  bridge.send({
                    type: 'bookmarks_expand',
                    guid: row.guid,
                    expanded: !row.expanded,
                  });
                }}
              >
                <svg className="bookmarks-open-mark" viewBox="0 0 10 10" aria-hidden="true">
                  <path d="M3.5 1.5 7 5 3.5 8.5" />
                </svg>
                <span className="bookmarks-name">{row.title}</span>
              </button>
            ) : (
              <div className="bookmarks-row" data-guid={row.guid}>
                <span className="bookmarks-name">{row.title}</span>
              </div>
            )}
          </li>
        ))}
      </ul>
    </main>
  );
}
