// Copyright 2026 Phinomenon Inc.
// Licensed under the Apache License, Version 2.0; see the LICENSE file.

import {
  useCallback,
  useEffect,
  useLayoutEffect,
  useMemo,
  useRef,
  useState,
  type RefObject,
} from 'react';
import type { ClientStore, SpaceItem, SpacesState } from '../bridge';
import type { Point } from './hover-card-place';
import { isStored, pipAt, SPACE_DRAG_TYPE, spaceOrder, storedAfter } from './space-drag';
import { STEP } from './strip-scroll';

/**
 * How the pips make way, with Reduce Motion on too (Mac
 * SpacesStripRowView.swift:44-50, :183-189), and how the dropped one flies in:
 * there Mac leaves the time to AppKit (SpacesStripView.swift:502-508).
 */
const REORDER = { duration: 150, easing: 'ease-in-out' } as const;

interface SpaceDragOptions {
  readonly client: ClientStore;
  /** The element that takes the drag. */
  readonly strip: RefObject<HTMLElement | null>;
  /** The part of it that shows the row. */
  readonly viewport: RefObject<HTMLElement | null>;
  readonly spaces: SpacesState | undefined;
  /** The create form is open: nothing moves (Mac SpacesStripRowView.swift:413-421). */
  readonly creating: boolean;
  /** Called at the start of a drag; the same function each time. */
  readonly onStart: () => void;
}

/** What the strip shows for a drag, until the drag ends without a drop. */
interface Preview {
  readonly id: string;
  readonly index: number;
  /** After our own drop: the list it was dropped on; the next one ends the preview. */
  readonly dropped?: SpacesState;
}

/** The drag in progress, until its dragend. */
interface Drag {
  readonly id: string;
  /** Where on the pip the pointer holds it. */
  readonly grab: Point;
  /** What the browser drags: its dragend comes from here. */
  readonly element: Element;
  /** The frame that empties the slot. */
  readonly frame: number;
  /**
   * Its place, null until it was over one: read here, not from what is drawn,
   * which may be one event behind.
   */
  readonly index: number | null;
  /** Our own drop came: only the dragend is still to come. */
  readonly dropped: boolean;
}

/** A pip let go on the strip, and where the drag image's corner was in the page. */
export interface Landing extends Point {
  readonly id: string;
}

/**
 * The strip as the source and the target of a stored Space's drag (HTML5 drag
 * and drop): the Spaces in the order to show, the one whose slot is to be
 * empty, whether a drag is on (until the drop or its end elsewhere) and the
 * last drop. The other pips make way as the pointer passes over them (Mac
 * SpacesStripRowView.swift:1040-1047). Only the strip's own drop acts, by one
 * `space_move`: a web page that accepts the drag makes dragend say "move" as
 * well.
 */
export function useSpaceDrag({
  client,
  strip,
  viewport,
  spaces,
  creating,
  onStart,
}: SpaceDragOptions): {
  readonly shown: readonly SpaceItem[] | undefined;
  readonly hidden: string | null;
  readonly dragging: boolean;
  readonly landing: Landing | null;
} {
  const items = spaces?.items;
  const drag = useRef<Drag | null>(null);
  const [preview, setPreview] = useState<Preview | null>(null);
  const [hidden, setHidden] = useState<string | null>(null);
  const [dragging, setDragging] = useState(false);
  const [landing, setLanding] = useState<Landing | null>(null);
  const shown = useMemo(
    () =>
      items && preview && (preview.dropped === undefined || preview.dropped === spaces)
        ? spaceOrder(items, preview.id, preview.index)
        : items,
    [items, preview, spaces],
  );
  const latest = useRef(spaces);

  const end = useCallback(() => {
    if (!drag.current) return;
    cancelAnimationFrame(drag.current.frame);
    // The preview of our own drop stays until the next list.
    if (!drag.current.dropped) setPreview(null);
    drag.current = null;
    setHidden(null);
    setDragging(false);
  }, []);

  useLayoutEffect(() => {
    latest.current = spaces;
    const dragged = drag.current;
    // The Space left, or the element the browser drags is gone and sends no
    // dragend.
    if (
      dragged &&
      (creating ||
        !dragged.element.isConnected ||
        !spaces?.items.some((item) => item.id === dragged.id))
    ) {
      end();
    }
  }, [spaces, creating, end]);

  const drawn = items !== undefined;
  useEffect(() => {
    const node = strip.current;
    if (!drawn || !node) return undefined;
    // The pip the button went down on, and where on it. The press switches the
    // Space and centres its pip, so by the dragstart the browser may find
    // another one at that point: the pressed one is dragged (Mac
    // SpacesStripView.swift:428-460, :476-484).
    let pressed: { readonly pip: Element; readonly grab: Point } | null = null;
    const onDown = (event: PointerEvent) => {
      const pip =
        event.button === 0 && event.target instanceof Element
          ? event.target.closest('.space-item[draggable="true"]')
          : null;
      const box = pip?.getBoundingClientRect();
      pressed =
        pip && box
          ? { pip, grab: { x: event.clientX - box.left, y: event.clientY - box.top } }
          : null;
    };
    const onDragStart = (event: DragEvent) => {
      const id = pressed?.pip.getAttribute('data-space-id');
      if (
        !pressed?.pip.isConnected ||
        !id ||
        !event.dataTransfer ||
        !(event.target instanceof Element)
      ) {
        event.preventDefault();
        return;
      }
      const { pip, grab } = pressed;
      event.dataTransfer.setData(SPACE_DRAG_TYPE, '');
      event.dataTransfer.effectAllowed = 'move';
      // The icon alone, where it was under the pointer (Mac
      // SpacesStripView.swift:510-534).
      const icon = pip.firstElementChild;
      if (icon) {
        const from = pip.getBoundingClientRect();
        const to = icon.getBoundingClientRect();
        event.dataTransfer.setDragImage(
          icon,
          grab.x - (to.left - from.left),
          grab.y - (to.top - from.top),
        );
      }
      end();
      setPreview(null);
      setDragging(true);
      onStart();
      // After the drag image was taken.
      const frame = requestAnimationFrame(() => {
        setHidden(id);
      });
      drag.current = { id, grab, element: event.target, frame, index: null, dropped: false };
    };
    /** The strip's own drag in progress, when `event` carries its marker. */
    const ownDrag = (event: DragEvent): Drag | null =>
      drag.current?.dropped === false && event.dataTransfer?.types.includes(SPACE_DRAG_TYPE)
        ? drag.current
        : null;
    const orderOf = (items: readonly SpaceItem[], { id, index }: Drag) =>
      index === null ? items : spaceOrder(items, id, index);
    // Accepted everywhere on the strip, also where nothing changes: the browser
    // answers each update with the previous one's result, and a Wayland
    // compositor decides the drop by the last answer it got.
    const onOver = (event: DragEvent) => {
      const dragged = ownDrag(event);
      if (!dragged || !event.dataTransfer) return;
      event.preventDefault();
      event.dataTransfer.dropEffect = 'move';
      const row = viewport.current;
      if (!row || !latest.current) return;
      const order = orderOf(latest.current.items, dragged);
      const view = {
        left: row.getBoundingClientRect().left,
        width: row.clientWidth,
        scrollLeft: row.scrollLeft,
      };
      const index = pipAt(view, order.length, event.clientX);
      const target = index === null ? undefined : order[index];
      if (index === null || !target || !isStored(target) || target.id === dragged.id) return;
      drag.current = { ...dragged, index };
      setPreview({ id: dragged.id, index });
    };
    const onDrop = (event: DragEvent) => {
      const dragged = ownDrag(event);
      if (!dragged) return;
      event.preventDefault();
      drag.current = { ...dragged, dropped: true };
      cancelAnimationFrame(dragged.frame);
      setHidden(null);
      setDragging(false);
      setLanding({
        id: dragged.id,
        x: event.clientX - dragged.grab.x,
        y: event.clientY - dragged.grab.y,
      });
      const from = latest.current;
      const order = from && orderOf(from.items, dragged);
      if (dragged.index === null || !from || !order || order === from.items) {
        setPreview(null);
        return;
      }
      client.send({
        type: 'space_move',
        space_id: dragged.id,
        before_space_id: storedAfter(order, dragged.id),
      });
      setPreview({ id: dragged.id, index: dragged.index, dropped: from });
    };
    node.addEventListener('pointerdown', onDown);
    node.addEventListener('dragstart', onDragStart);
    // Blink's update for an element that comes under the pointer (as the pips
    // make way, or by a quick move) is a dragenter alone.
    node.addEventListener('dragenter', onOver);
    node.addEventListener('dragover', onOver);
    node.addEventListener('drop', onDrop);
    node.addEventListener('dragend', end);
    return () => {
      end();
      node.removeEventListener('pointerdown', onDown);
      node.removeEventListener('dragstart', onDragStart);
      node.removeEventListener('dragenter', onOver);
      node.removeEventListener('dragover', onOver);
      node.removeEventListener('drop', onDrop);
      node.removeEventListener('dragend', end);
    };
  }, [client, strip, viewport, drawn, onStart, end]);

  // The pips slide from the places they had, by their slots: a box read now
  // could be in the middle of an earlier slide, which runs on beneath the new
  // one. A new list and the create form slide nothing (Mac
  // SpacesStripRowView.swift:339).
  const before = useRef({ items, shown });
  useLayoutEffect(() => {
    const was = before.current;
    before.current = { items, shown };
    if (!shown || !was.shown || was.shown === shown || was.items !== items || creating) return;
    for (const pip of viewport.current?.querySelectorAll<HTMLElement>('[data-space-id]') ?? []) {
      const isPip = (space: SpaceItem) => space.id === pip.dataset['spaceId'];
      const by = (was.shown.findIndex(isPip) - shown.findIndex(isPip)) * STEP;
      if (by !== 0) slideIn(pip, by, 0, 'add');
    }
  }, [viewport, items, shown, creating]);

  return { shown, hidden, dragging, landing };
}

/**
 * Flies the dropped pip from where the drag image was into its slot, which a
 * page cannot do with the image itself (Mac SpacesStripRowView.swift:1051-1060).
 * To be called after what scrolls the row at the end of a drag, for the slot's
 * place.
 */
export function useSpaceLanding(
  viewport: RefObject<HTMLElement | null>,
  landing: Landing | null,
): void {
  useLayoutEffect(() => {
    const track = viewport.current?.firstElementChild;
    if (!track || !landing) return;
    const index = Array.from(track.children).findIndex(
      (pip) => pip.getAttribute('data-space-id') === landing.id,
    );
    const pip = track.children[index];
    // The track's box: the pip's own may be in the middle of a slide.
    const box = track.getBoundingClientRect();
    if (pip) slideIn(pip, landing.x - (box.left + index * STEP), landing.y - box.top, 'replace');
  }, [viewport, landing]);
}

/** Moves `pip` into its slot from `x`, `y` away. */
function slideIn(pip: Element, x: number, y: number, composite: CompositeOperation): void {
  if (typeof pip.animate !== 'function') return;
  const from = `translate(${String(x)}px, ${String(y)}px)`;
  pip.animate([{ transform: from }, { transform: 'none' }], { ...REORDER, composite });
}
