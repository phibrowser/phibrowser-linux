// Copyright 2026 Phinomenon Inc.
// Licensed under the Apache License, Version 2.0; see the LICENSE file.

import { useEffect, useRef, useState, type RefObject } from 'react';
import type { BookmarkRowState, ClientStore } from '../bridge';
import {
  bookmarkSlot,
  isBookmarkable,
  type BookmarkLayout,
  type BookmarkSlot,
} from './bookmark-drag';
import {
  dragOf,
  endSidebarDrag,
  onSidebarDragEnd,
  sidebarDrag,
  startSidebarDrag,
  type SidebarDrag,
} from './sidebar-drag';
import { insideList, isOverBookmarks, span } from './use-tab-drag';

/** The divider under the section, a sibling of it in the tab list. */
function dividerOf(section: Element): Element | null {
  return section.parentElement?.querySelector(':scope > .bm-divider') ?? null;
}

/** The section as bookmark-drag.ts reads it, measured now: the list scrolls. */
function measure(section: Element): BookmarkLayout {
  const header = section.querySelector('.bm-header');
  const divider = dividerOf(section);
  return {
    header: header && span(header),
    rows: Array.from(section.querySelectorAll('.bm-row'), (row) => ({
      guid: row.getAttribute('data-guid') ?? '',
      level: Number(row.getAttribute('aria-level')),
      folder: row.hasAttribute('data-folder'),
      expanded: row.getAttribute('aria-expanded') === 'true',
      ...span(row),
    })),
    divider: divider && span(divider),
  };
}

/**
 * The bookmark section as the source and the target of a bookmark row's drag and
 * as the target of a tab row's, a tab group's and a pinned cell's that
 * isBookmarkable lets in (HTML5 drag and drop); `rows` are the rows drawn,
 * undefined for no section or a folded one. Returns the ref for the section's
 * element, where to draw the drop line in it (null for none) with the level it is
 * indented to, and the closed folder the drop would go into. Only the section's
 * own drop acts, by one `bm_move`, `tab_bookmark`, `group_bookmark` or
 * `pin_bookmark`; the rows change with the client's next slice. No folder opens
 * while the pointer rests on it (Mac
 * SidebarTabListViewController.swift:4292-4301).
 */
export function useBookmarkDrag(
  client: ClientStore,
  shown: boolean,
  rows: readonly BookmarkRowState[] | undefined,
): {
  readonly sectionRef: RefObject<HTMLElement | null>;
  readonly lineTop: number | null;
  readonly lineLevel: number;
  readonly into: string | null;
} {
  const sectionRef = useRef<HTMLElement>(null);
  const slot = useRef<BookmarkSlot | null>(null);
  const [lineTop, setLineTop] = useState<number | null>(null);
  const [lineLevel, setLineLevel] = useState(1);
  const [into, setInto] = useState<string | null>(null);
  // Apart from the section's own listeners: the drag also ends with the section.
  useEffect(
    () =>
      onSidebarDragEnd(() => {
        slot.current = null;
        setLineTop(null);
        setInto(null);
      }),
    [],
  );
  useEffect(() => {
    const section = sectionRef.current;
    // The divider is outside the section, so the list around both is the target.
    const list = section?.parentElement;
    if (!shown || !section || !list) return undefined;
    let pressedControl = false;
    const show = (next: BookmarkSlot | null) => {
      slot.current = next;
      setInto(next?.kind === 'into' ? next.parent : null);
      if (next?.kind !== 'line') {
        setLineTop(null);
        return;
      }
      // 2 px high, centred on the edge between the two rows.
      setLineTop(next.lineY - section.getBoundingClientRect().top - 1);
      setLineLevel(next.level);
    };
    // Mac: a press on the row's close button is the button's own
    // (BookmarkCellView.swift:1086, an NSButton), so it starts no drag.
    const onDown = (event: MouseEvent) => {
      pressedControl = event.target instanceof Element && event.target.closest('button') !== null;
    };
    const onStart = (event: DragEvent) => {
      const row = event.target;
      if (!(row instanceof Element) || !row.matches('.bm-row[draggable="true"]')) return;
      if (pressedControl || !event.dataTransfer) {
        event.preventDefault();
        return;
      }
      const guid = row.getAttribute('data-guid') ?? '';
      startSidebarDrag(event.dataTransfer, { kind: 'bookmark', guid });
    };
    // For now no split row and no tab group that holds a split (Mac makes one
    // bookmark of the split, BookmarkSectionController.swift:172-184,
    // BrowserState.swift:9252-9265).
    const takes = (dragged: SidebarDrag) => {
      const { pinned, tabs } = client.getState();
      if (dragged.kind === 'pin') return isBookmarkable(pinned?.items, dragged.guid);
      if (dragged.kind === 'group')
        return !tabs?.items.some(({ group, split }) => group === dragged.id && split !== undefined);
      return dragged.kind !== 'tab' || !dragged.split;
    };
    const onOver = (event: DragEvent) => {
      const dragged = dragOf(event);
      if (!dragged || !event.dataTransfer) return;
      // Over the tab rows, which are the list's, or not a drag for the section.
      if (!isOverBookmarks(list, event, dragged.kind) || !takes(dragged)) {
        show(null);
        return;
      }
      // Accepted also where nothing lands: use-tab-drag.ts says why.
      event.preventDefault();
      event.dataTransfer.dropEffect = 'move';
      const source = dragged.kind === 'bookmark' ? dragged.guid : null;
      show(bookmarkSlot(measure(section), event.clientY, source));
    };
    // Fired between the list's own children too.
    const onLeave = (event: DragEvent) => {
      if (!insideList(list, event)) show(null);
    };
    const onDrop = (event: DragEvent) => {
      const dragged = dragOf(event);
      if (!dragged) return;
      // A drop among the tab rows is the list's (use-tab-drag.ts), whichever of
      // the two listeners runs first: this one leaves the drag for it to end.
      if (!isOverBookmarks(list, event, dragged.kind)) return;
      event.preventDefault();
      // With no surface named: the grid shows a dropped cell again at once.
      if (!slot.current?.moves) {
        endSidebarDrag();
        return;
      }
      const { kind, parent, before } = slot.current;
      const place = { parent, before_guid: before };
      // Mac: a tab, a tab group or a pinned tab dropped on a closed folder is its
      // first row, a bookmark its last (BookmarkSectionController.swift:183,
      // SidebarTabListViewController.swift:2884-2886, BookmarkModel.swift:909-918).
      const first = kind === 'into' && ({ first: true } as const);
      if (dragged.kind === 'bookmark') {
        client.send({ type: 'bm_move', guid: dragged.guid, ...place });
      } else if (dragged.kind === 'tab') {
        client.send({ type: 'tab_bookmark', id: dragged.id, ...place, ...first });
      } else if (dragged.kind === 'group') {
        client.send({ type: 'group_bookmark', guid: dragged.id, ...place, ...first });
      } else {
        client.send({ type: 'pin_bookmark', guid: dragged.guid, ...place, ...first });
      }
      endSidebarDrag('bookmarks');
    };
    const onEnd = () => {
      endSidebarDrag();
    };
    section.addEventListener('mousedown', onDown, true);
    section.addEventListener('dragstart', onStart);
    section.addEventListener('dragend', onEnd);
    list.addEventListener('dragenter', onOver);
    list.addEventListener('dragover', onOver);
    list.addEventListener('dragleave', onLeave);
    list.addEventListener('drop', onDrop);
    return () => {
      section.removeEventListener('mousedown', onDown, true);
      section.removeEventListener('dragstart', onStart);
      section.removeEventListener('dragend', onEnd);
      list.removeEventListener('dragenter', onOver);
      list.removeEventListener('dragover', onOver);
      list.removeEventListener('dragleave', onLeave);
      list.removeEventListener('drop', onDrop);
    };
  }, [client, shown]);
  // A row no longer listed (deleted, or its folder closed, in another window):
  // the drag ends there, no dragend comes from an element that is gone.
  useEffect(() => {
    const dragged = sidebarDrag();
    if (dragged?.kind === 'bookmark' && !rows?.some((row) => row.guid === dragged.guid)) {
      endSidebarDrag();
    }
  }, [rows]);
  return { sectionRef, lineTop, lineLevel, into };
}
