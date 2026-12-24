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
import { EditField } from './EditField';
import { formatCount, t, tn } from './i18n';
import { IconContext, type IconSource } from './icon-source';
import {
  lanesOf,
  nextRow,
  shownAddress,
  visibleRows,
  withEdit,
  withTree,
  type Edit,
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

/** The column of a row that is an edit field, and how the edit ends. */
interface CellEdit {
  readonly column: Edit['column'];
  readonly onLeave: () => void;
  readonly onDone: (text: string | null) => void;
}

/** A row's name: the saved one is edited (Mac BookmarkManagerCellView.swift:89-98). */
function Name({ row, edit }: { readonly row: BookmarkRow; readonly edit: CellEdit | null }) {
  if (edit?.column !== 'website') return <Text>{row.title}</Text>;
  return (
    <EditField
      value={row.saved_title}
      label={t('bookmarkManager.column.websiteTitle')}
      onLeave={edit.onLeave}
      onDone={edit.onDone}
    />
  );
}

/** The address of a bookmark that is no split, edited as it is shown. */
function Address({ row, edit }: { readonly row: BookmarkRow; readonly edit: CellEdit | null }) {
  if (edit?.column !== 'address') return <Text>{shownAddress(row.url)}</Text>;
  return (
    <EditField
      value={shownAddress(row.url)}
      label={t('bookmarkManager.column.addressTitle')}
      onLeave={edit.onLeave}
      onDone={edit.onDone}
    />
  );
}

function FolderCells({
  row,
  edit,
  items,
  onToggle,
}: {
  readonly row: BookmarkRow;
  readonly edit: CellEdit | null;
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
          <Name row={row} edit={edit} />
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
function PageCells({ row, edit }: { readonly row: BookmarkRow; readonly edit: CellEdit | null }) {
  const lanes = lanesOf(row);
  const single = lanes.length === 1;
  return (
    <>
      <div role="gridcell" className="bookmarks-website">
        {lanes.length > 1 && <SplitMark layout={row.layout} />}
        {lanes.map((lane, index) => (
          // A split's pages have no name of their own but their place.
          <span key={index} className="bookmarks-lane">
            <PageIcon url={lane.url} />
            {single ? <Name row={row} edit={edit} /> : <Text>{lane.title}</Text>}
          </span>
        ))}
      </div>
      <div role="gridcell" className="bookmarks-address">
        {lanes.map((lane, index) => (
          <span key={index} className="bookmarks-lane">
            {single ? <Address row={row} edit={edit} /> : <Text>{shownAddress(lane.url)}</Text>}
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
  readonly edit: Edit | null;
  readonly list: RefObject<HTMLDivElement | null>;
  readonly bridge: Bridge;
  readonly onSelect: (guid: string | null) => void;
  readonly onMenu: (guid: string, x: number, y: number) => void;
  /** Null ends the edit. */
  readonly onEdit: (edit: Edit | null) => void;
  /** Gives the list the keyboard, which writes what is being edited. */
  readonly onFocusList: () => void;
}

function Row({
  row,
  level,
  childCount,
  selected,
  edit,
  bridge,
  onSelect,
  onMenu,
  onEdit,
  onFocusList,
}: VisibleRow & Omit<TreeProps, 'rows' | 'selected' | 'list'> & { readonly selected: boolean }) {
  const lanes = lanesOf(row).length;
  const toggle = () => {
    bridge.send({ type: 'bookmarks_expand', guid: row.guid, expanded: !row.expanded });
  };
  const cellEdit: CellEdit | null =
    edit?.guid === row.guid
      ? {
          column: edit.column,
          onLeave: onFocusList,
          onDone: (text: string | null) => {
            onEdit(null);
            if (text === null) return;
            // The client decides whether it is written; the row changes with the
            // next tree.
            if (edit.column === 'website') {
              bridge.send({ type: 'bookmarks_rename', guid: row.guid, title: text });
            } else {
              bridge.send({ type: 'bookmarks_set_url', guid: row.guid, url: text });
            }
          },
        }
      : null;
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
        if (onTriangle(event)) {
          event.preventDefault();
          onFocusList();
        } else if (event.button === 0) onSelect(row.guid);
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
        } else onEdit({ guid: row.guid, column: 'address' });
      }}
      onContextMenu={(event) => {
        // Mac BookmarkManagerViewController.swift:47-55.
        onSelect(row.guid);
        onMenu(row.guid, event.clientX, event.clientY);
      }}
    >
      {row.folder ? (
        <FolderCells row={row} edit={cellEdit} items={childCount} onToggle={toggle} />
      ) : (
        <PageCells row={row} edit={cellEdit} />
      )}
    </div>
  );
}

function Tree({ rows, selected, list, ...rest }: TreeProps) {
  const { edit, bridge, onSelect } = rest;
  const visible = visibleRows(rows);
  // The list has the keyboard while the page is shown (Mac focusContent,
  // BookmarkManagerViewController.swift:193-195): nothing else takes it, so
  // it is there again when the client gives it back to the page. Only an edit
  // field does, for as long as it is there.
  useEffect(() => {
    if (!edit && document.activeElement === document.body) list.current?.focus();
  }, [list, edit]);
  const onKeyDown = (event: KeyboardEvent) => {
    if (event.altKey || event.metaKey || event.shiftKey) return;
    const current = visible.find(({ row }) => row.guid === selected)?.row;
    if (event.ctrlKey) {
      // Mac's Command+Delete (BookmarkManagerViewController.swift:57-64).
      if (event.key === 'Delete' && current) {
        bridge.send({ type: 'bookmarks_delete', guids: [current.guid] });
        event.preventDefault();
      }
      return;
    }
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
        <Row key={one.row.guid} {...one} {...rest} selected={one.row.guid === selected} />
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
 * client sent last, open folders included; its own are the selection, the
 * open menu and the edit field.
 */
export function BookmarksApp({ bridge }: { readonly bridge: Bridge }) {
  const [state, setState] = useState<PageState>({
    tree: null,
    selected: null,
    menu: null,
    edit: null,
  });
  const [icons, setIcons] = useState<IconSource>({ panel: 0, epoch: 0 });
  const list = useRef<HTMLDivElement>(null);
  const focusList = useCallback(() => {
    list.current?.focus();
  }, []);
  // One edit at a time: the open one is written as the keyboard leaves it.
  const startEdit = useCallback(
    (edit: Edit) => {
      focusList();
      setState((before) => withEdit(before, edit));
    },
    [focusList],
  );
  useEffect(() => {
    const unsubscribe = bridge.subscribe((message) => {
      if (message.type === 'bookmarks_icons') setIcons(message);
      else if (message.type === 'bookmarks_edit') {
        startEdit({ guid: message.guid, column: 'website' });
      } else setState((before) => withTree(before, message));
    });
    bridge.ready();
    return unsubscribe;
  }, [bridge, startEdit]);
  useEffect(() => {
    document.addEventListener('mousedown', keepKeyboard);
    return () => {
      document.removeEventListener('mousedown', keepKeyboard);
    };
  }, []);
  const closeMenu = useCallback(() => {
    setState((before) => ({ ...before, menu: null }));
  }, []);
  const { tree, selected, menu, edit } = state;
  const menuRow = menu && tree?.rows.find((row) => row.guid === menu.guid);
  // Mac BookmarkManagerViewController.swift:648-652: first in the selected
  // folder, else last at the top level.
  const newFolder = () => {
    focusList();
    const parent = tree?.rows.find((row) => row.folder && row.guid === selected);
    bridge.send({
      type: 'bookmarks_new_folder',
      parent: parent?.guid ?? '',
      first: parent !== undefined,
    });
  };
  return (
    <main className="bookmarks-page">
      <header className="bookmarks-header">
        <h1 className="bookmarks-title">{t('bookmarkManager.header.title')}</h1>
        {tree?.space && <SpaceName space={tree.space} />}
        {tree && (
          <button type="button" className="bookmarks-new-folder" tabIndex={-1} onClick={newFolder}>
            {t('bookmarkManager.header.newFolderAction')}
          </button>
        )}
      </header>
      {tree?.rows.length === 0 && (
        <p className="bookmarks-empty">{t('bookmarkManager.emptyState.message')}</p>
      )}
      {tree && tree.rows.length > 0 && (
        <IconContext.Provider value={icons}>
          <Tree
            rows={tree.rows}
            selected={selected}
            edit={edit}
            list={list}
            bridge={bridge}
            onSelect={(guid) => {
              setState((before) => ({ ...before, selected: guid }));
            }}
            onMenu={(guid, x, y) => {
              setState((before) => ({ ...before, menu: { guid, x, y } }));
            }}
            onEdit={(next) => {
              if (next) startEdit(next);
              else setState((before) => ({ ...before, edit: null }));
            }}
            onFocusList={focusList}
          />
        </IconContext.Provider>
      )}
      {menuRow && (
        <RowMenu
          row={menuRow}
          at={menu}
          onRename={() => {
            startEdit({ guid: menuRow.guid, column: 'website' });
          }}
          onNewFolder={() => {
            bridge.send({ type: 'bookmarks_new_folder', parent: menuRow.guid, first: false });
          }}
          onOpenInNewTab={() => {
            bridge.send({ type: 'bookmarks_open_new_tab', guids: [menuRow.guid] });
          }}
          onEdit={() => {
            bridge.send({ type: 'bookmarks_editor', guid: menuRow.guid });
          }}
          onDelete={() => {
            bridge.send({ type: 'bookmarks_delete', guids: [menuRow.guid] });
          }}
          onClose={closeMenu}
          onGone={focusList}
        />
      )}
    </main>
  );
}
