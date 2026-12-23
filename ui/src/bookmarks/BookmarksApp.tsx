// Copyright 2026 Phinomenon Inc.
// Licensed under the Apache License, Version 2.0; see the LICENSE file.

import {
  useCallback,
  useEffect,
  useRef,
  useState,
  type CSSProperties,
  type KeyboardEvent,
  type MouseEvent as ReactMouseEvent,
  type RefObject,
} from 'react';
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
import {
  lanesOf,
  nextRow,
  shownAddress,
  visibleRows,
  withTree,
  type PageState,
  type VisibleRow,
} from './model';
import { FolderIcon, PageIcon, SplitMark } from './RowIcon';
import { RowMenu } from './RowMenu';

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

function FolderCells({
  row,
  items,
  onToggle,
}: {
  readonly row: BookmarkRow;
  readonly items: number;
  readonly onToggle: () => void;
}) {
  return (
    <>
      <div role="gridcell" className="bookmarks-website">
        <button
          type="button"
          className="bookmarks-folder"
          tabIndex={-1}
          aria-label={row.title}
          aria-expanded={row.expanded}
          onClick={onToggle}
        >
          <svg className="bookmarks-open-mark" viewBox="0 0 10 10" aria-hidden="true">
            <path d="M3.5 1.5 7 5 3.5 8.5" />
          </svg>
        </button>
        <span className="bookmarks-lane">
          <FolderIcon />
          <Text>{row.title}</Text>
        </span>
      </div>
      <div role="gridcell" className="bookmarks-address">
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
      <div role="gridcell" className="bookmarks-website">
        {lanes.length > 1 && <SplitMark layout={row.layout} />}
        {lanes.map((lane, index) => (
          // A split's pages have no name of their own but their place.
          <span key={index} className="bookmarks-lane">
            <PageIcon url={lane.url} />
            <Text>{lane.title}</Text>
          </span>
        ))}
      </div>
      <div role="gridcell" className="bookmarks-address">
        {lanes.map((lane, index) => (
          <span key={index} className="bookmarks-lane">
            <Text>{shownAddress(lane.url)}</Text>
          </span>
        ))}
      </div>
    </>
  );
}

const rowId = (guid: string) => `bookmark-${guid}`;

/** Whether `event` is on a folder's triangle, which acts by itself. */
const onTriangle = (event: ReactMouseEvent) =>
  event.target instanceof Element && event.target.closest('.bookmarks-folder') !== null;

interface TreeProps {
  readonly rows: readonly BookmarkRow[];
  readonly selected: string | null;
  readonly list: RefObject<HTMLDivElement | null>;
  readonly bridge: Bridge;
  readonly onSelect: (guid: string | null) => void;
  readonly onMenu: (guid: string, x: number, y: number) => void;
}

function Row({
  row,
  level,
  childCount,
  selected,
  bridge,
  onSelect,
  onMenu,
}: VisibleRow &
  Pick<TreeProps, 'bridge' | 'onSelect' | 'onMenu'> & { readonly selected: boolean }) {
  const lanes = lanesOf(row).length;
  const toggle = () => {
    bridge.send({ type: 'bookmarks_expand', guid: row.guid, expanded: !row.expanded });
  };
  return (
    // The list has the keyboard for its rows (aria-activedescendant); a row
    // that a press could focus would take it along when it goes.
    // eslint-disable-next-line jsx-a11y/interactive-supports-focus
    <div
      id={rowId(row.guid)}
      role="row"
      aria-level={level + 1}
      aria-selected={selected}
      aria-expanded={row.folder ? row.expanded : undefined}
      className={lanes > 1 ? 'bookmarks-row split' : 'bookmarks-row'}
      style={{ '--level': level, '--lanes': lanes } as CSSProperties}
      onMouseDown={(event) => {
        // The triangle leaves the selection, and the keyboard in the list.
        if (onTriangle(event)) event.preventDefault();
        else if (event.button === 0) onSelect(row.guid);
      }}
      onDoubleClick={(event) => {
        // Mac BookmarkManagerViewController.swift:676-690.
        if (onTriangle(event)) return;
        if (row.folder) toggle();
        else if (
          lanes > 1 ||
          !(event.target instanceof Element && event.target.closest('.bookmarks-address'))
        ) {
          bridge.send({ type: 'bookmarks_open', guid: row.guid });
        }
        // The address of a page is to be edited in place, which is not there
        // yet.
      }}
      onContextMenu={(event) => {
        // Mac BookmarkManagerViewController.swift:47-55. What a folder's menu
        // holds does not work here yet.
        onSelect(row.guid);
        if (!row.folder) onMenu(row.guid, event.clientX, event.clientY);
      }}
    >
      {row.folder ? (
        <FolderCells row={row} items={childCount} onToggle={toggle} />
      ) : (
        <PageCells row={row} />
      )}
    </div>
  );
}

function Tree({ rows, selected, list, bridge, onSelect, onMenu }: TreeProps) {
  const visible = visibleRows(rows);
  // The list has the keyboard while the page is shown (Mac focusContent,
  // BookmarkManagerViewController.swift:193-195): nothing else takes it, so
  // it is there again when the client gives it back to the page.
  useEffect(() => {
    list.current?.focus();
  }, [list]);
  const onKeyDown = (event: KeyboardEvent) => {
    if (event.altKey || event.ctrlKey || event.metaKey || event.shiftKey) return;
    const current = visible.find(({ row }) => row.guid === selected)?.row;
    switch (event.key) {
      case 'ArrowDown':
      case 'ArrowUp': {
        const next = nextRow(visible, selected, event.key === 'ArrowDown' ? 1 : -1);
        if (!next) return;
        onSelect(next.guid);
        document.getElementById(rowId(next.guid))?.scrollIntoView({ block: 'nearest' });
        break;
      }
      case 'ArrowRight':
      case 'ArrowLeft': {
        const expanded = event.key === 'ArrowRight';
        if (current?.folder && current.expanded !== expanded) {
          bridge.send({ type: 'bookmarks_expand', guid: current.guid, expanded });
        }
        break;
      }
      default:
        return;
    }
    event.preventDefault();
  };
  return (
    <div
      ref={list}
      role="treegrid"
      className="bookmarks-list"
      aria-label={t('bookmarkManager.header.title')}
      aria-activedescendant={selected === null ? undefined : rowId(selected)}
      tabIndex={0}
      onKeyDown={onKeyDown}
    >
      <div role="row" className="bookmarks-heads">
        <span role="columnheader">{t('bookmarkManager.column.websiteTitle')}</span>
        <span role="columnheader">{t('bookmarkManager.column.addressTitle')}</span>
      </div>
      {visible.map((one) => (
        <Row
          key={one.row.guid}
          {...one}
          selected={one.row.guid === selected}
          bridge={bridge}
          onSelect={onSelect}
          onMenu={onMenu}
        />
      ))}
      {/* An element of its own, as a press on the scroll bar is one on the list. */}
      <div
        role="presentation"
        className="bookmarks-rest"
        onMouseDown={(event) => {
          if (event.button === 0) onSelect(null);
        }}
      />
    </div>
  );
}

/** A press beside the list and the menu leaves the keyboard where it is. */
function keepKeyboard(event: MouseEvent) {
  if (event.target instanceof Element && event.target.closest('.bookmarks-list, .bookmarks-menu')) {
    return;
  }
  event.preventDefault();
}

/**
 * The bookmarks of the Space the page's tab is in, as Mac's bookmark manager
 * lists them (BookmarkManagerViewController.swift). It draws the tree the
 * client sent last, open folders included; its own are the selection and the
 * open menu.
 */
export function BookmarksApp({ bridge }: { readonly bridge: Bridge }) {
  const [state, setState] = useState<PageState>({ tree: null, selected: null, menu: null });
  const [icons, setIcons] = useState<IconSource>({ panel: 0, epoch: 0 });
  const list = useRef<HTMLDivElement>(null);
  useEffect(() => {
    const unsubscribe = bridge.subscribe((message) => {
      if (message.type === 'bookmarks_icons') setIcons(message);
      else setState((before) => withTree(before, message));
    });
    bridge.ready();
    return unsubscribe;
  }, [bridge]);
  useEffect(() => {
    document.addEventListener('mousedown', keepKeyboard);
    return () => {
      document.removeEventListener('mousedown', keepKeyboard);
    };
  }, []);
  const closeMenu = useCallback(() => {
    setState((before) => ({ ...before, menu: null }));
  }, []);
  const focusList = useCallback(() => {
    list.current?.focus();
  }, []);
  const { tree, selected, menu } = state;
  const menuRow = menu && tree?.rows.find((row) => row.guid === menu.guid);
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
          <Tree
            rows={tree.rows}
            selected={selected}
            list={list}
            bridge={bridge}
            onSelect={(guid) => {
              setState((before) => ({ ...before, selected: guid }));
            }}
            onMenu={(guid, x, y) => {
              setState((before) => ({ ...before, menu: { guid, x, y } }));
            }}
          />
        </IconContext.Provider>
      )}
      {menuRow && (
        <RowMenu
          row={menuRow}
          at={menu}
          onOpenInNewTab={() => {
            bridge.send({ type: 'bookmarks_open_new_tab', guids: [menuRow.guid] });
          }}
          onClose={closeMenu}
          onGone={focusList}
        />
      )}
    </main>
  );
}
