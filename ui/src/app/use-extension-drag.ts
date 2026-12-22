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
import type { ClientStore, ExtensionItem, ExtensionsState } from '../bridge';
import {
  anchorAt,
  EXTENSION_DRAG_TYPE,
  extensionOrder,
  type ExtensionAnchor,
} from './extension-drag';
import { tookKeyboard } from './press-keyboard';

/** The order the icons show for a drag, until it ends without a drop. */
interface Preview {
  readonly id: string;
  readonly anchor: ExtensionAnchor;
  /** After our own drop: the list it was dropped on; the next one ends the preview. */
  readonly dropped?: ExtensionsState | undefined;
}

/** The drag in progress, until its dragend. */
interface Drag {
  readonly id: string;
  /** What the browser drags: its dragend comes from here. */
  readonly element: Element;
  /** The frame that empties the slot. */
  readonly frame: number;
  /**
   * Where it goes, null while it is off the icons: read here, not from what is
   * drawn, which may be one event behind.
   */
  readonly anchor: ExtensionAnchor | null;
  /** The press took the keyboard from the web page. */
  readonly tookKeyboard: boolean;
  /** Dropped here, or off since the pinned order changed: only the dragend is still to come. */
  readonly ended: 'dropped' | 'off' | undefined;
}

const pinnedOf = (extensions: ExtensionsState | undefined): readonly ExtensionItem[] =>
  (extensions?.items ?? []).filter((item) => item.pinned);

/** `listed` with `id` at `anchor`; as it is without one, or when it may not go there. */
function orderOf(listed: readonly ExtensionItem[], id: string, anchor: ExtensionAnchor | null) {
  return (anchor && extensionOrder(listed, id, anchor)) ?? listed;
}

function samePins(a: readonly ExtensionItem[], b: readonly ExtensionItem[]): boolean {
  return (
    a.length === b.length &&
    a.every((item, at) => item.id === b[at]?.id && item.force_pinned === b[at].force_pinned)
  );
}

/**
 * The address row's icons as the source and the target of a pinned extension's
 * drag (HTML5 drag and drop): the pinned extensions in the order to show and
 * the one whose slot is to be empty. The other icons take their new places at
 * once as the pointer passes over them (Mac SideAddressBar.swift:535-555). Only
 * a drop on the icons acts, by one `extension_move`: a web page that accepts the
 * drag makes dragend say "move" as well.
 */
export function useExtensionDrag({
  client,
  group,
  extensions,
  onDragging,
}: {
  readonly client: ClientStore;
  /** The element around the icons, which takes the drag. */
  readonly group: RefObject<HTMLElement | null>;
  readonly extensions: ExtensionsState | undefined;
  /** Called at the start of a drag and at its end; the same function each time. */
  readonly onDragging: (dragging: boolean) => void;
}): { readonly pinned: readonly ExtensionItem[]; readonly hidden: string | null } {
  const drag = useRef<Drag | null>(null);
  const [preview, setPreview] = useState<Preview | null>(null);
  const [hidden, setHidden] = useState<string | null>(null);
  const listed = useMemo(() => pinnedOf(extensions), [extensions]);
  const pinned = useMemo(
    () =>
      preview && (preview.dropped === undefined || preview.dropped === extensions)
        ? orderOf(listed, preview.id, preview.anchor)
        : listed,
    [listed, preview, extensions],
  );
  const latest = useRef({ extensions, listed });

  /** Nothing more is previewed or dropped; the browser may still drag. */
  const stop = useCallback((ended: Drag['ended']) => {
    if (!drag.current) return;
    cancelAnimationFrame(drag.current.frame);
    // The preview of our own drop stays until the next list.
    if (drag.current.ended !== 'dropped') setPreview(null);
    setHidden(null);
    drag.current = { ...drag.current, ended };
  }, []);
  const end = useCallback(() => {
    if (!drag.current) return;
    stop(drag.current.ended);
    drag.current = null;
    onDragging(false);
  }, [stop, onDragging]);

  useLayoutEffect(() => {
    const was = latest.current.listed;
    latest.current = { extensions, listed };
    // No dragend comes from an element that is gone.
    if (drag.current?.element.isConnected === false) end();
    // Mac ExtensionManager.swift:142-153.
    else if (drag.current && !drag.current.ended && !samePins(was, listed)) stop('off');
  }, [extensions, listed, stop, end]);

  useEffect(() => {
    const node = group.current;
    if (!node) return undefined;
    let pressTook = false;
    const onPress = (event: MouseEvent) => {
      pressTook = tookKeyboard(event);
    };
    const onDragStart = (event: DragEvent) => {
      const element =
        event.target instanceof Element ? event.target.closest('.extension-action') : null;
      const id = element?.getAttribute('data-extension-id');
      if (!element || !id || !event.dataTransfer) return;
      event.dataTransfer.setData(EXTENSION_DRAG_TYPE, '');
      event.dataTransfer.effectAllowed = 'move';
      end();
      setPreview(null);
      onDragging(true);
      // After the drag image was taken.
      const frame = requestAnimationFrame(() => {
        setHidden(id);
      });
      drag.current = {
        id,
        element,
        frame,
        anchor: null,
        tookKeyboard: pressTook,
        ended: undefined,
      };
    };
    /** The drag of one of these icons, when `event` carries its marker. */
    const ownDrag = (event: DragEvent): Drag | null =>
      drag.current?.ended === undefined && event.dataTransfer?.types.includes(EXTENSION_DRAG_TYPE)
        ? drag.current
        : null;
    /** Takes `dragged` to the page's `x`; false when it may not go there. */
    const moveTo = (dragged: Drag, x: number): boolean => {
      const { id } = dragged;
      const { listed: from } = latest.current;
      const shown = orderOf(from, id, dragged.anchor).filter((item) => item.visible);
      const anchor = anchorAt(shown, x - node.getBoundingClientRect().left);
      // Over the slot it is in: nothing changes (Mac ExtensionManager.swift:189-194).
      if (anchor?.target === id) return true;
      if (!anchor || !extensionOrder(from, id, anchor)) return false;
      drag.current = { ...dragged, anchor };
      setPreview({ id, anchor });
      return true;
    };
    // Accepted also where nothing changes: the browser answers each update with
    // the previous one's result, and a Wayland compositor decides the drop by
    // the last answer it got.
    const onOver = (event: DragEvent) => {
      const dragged = ownDrag(event);
      if (!dragged || !event.dataTransfer || !moveTo(dragged, event.clientX)) return;
      event.preventDefault();
      event.dataTransfer.dropEffect = 'move';
    };
    const onLeave = (event: DragEvent) => {
      const dragged = ownDrag(event);
      // Fired between the icons too.
      const to = event.relatedTarget;
      if (!dragged || (to instanceof Node && node.contains(to))) return;
      drag.current = { ...dragged, anchor: null };
      setPreview(null);
    };
    const onDrop = (event: DragEvent) => {
      // The browser gives the page that is dropped on the keyboard: back to the
      // web page when it was there before the press (press-keyboard.ts).
      if (drag.current?.tookKeyboard) client.send({ type: 'focus_content' });
      const dragged = ownDrag(event);
      if (!dragged) return;
      event.preventDefault();
      // Once more, at the drop's own place (Mac SideAddressBar.swift:1056-1066).
      const taken = moveTo(dragged, event.clientX);
      const anchor = taken ? drag.current?.anchor : null;
      const { extensions: dropped, listed: from } = latest.current;
      stop('dropped');
      if (!anchor || extensionOrder(from, dragged.id, anchor) === from) return;
      client.send({ type: 'extension_move', extension: dragged.id, ...anchor });
      setPreview({ id: dragged.id, anchor, dropped });
    };
    node.addEventListener('mousedown', onPress);
    node.addEventListener('dragstart', onDragStart);
    // Blink's update for an element that comes under the pointer (as the icons
    // make way, or by a quick move) is a dragenter alone.
    node.addEventListener('dragenter', onOver);
    node.addEventListener('dragover', onOver);
    node.addEventListener('dragleave', onLeave);
    node.addEventListener('drop', onDrop);
    node.addEventListener('dragend', end);
    return () => {
      end();
      node.removeEventListener('mousedown', onPress);
      node.removeEventListener('dragstart', onDragStart);
      node.removeEventListener('dragenter', onOver);
      node.removeEventListener('dragover', onOver);
      node.removeEventListener('dragleave', onLeave);
      node.removeEventListener('drop', onDrop);
      node.removeEventListener('dragend', end);
    };
  }, [client, group, onDragging, stop, end]);

  return { pinned, hidden };
}
