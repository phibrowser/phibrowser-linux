// Copyright 2026 Phinomenon Inc.
// Licensed under the Apache License, Version 2.0; see the LICENSE file.

import { useEffect, useLayoutEffect, useMemo, useRef, useState, type RefObject } from 'react';
import type { SettingsSpace } from './host';
import { rowAt, shownOrder, SPACE_ROW_DRAG_TYPE, type RowLayout } from './space-row-drag';

/**
 * How the rows make way and how the dropped one comes back (Mac
 * SpacesStripView.swift:193, :230-235). Mac's animation does not look at Reduce
 * Motion there, so neither does this one. Mac waits 0.2 s before the dropped
 * row comes back, for the system's drag image to fade; the browser's is gone
 * at the release.
 */
const MOTION = { duration: 150, easing: 'ease-in-out' } as const;

/** The drag in progress. */
interface Drag {
  readonly id: string;
  readonly row: HTMLElement;
  /** The frame that hides the row. */
  readonly frame: number;
  readonly layout: RowLayout;
  /** Where the row is shown. */
  index: number;
}

/** What the list shows for a drag, until it ends without a drop. */
interface Preview {
  readonly id: string;
  readonly index: number;
  /** After a drop: the list it was dropped on; the next one ends the preview. */
  readonly dropped?: readonly SettingsSpace[];
}

/** The rows' layout from the content of `list`, which scrolls, by one of them. */
function measure(list: HTMLElement, row: HTMLElement, index: number): RowLayout {
  const view = list.getBoundingClientRect();
  const box = row.getBoundingClientRect();
  return {
    left: box.left - view.left,
    right: box.right - view.left,
    top: box.top - view.top + list.scrollTop - index * box.height,
    height: box.height,
  };
}

/**
 * The list's rows as the source and the target of a row's drag (HTML5 drag and
 * drop). `card` takes the drop, all of it (Mac SpacesSettingsView.swift:
 * 206-219); `list` is the box in it whose children are the rows, each with its
 * Space's id in `data-space-id`. Returns the order to show, whether a drag is
 * in progress, and the Space whose row is to be hidden, its place kept (Mac
 * :315-318). `onGrab` is told the Space at the start (Mac :309), `onMove` the
 * Space dropped and the one after it, '' for none, when the order changed. Only
 * the card's own drop does that: a web page that takes the drag makes dragend
 * say "move" as well. Any other end shows the list as it is.
 */
export function useSpaceRowDrag({
  card,
  list,
  spaces,
  onGrab,
  onMove,
}: {
  readonly card: RefObject<HTMLElement | null>;
  readonly list: RefObject<HTMLElement | null>;
  readonly spaces: readonly SettingsSpace[];
  readonly onGrab: (id: string) => void;
  readonly onMove: (id: string, beforeId: string) => void;
}): {
  readonly shown: readonly SettingsSpace[];
  readonly dragging: boolean;
  readonly hidden: string | null;
} {
  const drag = useRef<Drag | null>(null);
  const [preview, setPreview] = useState<Preview | null>(null);
  const [hidden, setHidden] = useState<string | null>(null);
  const previewing =
    preview !== null && (preview.dropped === undefined || preview.dropped === spaces);
  const shown = useMemo(
    () => (previewing ? shownOrder(spaces, preview.id, preview.index) : spaces),
    [previewing, preview, spaces],
  );
  const latest = useRef({ spaces, shown, onGrab, onMove });
  useLayoutEffect(() => {
    latest.current = { spaces, shown, onGrab, onMove };
  });

  useLayoutEffect(() => {
    // The dragged Space is gone: the drag ends here; no dragend comes from an
    // element that is gone.
    const source = drag.current;
    if (!source || spaces.some((space) => space.id === source.id)) return;
    cancelAnimationFrame(source.frame);
    drag.current = null;
    setPreview(null);
    setHidden(null);
  }, [spaces]);

  useEffect(() => {
    const target = card.current;
    if (!target) return undefined;
    /** Ends the drag; what it was, null for none. */
    const finish = (): Drag | null => {
      const ended = drag.current;
      if (ended) cancelAnimationFrame(ended.frame);
      drag.current = null;
      return ended;
    };
    /** The list's own drag, which the card accepts everywhere. */
    const accept = (event: DragEvent): Drag | null => {
      if (!drag.current || !event.dataTransfer?.types.includes(SPACE_ROW_DRAG_TYPE)) return null;
      event.preventDefault();
      return drag.current;
    };
    const onStart = (event: DragEvent) => {
      if (!(event.target instanceof Element) || !event.dataTransfer || !list.current) return;
      if (event.target.closest('select, input')) {
        event.preventDefault();
        return;
      }
      const row = event.target.closest<HTMLElement>('.space-row');
      const id = row?.dataset['spaceId'];
      const index = latest.current.shown.findIndex((space) => space.id === id);
      if (!row || id === undefined || index < 0) return;
      event.dataTransfer.setData(SPACE_ROW_DRAG_TYPE, '');
      event.dataTransfer.effectAllowed = 'move';
      finish();
      // The browser takes the drag image after this event: the row is hidden
      // a frame later.
      const frame = requestAnimationFrame(() => {
        setHidden(id);
      });
      drag.current = { id, row, frame, index, layout: measure(list.current, row, index) };
      setPreview({ id, index });
      latest.current.onGrab(id);
    };
    // Also for a dragenter: the browser's update for an element that comes
    // under the pointer (as the rows make way, or by a quick move) is that
    // alone, and on Wayland nothing follows while the pointer rests.
    const onOver = (event: DragEvent) => {
      const source = accept(event);
      if (!source || !event.dataTransfer || !list.current) return;
      event.dataTransfer.dropEffect = 'move';
      const view = list.current.getBoundingClientRect();
      // Over the title or the toolbar: rows scrolled out of view lie there.
      if (event.clientY < view.top || event.clientY >= view.bottom) return;
      const index = rowAt(
        source.layout,
        latest.current.spaces.length,
        event.clientX - view.left,
        event.clientY - view.top + list.current.scrollTop,
      );
      if (index === null || index === source.index) return;
      source.index = index;
      setPreview({ id: source.id, index });
    };
    const onDrop = (event: DragEvent) => {
      if (!accept(event)) return;
      const source = finish();
      if (!source) return;
      const { id, index, row } = source;
      const { spaces: stored, onMove: move } = latest.current;
      const order = shownOrder(stored, id, index);
      if (order === stored) {
        setPreview(null);
      } else {
        setPreview({ id, index, dropped: stored });
        move(id, order[order.findIndex((space) => space.id === id) + 1]?.id ?? '');
      }
      setHidden(null);
      if (typeof row.animate === 'function') {
        row.animate([{ opacity: 0 }, { opacity: 1 }], MOTION);
      }
    };
    const onEnd = () => {
      if (!finish()) return; // After the card's drop.
      setPreview(null);
      setHidden(null);
    };
    target.addEventListener('dragstart', onStart);
    target.addEventListener('dragenter', onOver);
    target.addEventListener('dragover', onOver);
    target.addEventListener('drop', onDrop);
    target.addEventListener('dragend', onEnd);
    return () => {
      finish();
      target.removeEventListener('dragstart', onStart);
      target.removeEventListener('dragenter', onOver);
      target.removeEventListener('dragover', onOver);
      target.removeEventListener('drop', onDrop);
      target.removeEventListener('dragend', onEnd);
    };
  }, [card, list]);

  // The rows slide from the places they had, by their index: a box read now
  // could be in the middle of an earlier slide.
  const before = useRef({ shown, previewing });
  useLayoutEffect(() => {
    const was = before.current;
    before.current = { shown, previewing };
    if (was.shown === shown || !(was.previewing || previewing)) return;
    for (const row of list.current?.querySelectorAll<HTMLElement>('.space-row') ?? []) {
      const own = (space: SettingsSpace) => space.id === row.dataset['spaceId'];
      const from = was.shown.findIndex(own);
      const offset = (from - shown.findIndex(own)) * row.offsetHeight;
      if (from < 0 || offset === 0 || typeof row.animate !== 'function') continue;
      row.animate(
        [{ transform: `translateY(${String(offset)}px)` }, { transform: 'none' }],
        MOTION,
      );
    }
  }, [list, shown, previewing]);

  return { shown, dragging: previewing && preview.dropped === undefined, hidden };
}
