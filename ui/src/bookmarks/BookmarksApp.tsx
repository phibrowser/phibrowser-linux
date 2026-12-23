// Copyright 2026 Phinomenon Inc.
// Licensed under the Apache License, Version 2.0; see the LICENSE file.

import { useEffect, useState, type CSSProperties } from 'react';
import { PhiIcon } from '../app/PhiIcon';
import type {
  BookmarkRow,
  BookmarksClientMessage,
  BookmarksPageMessage,
  BookmarksSpace,
} from '../bridge/bookmarks-protocol';
import type { PageBridge } from '../bridge/page-bridge';
import { formatCount, t, tn } from './i18n';
import { IconContext, type IconSource } from './icon-source';
import { lanesOf, shownAddress, visibleRows, type VisibleRow } from './model';
import { FolderIcon, PageIcon, SplitMark } from './RowIcon';

type Bridge = PageBridge<BookmarksClientMessage, BookmarksPageMessage>;

/** One line of a cell; its tooltip is all of it (Mac BookmarkManagerCellView.swift:100-102). */
function Text({ children }: { readonly children: string }) {
  return (
    <span className="bookmarks-text" title={children}>
      {children}
    </span>
  );
}

/** The Space's icon and name (Mac BookmarkManagerViewController.swift:212-229, :489-502). */
function SpaceName({ space }: { readonly space: BookmarksSpace }) {
  return (
    <span className="bookmarks-space">
      <span className="bookmarks-space-icon" aria-hidden="true">
        <PhiIcon value={space.icon} name={space.name} />
      </span>
      <span className="bookmarks-space-name">{space.name}</span>
    </span>
  );
}

function FolderCells({ row, items, bridge }: { row: BookmarkRow; items: number; bridge: Bridge }) {
  return (
    <>
      <div role="cell" className="bookmarks-website">
        <button
          type="button"
          className="bookmarks-folder"
          aria-expanded={row.expanded}
          data-guid={row.guid}
          onClick={() => {
            bridge.send({ type: 'bookmarks_expand', guid: row.guid, expanded: !row.expanded });
          }}
        >
          <svg className="bookmarks-open-mark" viewBox="0 0 10 10" aria-hidden="true">
            <path d="M3.5 1.5 7 5 3.5 8.5" />
          </svg>
          <FolderIcon />
          <Text>{row.title}</Text>
        </button>
      </div>
      <div role="cell" className="bookmarks-address">
        <span className="bookmarks-lane">
          <Text>{tn('bookmarkManager.folder.childCount', items, formatCount(items))}</Text>
        </span>
      </div>
    </>
  );
}

/** A bookmark: a line for its page, or for each page of a split. */
function PageCells({ row }: { readonly row: BookmarkRow }) {
  const lanes = lanesOf(row);
  return (
    <>
      <div role="cell" className="bookmarks-website">
        {lanes.length > 1 && <SplitMark layout={row.layout} />}
        {lanes.map((lane, index) => (
          // A split's pages have no name of their own but their place.
          <span key={index} className="bookmarks-lane">
            <PageIcon url={lane.url} />
            <Text>{lane.title}</Text>
          </span>
        ))}
      </div>
      <div role="cell" className="bookmarks-address">
        {lanes.map((lane, index) => (
          <span key={index} className="bookmarks-lane">
            <Text>{shownAddress(lane.url)}</Text>
          </span>
        ))}
      </div>
    </>
  );
}

function Row({ row, level, childCount, bridge }: VisibleRow & { readonly bridge: Bridge }) {
  const lanes = lanesOf(row).length;
  return (
    <div
      role="row"
      className={lanes > 1 ? 'bookmarks-row split' : 'bookmarks-row'}
      style={{ '--level': level, '--lanes': lanes } as CSSProperties}
    >
      {row.folder ? (
        <FolderCells row={row} items={childCount} bridge={bridge} />
      ) : (
        <PageCells row={row} />
      )}
    </div>
  );
}

function Tree({ rows, bridge }: { rows: readonly BookmarkRow[]; bridge: Bridge }) {
  return (
    <div role="table" className="bookmarks-list" aria-label={t('bookmarkManager.header.title')}>
      <div role="row" className="bookmarks-heads">
        <span role="columnheader">{t('bookmarkManager.column.websiteTitle')}</span>
        <span role="columnheader">{t('bookmarkManager.column.addressTitle')}</span>
      </div>
      {visibleRows(rows).map((visible) => (
        <Row key={visible.row.guid} {...visible} bridge={bridge} />
      ))}
    </div>
  );
}

/**
 * The bookmarks of the Space the page's tab is in, as Mac's bookmark manager
 * lists them (BookmarkManagerViewController.swift). The page keeps nothing of
 * its own: it draws the tree the client sent last, open folders included.
 */
export function BookmarksApp({ bridge }: { readonly bridge: Bridge }) {
  // Null until the client has said what there is.
  const [tree, setTree] = useState<{
    readonly rows: readonly BookmarkRow[];
    readonly space: BookmarksSpace | null;
  } | null>(null);
  const [icons, setIcons] = useState<IconSource>({ panel: 0, epoch: 0 });
  useEffect(() => {
    const unsubscribe = bridge.subscribe((message) => {
      if (message.type === 'bookmarks_icons') setIcons(message);
      else setTree(message);
    });
    bridge.ready();
    return unsubscribe;
  }, [bridge]);
  return (
    <main className="bookmarks-page">
      <header className="bookmarks-header">
        <h1 className="bookmarks-title">{t('bookmarkManager.header.title')}</h1>
        {tree?.space && <SpaceName space={tree.space} />}
      </header>
      {tree?.rows.length === 0 && (
        <p className="bookmarks-empty">{t('bookmarkManager.emptyState.message')}</p>
      )}
      {tree && tree.rows.length > 0 && (
        <IconContext.Provider value={icons}>
          <Tree rows={tree.rows} bridge={bridge} />
        </IconContext.Provider>
      )}
    </main>
  );
}
