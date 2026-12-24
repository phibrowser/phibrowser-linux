// Copyright 2026 Phinomenon Inc.
// Licensed under the Apache License, Version 2.0; see the LICENSE file.

import { useEffect, useLayoutEffect, useRef } from 'react';
import { copyToClipboard } from '../app/clipboard';
import type { BookmarkRow } from '../bridge/bookmarks-protocol';
import { t } from './i18n';
import { shownAddress } from './model';

interface MenuItem {
  readonly label: string;
  readonly run: () => void;
}

/** What a menu asks the page to do with its row. */
export interface RowActions {
  readonly onRename: () => void;
  readonly onNewFolder: () => void;
  readonly onOpenInNewTab: () => void;
  readonly onEdit: () => void;
  /** Null outside a search, where a bookmark is in its folder. */
  readonly onShowInFolder: (() => void) | null;
  readonly onDelete: () => void;
}

/**
 * What the menu of one row offers (Mac BookmarkManagerViewController.swift:
 * 705-811), as far as it works here. In a search a bookmark also has "Show in
 * Folder", after "Open in New Tab" (:797-806). A split bookmark copies its first two
 * addresses only, also with more pages, has no one name to edit, and no
 * "Edit...": the editor here is for one page.
 */
function menuItems(row: BookmarkRow, actions: RowActions): MenuItem[] {
  const rename = {
    label: t('sidebar.bookmarkContextMenu.renameAction'),
    run: actions.onRename,
  };
  const remove = {
    label: t('sidebar.bookmarkContextMenu.deleteAction'),
    run: actions.onDelete,
  };
  if (row.folder) {
    return [
      rename,
      {
        label: t('sidebar.bookmarkContextMenu.newNestedFolderAction'),
        run: actions.onNewFolder,
      },
      remove,
    ];
  }
  // In the click itself, the user gesture the clipboard needs; phi:// for
  // chrome:// (:1120-1128).
  const copy = (label: string, url: string): MenuItem => ({
    label,
    run: () => {
      copyToClipboard(shownAddress(url));
    },
  });
  const openItems = [
    {
      label: t('sidebar.bookmarkContextMenu.openInNewTabAction'),
      run: actions.onOpenInNewTab,
    },
    ...(actions.onShowInFolder
      ? [
          {
            label: t('bookmarkManager.contextMenu.showInFolderAction'),
            run: actions.onShowInFolder,
          },
        ]
      : []),
  ];
  const second = row.panes[0];
  if (!second) {
    return [
      copy(t('sidebar.bookmarkContextMenu.copyLinkAction'), row.url),
      rename,
      { label: t('sidebar.bookmarkContextMenu.editAction'), run: actions.onEdit },
      ...openItems,
      remove,
    ];
  }
  return row.layout === 'horizontal'
    ? [
        copy(t('sidebar.bookmarkContextMenu.copyTopPrimaryUrl'), row.url),
        copy(t('sidebar.bookmarkContextMenu.copyBottomSecondaryUrl'), second.url),
        ...openItems,
        remove,
      ]
    : [
        copy(t('sidebar.bookmarkContextMenu.copyLeftPrimaryUrl'), row.url),
        copy(t('sidebar.bookmarkContextMenu.copyRightSecondaryUrl'), second.url),
        ...openItems,
        remove,
      ];
}

/** How far the menu stays from the window's edges. */
const EDGE = 8;

/**
 * The menu of `row`, at the pressed point but inside the window.
 * It has the keyboard while it is there; `onGone` gives it back.
 */
export function RowMenu({
  row,
  at,
  onClose,
  onGone,
  ...actions
}: RowActions & {
  readonly row: BookmarkRow;
  readonly at: { readonly x: number; readonly y: number };
  readonly onClose: () => void;
  readonly onGone: () => void;
}) {
  const menu = useRef<HTMLDivElement>(null);
  const entries = () => [
    ...(menu.current?.querySelectorAll<HTMLElement>('[role="menuitem"]') ?? []),
  ];

  useLayoutEffect(() => {
    const element = menu.current;
    if (!element) return;
    const { width, height } = element.getBoundingClientRect();
    const inside = (value: number, size: number, edge: number) =>
      `${String(Math.max(EDGE, Math.min(value, edge - size - EDGE)))}px`;
    element.style.left = inside(at.x, width, window.innerWidth);
    element.style.top = inside(at.y, height, window.innerHeight);
  }, [at]);

  useLayoutEffect(() => {
    entries()[0]?.focus();
    return onGone;
  }, [onGone]);

  // A press elsewhere closes it, one outside the page too: the page then
  // loses the keyboard.
  useEffect(() => {
    const onDown = (event: MouseEvent) => {
      if (event.target instanceof Node && menu.current?.contains(event.target)) return;
      onClose();
    };
    document.addEventListener('mousedown', onDown);
    window.addEventListener('blur', onClose);
    window.addEventListener('resize', onClose);
    return () => {
      document.removeEventListener('mousedown', onDown);
      window.removeEventListener('blur', onClose);
      window.removeEventListener('resize', onClose);
    };
  }, [onClose]);

  const move = (step: number) => {
    const items = entries();
    const index = items.findIndex((item) => item === document.activeElement);
    const next = index < 0 && step < 0 ? -1 : (index + step) % items.length;
    items.at(next)?.focus();
  };
  return (
    <div
      ref={menu}
      className="bookmarks-menu"
      role="menu"
      aria-label={row.title}
      tabIndex={-1}
      onKeyDown={(event) => {
        if (event.key === 'ArrowDown') move(1);
        else if (event.key === 'ArrowUp') move(-1);
        else if (event.key === 'Escape' || event.key === 'Tab') onClose();
        else return;
        event.preventDefault();
      }}
    >
      {menuItems(row, actions).map(({ label, run }) => (
        <button
          key={label}
          type="button"
          role="menuitem"
          tabIndex={-1}
          onClick={() => {
            onClose();
            run();
          }}
        >
          {label}
        </button>
      ))}
    </div>
  );
}
