// Copyright 2026 Phinomenon Inc.
// Licensed under the Apache License, Version 2.0; see the LICENSE file.

import {
  useCallback,
  useEffect,
  useMemo,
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
  ancestorsOf,
  nextRow,
  shownAddress,
  shownRows,
  withEdit,
  withQuery,
  withReveal,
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
  searching,
  onToggle,
}: {
  readonly row: BookmarkRow;
  readonly edit: CellEdit | null;
  readonly items: number;
  readonly searching: boolean;
  readonly onToggle: () => void;
}) {
  return (
    <>
      <div role="gridcell" className="bookmarks-website">
        {/* In a search no folder opens or closes (Mac :577-578, :1436). */}
        {!searching && (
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
        )}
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
  /** The rows on screen, top to bottom. */
  readonly visible: readonly VisibleRow[];
  /** They are the matches of a search, flat and closed. */
  readonly searching: boolean;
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
  searching,
  bridge,
  onSelect,
  onMenu,
  onEdit,
  onFocusList,
}: VisibleRow & Omit<TreeProps, 'visible' | 'selected' | 'list'> & { readonly selected: boolean }) {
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
      aria-expanded={row.folder && !searching ? row.expanded : undefined}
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
        if (row.folder) {
          // A folder of a search has no open state to change (Mac :1436).
          if (!searching) toggle();
        } else if (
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
        <FolderCells
          row={row}
          edit={cellEdit}
          items={childCount}
          searching={searching}
          onToggle={toggle}
        />
      ) : (
        <PageCells row={row} edit={cellEdit} />
      )}
    </div>
  );
}

/** The least width of either column (Mac Column.minimumWidth, BMV:71). */
const MIN_COLUMN = 100;
/** Half of how much wider Address starts than Website (Mac
 * defaultWidthDifference 160, BMV:72). */
const HALF_DIFFERENCE = 80;

/**
 * The handle on the border of the two heads. It moves Website by what the
 * pointer moves and Address has the rest, neither under 100. The pointer is
 * captured, so the drag goes on beyond the header and ends at the release.
 */
function ColumnHandle({ onShift }: { onShift: (shift: number) => void }) {
  const drag = useRef<{ x: number; website: number; total: number } | null>(null);
  return (
    <div
      role="presentation"
      className="bookmarks-resize"
      onPointerDown={(event) => {
        if (event.button !== 0) return;
        const head = event.currentTarget.parentElement;
        const website = head?.firstElementChild;
        if (!head || !website) return;
        drag.current = {
          x: event.clientX,
          website: website.getBoundingClientRect().width,
          total: head.getBoundingClientRect().width,
        };
        event.currentTarget.setPointerCapture(event.pointerId);
        event.preventDefault();
      }}
      onPointerMove={(event) => {
        const start = drag.current;
        if (!start) return;
        const widest = Math.max(MIN_COLUMN, start.total - MIN_COLUMN);
        const width = Math.min(
          widest,
          Math.max(MIN_COLUMN, start.website + event.clientX - start.x),
        );
        // From the width shown, not the shift at the press: the style holds
        // Website inside its limits, so that shift can be further out.
        onShift(width - (start.total / 2 - HALF_DIFFERENCE));
      }}
      onPointerUp={() => {
        drag.current = null;
      }}
      onPointerCancel={() => {
        drag.current = null;
      }}
    />
  );
}

function Tree({ visible, selected, list, ...rest }: TreeProps) {
  const { edit, bridge, onSelect, searching } = rest;
  // How far a drag of the border has moved Website from where it starts; not
  // kept: a page shown again starts from the default (Mac sets the widths
  // once per opened page, BMV:442-462).
  const [shift, setShift] = useState(0);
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
        if (!searching && current?.folder && current.expanded !== expanded) {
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
      style={
        shift === 0 ? undefined : ({ '--column-shift': `${shift.toString()}px` } as CSSProperties)
      }
      onKeyDown={onKeyDown}
    >
      <div role="row" className="bookmarks-heads">
        <span role="columnheader">{t('bookmarkManager.column.websiteTitle')}</span>
        <span role="columnheader">{t('bookmarkManager.column.addressTitle')}</span>
        <ColumnHandle onShift={setShift} />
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
  if (
    event.target instanceof Element &&
    event.target.closest('.bookmarks-list, .bookmarks-menu, .bookmarks-search')
  ) {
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
    query: '',
    selected: null,
    menu: null,
    edit: null,
    reveal: null,
    revealed: null,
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
  const { tree, query, selected, menu, edit, revealed } = state;
  const visible = useMemo(() => (tree ? shownRows(tree.rows, query) : []), [tree, query]);
  const searching = query.trim() !== '';
  const menuRow = menu && tree?.rows.find((row) => row.guid === menu.guid);
  // Mac BookmarkManagerViewController.swift:1077-1118: a bookmark found by a
  // search is selected, shown and given the keyboard in its folder, once the
  // client has opened every folder above it.
  useEffect(() => {
    if (!revealed) return;
    document.getElementById(rowId(revealed.guid))?.scrollIntoView({ block: 'nearest' });
    focusList();
  }, [revealed, focusList]);
  const showInFolder = (row: BookmarkRow) => {
    if (!tree) return;
    for (const folder of ancestorsOf(tree.rows, row.guid)) {
      if (!folder.expanded)
        bridge.send({ type: 'bookmarks_expand', guid: folder.guid, expanded: true });
    }
    setState((before) => withReveal(before, row.guid));
  };
  // Mac :654-658: a folder is made in the tree, not in a search.
  const leaveSearch = () => {
    setState((before) => withQuery(before, ''));
  };
  // Mac BookmarkManagerViewController.swift:648-652: first in the selected
  // folder, else last at the top level.
  const newFolder = () => {
    focusList();
    const parent = tree?.rows.find((row) => row.folder && row.guid === selected);
    leaveSearch();
    bridge.send({
      type: 'bookmarks_new_folder',
      parent: parent?.guid ?? '',
      first: parent !== undefined,
    });
  };
  return (
    <main className="bookmarks-page">
      <header className="bookmarks-header">
        <div className="bookmarks-heading">
          <h1 className="bookmarks-title">{t('bookmarkManager.header.title')}</h1>
          {tree?.space && <SpaceName space={tree.space} />}
        </div>
        {tree && (
          <div className="bookmarks-controls">
            <div className="bookmarks-search">
              <span className="bookmarks-search-icon" aria-hidden="true" />
              <input
                type="search"
                value={query}
                placeholder={t('bookmarkManager.header.searchPlaceholder')}
                aria-label={t('bookmarkManager.header.searchPlaceholder')}
                onChange={(event) => {
                  setState((before) => withQuery(before, event.target.value));
                }}
              />
            </div>
            <button
              type="button"
              className="bookmarks-new-folder"
              tabIndex={-1}
              title={t('bookmarkManager.header.newFolderAction')}
              onClick={newFolder}
            >
              <span className="bookmarks-new-folder-text">
                {t('bookmarkManager.header.newFolderAction')}
              </span>
              <svg className="bookmarks-new-folder-icon" viewBox="0 0 16 16" aria-hidden="true">
                <path d="M1.5 4.5v8h13v-7h-7l-1.5-1.5h-4.5zM8 7.5v3.5M6.25 9.25h3.5" />
              </svg>
            </button>
          </div>
        )}
      </header>
      {tree?.rows.length === 0 && !searching && (
        <p className="bookmarks-empty">{t('bookmarkManager.emptyState.message')}</p>
      )}
      {tree && searching && visible.length === 0 && (
        <p className="bookmarks-empty">{t('bookmarkManager.search.emptyState')}</p>
      )}
      {tree && tree.rows.length > 0 && !(searching && visible.length === 0) && (
        <IconContext.Provider value={icons}>
          <Tree
            visible={visible}
            searching={searching}
            selected={selected}
            edit={edit}
            list={list}
            bridge={bridge}
            onSelect={(guid) => {
              setState((before) => ({ ...before, selected: guid, reveal: null }));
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
            leaveSearch();
            bridge.send({ type: 'bookmarks_new_folder', parent: menuRow.guid, first: false });
          }}
          onOpenInNewTab={() => {
            bridge.send({ type: 'bookmarks_open_new_tab', guids: [menuRow.guid] });
          }}
          onEdit={() => {
            bridge.send({ type: 'bookmarks_editor', guid: menuRow.guid });
          }}
          onShowInFolder={
            searching
              ? () => {
                  showInFolder(menuRow);
                }
              : null
          }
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
