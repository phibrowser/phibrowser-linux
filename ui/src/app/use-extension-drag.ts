// Copyright 2026 Phinomenon Inc.
// Licensed under the Apache License, Version 2.0; see the LICENSE file.

import {
  useCallback,
  useEffect,
  useLayoutEffect,
  useMemo,
  useRef,
  useState,
  useSyncExternalStore,
  type RefObject,
} from 'react';
import type { ClientStore, ExtensionItem, ExtensionsState } from '../bridge';
import {
  anchorAt,
  EXTENSION_DRAG_TYPE,
  ICON_STEP,
  extensionOrder,
  forcePinnedLast,
  type ExtensionAnchor,
} from './extension-drag';
import { tookKeyboard } from './press-keyboard';
import { reducedMotion } from './use-pin-drag';

/** Mac HeaderExtensionsView.swift:370. */
const SLIDE = { duration: 120, easing: 'ease-in-out' } as const;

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

/** The icons of `pinned` that a place with room for `fitting` shows (Mac HeaderTrailingArea.swift:134). */
const shownOf = (pinned: readonly ExtensionItem[], fitting: number): readonly ExtensionItem[] =>
  pinned.filter((item) => item.visible).slice(0, fitting);

function samePins(a: readonly ExtensionItem[], b: readonly ExtensionItem[]): boolean {
  return (
    a.length === b.length &&
    a.every((item, at) => item.id === b[at]?.id && item.force_pinned === b[at].force_pinned)
  );
}

/**
 * A place's icons as the source and the target of a pinned extension's drag
 * (HTML5 drag and drop): the icons in the order to show, the one whose slot is
 * to be empty, and which can be dragged: none in an Incognito window or Space,
 * nor one pinned by policy, and those stay at the end (Mac
 * SideAddressBar.swift:619, HeaderExtensionsView.swift:360, :604-608,
 * ExtensionManager.swift:135-141, :475). The other icons take their new places
 * as the pointer passes over them. Only a drop on the icons the drag began on
 * acts (ExtensionManager.swift:178-188), by one `extension_move`: a web page
 * that accepts the drag makes dragend say "move" as well.
 */
export function useExtensionDrag({
  client,
  group,
  fitting,
  onDragging,
}: {
  readonly client: ClientStore;
  /** The element around the icons, which takes the drag. */
  readonly group: RefObject<HTMLElement | null>;
  /** How many icons the place has room for, from the first. */
  readonly fitting: number;
  /** Called at the start of a drag and at its end; the same function each time. */
  readonly onDragging?: ((dragging: boolean) => void) | undefined;
}): {
  readonly icons: readonly ExtensionItem[];
  readonly hidden: string | null;
  readonly canDrag: (item: ExtensionItem) => boolean;
} {
  const extensions = useSyncExternalStore(client.subscribe, () => client.getState().extensions);
  const incognito = useSyncExternalStore(client.subscribe, () => {
    const { window, spaces } = client.getState();
    const current = spaces?.items.find((space) => space.id === spaces.current);
    return window?.mode === 'incognito' || current?.kind === 'incognito';
  });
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
  const icons = useMemo(() => shownOf(pinned, fitting), [pinned, fitting]);
  const latest = useRef({ extensions, listed, fitting });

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
    onDragging?.(false);
  }, [stop, onDragging]);

  useLayoutEffect(() => {
    const was = latest.current.listed;
    latest.current = { extensions, listed, fitting };
    // No dragend comes from an element that is gone.
    if (drag.current?.element.isConnected === false) end();
    // Mac ExtensionManager.swift:142-153.
    else if (drag.current && !drag.current.ended && !samePins(was, listed)) stop('off');
    // `icons`: the preview's end can take the dragged one away too.
  }, [extensions, listed, fitting, icons, stop, end]);

  useEffect(() => {
    const node = group.current;
    if (!node) return undefined;
    let pressTook = false;
    const onPress = (event: MouseEvent) => {
      pressTook = tookKeyboard(event);
    };
    // The focus that a press on an icon that can be dragged gives it goes when the
    // press is over, not before: Blink drops a press whose focus moves on while
    // it is being set. The keyboard's own focus stays.
    const onPressOver = () => {
      const focused = document.activeElement;
      if (
        focused instanceof HTMLElement &&
        node.contains(focused) &&
        !focused.matches(':focus-visible')
      ) {
        focused.blur();
      }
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
      onDragging?.(true);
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
      const { listed: from, fitting: room } = latest.current;
      const shown = shownOf(orderOf(from, id, dragged.anchor), room);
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
    window.addEventListener('pointerup', onPressOver);
    window.addEventListener('pointercancel', onPressOver);
    return () => {
      end();
      window.removeEventListener('pointerup', onPressOver);
      window.removeEventListener('pointercancel', onPressOver);
      node.removeEventListener('mousedown', onPress);
      node.removeEventListener('dragstart', onDragStart);
      node.removeEventListener('dragenter', onOver);
      node.removeEventListener('dragover', onOver);
      node.removeEventListener('dragleave', onLeave);
      node.removeEventListener('drop', onDrop);
      node.removeEventListener('dragend', end);
    };
  }, [client, group, onDragging, stop, end]);

  const reorders = !incognito && forcePinnedLast(pinned);
  return { icons, hidden, canDrag: (item) => reorders && !item.force_pinned };
}

/**
 * The web header's icons slide to their new places (Mac
 * HeaderExtensionsView.swift:370); the address row's do not
 * (SideAddressBar.swift:535-555).
 */
export function useIconSlide(
  group: RefObject<HTMLElement | null>,
  icons: readonly ExtensionItem[],
  slides: boolean,
): void {
  const before = useRef(icons);
  useLayoutEffect(() => {
    const was = before.current;
    before.current = icons;
    // With another number of icons the group itself has moved.
    if (!slides || was.length !== icons.length || reducedMotion()) return;
    const buttons = group.current?.querySelectorAll<HTMLElement>('.extension-action') ?? [];
    for (const [to, button] of buttons.entries()) {
      const from = was.findIndex((item) => item.id === icons[to]?.id);
      if (from < 0 || from === to || typeof button.animate !== 'function') continue;
      const offset = `translateX(${String((from - to) * ICON_STEP)}px)`;
      button.animate([{ transform: offset }, { transform: 'none' }], SLIDE);
    }
  }, [group, icons, slides]);
}
