// Copyright 2026 Phinomenon Inc. All rights reserved.
// Licensed under the Apache License, Version 2.0; see the LICENSE file.

import {
  useEffect,
  useEffectEvent,
  useLayoutEffect,
  useRef,
  useState,
  useSyncExternalStore,
  type RefObject,
} from 'react';
import type { ClientEvent, ClientStore, SpacesState } from '../bridge';
import { isAgentImage } from '../bridge/agent-images';
import { AgentMark } from '../shared/AgentMark';
import { bottomSpaceLayout } from './bottom-space-layout';
import { showsProfile } from './hover-card-content';
import { keepPageKeyboard } from './press-keyboard';
import { answerPicker, visiblePart } from './picker-anchor';
import { isMovable, movableAfter, SPACE_DRAG_TYPE, spaceOrder } from './space-drag';
import { PhiIcon } from './PhiIcon';
import type { CardLook } from './SpaceStrip';
import './bottom-space-strip.css';

interface Props {
  readonly client: ClientStore;
  readonly realMove: RefObject<boolean>;
  readonly covered: boolean;
  readonly scrollOffset: RefObject<number>;
  readonly cardLook?: CardLook;
}

export function BottomSpaceStrip(props: Props) {
  const { client } = props;
  const spaces = useSyncExternalStore(client.subscribe, () => client.getState().spaces);
  return spaces && spaces.items.length > 1 ? <Row {...props} spaces={spaces} /> : null;
}

type Position = Pick<MouseEvent, 'clientX' | 'clientY'>;
type Layout = ReturnType<typeof bottomSpaceLayout>;

// Mac: SidebarSpacesStripFooter.swift:518-566. Use the last pointer
// position when the delay expires, without restarting it for each move.
function useBottomCard(
  client: ClientStore,
  spaces: SpacesState,
  id: string | null,
  pointer: RefObject<Position | null>,
  look: CardLook,
) {
  const index = spaces.items.findIndex((space) => space.id === id);
  const space = spaces.items[index];
  const name = space?.name;
  const profile = space && showsProfile(space, spaces.profiles) ? space.profile : '';
  const { accent, dark } = look;
  const warmUntil = useRef(0);
  useEffect(() => {
    if (name === undefined) return;
    let shown = false;
    function show() {
      const point = pointer.current;
      if (!point || name === undefined) return;
      shown = true;
      client.send({
        type: 'space_card',
        name,
        profile,
        index,
        accent,
        dark,
        x: Math.max(0, Math.round(point.clientX)),
        y: Math.max(0, Math.round(point.clientY)),
      });
    }
    const timer = performance.now() < warmUntil.current ? undefined : setTimeout(show, 300);
    if (timer === undefined) show();
    return () => {
      clearTimeout(timer);
      if (shown) {
        warmUntil.current = performance.now() + 100;
        client.send({ type: 'space_card_hide' });
      }
    };
  }, [client, id, index, name, profile, pointer, accent, dark]);
}

function Row({
  client,
  spaces,
  scrollOffset,
  covered,
  realMove,
  cardLook = { accent: '#3aa4d5', dark: false },
}: Props & { readonly spaces: SpacesState }) {
  const { items, current } = spaces;
  const dragging = useRef<{
    id: string;
    frame: number;
    button: Element;
    grabX: number;
    grabY: number;
  } | null>(null);
  const [preview, setPreview] = useState<{
    id: string;
    index: number;
    dropped?: SpacesState;
  } | null>(null);
  const shown =
    preview && (!preview.dropped || preview.dropped === spaces)
      ? spaceOrder(items, preview.id, preview.index)
      : items;
  const strip = useRef<HTMLDivElement>(null);
  const viewport = useRef<HTMLOListElement>(null);
  const [hovered, setHovered] = useState<string | null>(null);
  const pointer = useRef<Position | null>(null);
  const [cardId, setCardId] = useState<string | null>(null);
  const suppressed = useRef<string | null>(null);
  const [pickerOpen, setPickerOpen] = useState(false);

  function hover(event: Position | null, row = layout) {
    const id = event ? (shown[hit(event, row) ?? -1]?.id ?? null) : null;
    if (suppressed.current !== id) suppressed.current = null;
    pointer.current = event ? { clientX: event.clientX, clientY: event.clientY } : null;
    setHovered(id);
    if (id !== hovered || realMove.current)
      setCardId(realMove.current && !suppressed.current ? id : null);
  }
  function suppress(id: string) {
    suppressed.current = id;
    setCardId(null);
  }
  const [layout, setLayout] = useState(() => bottomSpaceLayout(items.length, 0));
  const active = shown.findIndex((item) => item.id === current);
  useLayoutEffect(() => {
    const node = strip.current;
    return () => {
      if (document.hasFocus() && node?.contains(document.activeElement))
        client.send({ type: 'focus_content' });
    };
  }, [client]);
  const count = items.length;
  const ids = JSON.stringify(items.map((item) => [item.id, item.kind]));
  function place(offset: number, reveal: number | null = null) {
    const width = strip.current?.getBoundingClientRect().width;
    if (!width) return null;
    const next = bottomSpaceLayout(count, width, offset, reveal);
    scrollOffset.current = next.offset;
    setLayout(next);
    // Resizing or revealing can move a different slot under a resting
    // pointer. Retire its previous card without starting a new delay.
    if (pointer.current) {
      const id = shown[hit(pointer.current, next) ?? -1]?.id ?? null;
      if (hovered !== id) {
        setHovered(id);
        setCardId(null);
        suppressed.current = null;
      }
    }
    return next;
  }
  // A new list or active Space cancels a drag. Reveal in the published
  // order, even while the previous preview is still being removed.
  const measure = useEffectEvent((resizing: boolean) => {
    const target =
      resizing && dragging.current ? null : items.findIndex((item) => item.id === current);
    place(scrollOffset.current, target);
  });
  useLayoutEffect(() => {
    const node = strip.current;
    if (!node) return;
    measure(false);
    const observer = new ResizeObserver(() => {
      measure(true);
    });
    observer.observe(node);
    return () => {
      observer.disconnect();
    };
  }, [ids, current, scrollOffset]);

  function hit(point: Position, row: Layout = layout) {
    const rect = viewport.current?.getBoundingClientRect();
    if (!rect || point.clientY < rect.top || point.clientY >= rect.bottom) return null;
    return row.indexAt(point.clientX - rect.left);
  }

  // Mac: SidebarSpacesStripFooter.swift:496-509. React's wheel listener
  // is passive. Consume only wheels that belong to an overflowing strip.
  const wheel = useEffectEvent((event: WheelEvent) => {
    if (covered || menu || dragging.current || !layout.maxOffset) return;
    event.preventDefault();
    const { deltaX, deltaY, deltaMode } = event;
    const delta = Math.abs(deltaX) > Math.abs(deltaY) ? deltaX : deltaY;
    const next = place(scrollOffset.current + delta * (deltaMode === 0 ? 1 : 14));
    if (next) hover(event, next);
  });
  useEffect(() => {
    const node = strip.current;
    if (!node) return;
    const onWheel = (event: WheelEvent) => {
      wheel(event);
    };
    node.addEventListener('wheel', onWheel, { passive: false });
    return () => {
      node.removeEventListener('wheel', onWheel);
    };
  }, []);

  // Mac: SpacesStripView.swift:310-331,461-497. Crossing the threshold
  // consumes the click even when the drag never starts.
  const press = useRef<{
    id: string;
    pointer: number;
    x: number;
    y: number;
    moved: boolean;
  } | null>(null);
  useLayoutEffect(() => {
    press.current = null;
    requested.current = null;
    cancelDrag();
  }, [ids, current, covered]);

  function activate(id: string) {
    const live = client.getState().spaces;
    if (covered || menu || dragging.current || live !== spaces || live.current === id) return;
    suppress(id);
    client.send({ type: 'space_select', space_id: id });
  }
  function onDown(event: React.PointerEvent) {
    press.current = null;
    if (
      covered ||
      menu ||
      dragging.current ||
      event.button !== 0 ||
      event.ctrlKey ||
      event.altKey ||
      event.metaKey ||
      event.shiftKey
    )
      return;
    const id = shown[hit(event) ?? -1]?.id;
    if (id) {
      suppress(id);
      setHovered(id);
    }
    if (id)
      press.current = {
        id,
        pointer: event.pointerId,
        x: event.clientX,
        y: event.clientY,
        moved: false,
      };
  }
  function trackPress(event: React.PointerEvent) {
    const start = press.current;
    if (start?.pointer !== event.pointerId) return null;
    if (Math.abs(start.x - event.clientX) > 4 || Math.abs(start.y - event.clientY) > 4)
      start.moved = true;
    return start;
  }
  function onUp(event: React.PointerEvent) {
    const start = trackPress(event);
    press.current = null;
    if (event.button === 0 && start && !start.moved && shown[hit(event) ?? -1]?.id === start.id)
      activate(start.id);
  }

  // Mac: SidebarSpacesStripFooter.swift:607-657. Only a local start
  // authorizes the marker. Work from the slot at drop, not a prior preview.
  const canDrag = !covered && items.filter(isMovable).length > 1;
  const startDrag = useEffectEvent((event: DragEvent) => {
    const start = press.current;
    press.current = null;
    const index = items.findIndex((item) => item.id === start?.id);
    const source = items[index];
    if (
      !canDrag ||
      !start ||
      !source ||
      !isMovable(source) ||
      !event.dataTransfer ||
      preview?.dropped === spaces
    ) {
      event.preventDefault();
      return;
    }
    event.dataTransfer.setData(SPACE_DRAG_TYPE, '');
    event.dataTransfer.effectAllowed = 'move';
    const view = viewport.current;
    const button = view?.children[index]?.querySelector('button');
    const image = button?.firstElementChild;
    if (!view || !button || !image) {
      event.preventDefault();
      return;
    }
    const box = image.getBoundingClientRect();
    event.dataTransfer.setDragImage(image, start.x - box.left, start.y - box.top);
    const rect = view.getBoundingClientRect();
    // Blink snapshots the icon after dragstart. Leave it in place until
    // the next frame, unless the first dragenter already moved the gap.
    setPreview(null);
    const frame = requestAnimationFrame(() => {
      setPreview((previous) => previous ?? { id: start.id, index });
      hover(null);
    });
    dragging.current = {
      id: start.id,
      frame,
      button,
      grabX: start.x - rect.left - layout.center(index),
      grabY: start.y - rect.top,
    };
  });
  const dragTo = useEffectEvent((event: DragEvent) => {
    const drag = dragging.current;
    if (!drag) return;
    const { id } = drag;
    if (
      !canDrag ||
      spaces !== client.getState().spaces ||
      !event.dataTransfer?.types.includes(SPACE_DRAG_TYPE)
    ) {
      cancelDrag();
      return;
    }
    const index = hit(event);
    const target = items[index ?? -1];
    if (index === null || !target || !isMovable(target)) {
      if (event.type === 'drop') cancelDrag();
      return;
    }
    event.preventDefault();
    event.dataTransfer.dropEffect = 'move';
    if (event.type !== 'drop') {
      setPreview({ id, index });
      return;
    }
    dragging.current = null;
    cancelAnimationFrame(drag.frame);
    hover(null);
    // Mac: SidebarSpacesStripFooter.swift:351-354,643-645. The drag image
    // disappears at drop. Move the button from that point into the slot.
    const rect = viewport.current?.getBoundingClientRect();
    if (
      rect &&
      typeof drag.button.animate === 'function' &&
      !window.matchMedia('(prefers-reduced-motion: reduce)').matches
    ) {
      const dx = event.clientX - drag.grabX - rect.left - layout.center(index);
      const dy = event.clientY - drag.grabY - rect.top;
      const transform = 'translate(' + String(dx) + 'px, ' + String(dy) + 'px)';
      drag.button.animate([{ transform }, { transform: 'none' }], {
        duration: 150,
        easing: 'ease-in-out',
      });
    }
    const order = spaceOrder(items, id, index);
    setPreview(order === items ? null : { id, index, dropped: spaces });
    if (order !== items)
      client.send({ type: 'space_move', space_id: id, before_space_id: movableAfter(order, id) });
  });
  function cancelDrag() {
    if (!dragging.current) return;
    cancelAnimationFrame(dragging.current.frame);
    dragging.current = null;
    setPreview(null);
  }

  // Mac: SidebarSpacesStripFooter.swift:469-494. An overlay may also be
  // unrelated to the strip. Pin only a menu requested here.
  const requested = useRef<string | null>(null);
  const [menu, setMenu] = useState<string | null>(null);
  const onClientEvent = useEffectEvent((event: ClientEvent) => {
    if (event.type === 'icon_picker_state' || event.type === 'pin_icon_picker_state') {
      setPickerOpen(event.open);
    }
    if (event.type === 'overlay_open') {
      setMenu(event.open ? requested.current : null);
      requested.current = null;
    }
    // Mac: SidebarSpacesStripFooter.swift:569-601. A named request
    // must not fall back to the active Space after its owner disappears.
    if (event.type !== 'open_icon_picker' && event.type !== 'open_theme_picker') return;
    if (covered || dragging.current || spaces !== client.getState().spaces) return;
    const named = event.type === 'open_icon_picker' ? event.space_id : undefined;
    const index = shown.findIndex((item) => item.id === (named ?? current));
    const rect = viewport.current?.getBoundingClientRect();
    if (index < 0 || !rect?.width || !rect.height) return;
    const row = named ? layout : place(scrollOffset.current, index);
    if (!row) return;
    const left = rect.left + row.center(index) - row.slotWidth / 2;
    const box = visiblePart(
      { left, right: left + row.slotWidth, top: rect.top, bottom: rect.bottom },
      rect,
    );
    if (box && Math.round(box.left) < Math.round(box.right))
      answerPicker(client, event.type, named ?? current, box);
  });
  useEffect(
    () =>
      client.subscribeEvents((event) => {
        onClientEvent(event);
      }),
    [client],
  );
  function openMenu(index: number | null, point?: Position) {
    if (index === null || covered || menu || dragging.current) return;
    const id = shown[index]?.id;
    if (!id || spaces !== client.getState().spaces) return;
    // Wheel scrolling can hide the focused button. Reveal it for a
    // keyboard request while keeping pointer menus at the click.
    if (!point) {
      const box = viewport.current?.getBoundingClientRect();
      if (!box?.width || !box.height) return;
      const row = place(scrollOffset.current, index);
      if (!row) return;
      point = { clientX: box.left + row.center(index), clientY: box.top + box.height / 2 };
    } else {
      setHovered(id);
    }
    press.current = null;
    requested.current = id;
    setCardId(null);
    client.send({
      type: 'space_menu',
      space_id: id,
      x: Math.max(0, Math.round(point.clientX)),
      y: Math.max(0, Math.round(point.clientY)),
    });
  }
  const contextMenu = useEffectEvent((event: MouseEvent) => {
    event.preventDefault();
    openMenu(hit(event), event);
  });
  useEffect(() => {
    const node = viewport.current;
    if (!node) return;
    const begin = (event: DragEvent) => {
      startDrag(event);
    };
    const update = (event: DragEvent) => {
      dragTo(event);
    };
    node.addEventListener('dragstart', begin);
    node.addEventListener('dragend', cancelDrag);
    node.addEventListener('dragenter', update);
    node.addEventListener('dragover', update);
    node.addEventListener('drop', update);
    const menuAt = (event: MouseEvent) => {
      contextMenu(event);
    };
    const keepFocus = (event: MouseEvent) => {
      keepPageKeyboard(client, event, { left: true });
    };
    node.addEventListener('contextmenu', menuAt);
    node.addEventListener('mousedown', keepFocus);
    return () => {
      cancelDrag();
      node.removeEventListener('dragstart', begin);
      node.removeEventListener('dragend', cancelDrag);
      node.removeEventListener('dragenter', update);
      node.removeEventListener('dragover', update);
      node.removeEventListener('drop', update);
      node.removeEventListener('contextmenu', menuAt);
      node.removeEventListener('mousedown', keepFocus);
    };
  }, [client]);
  useBottomCard(client, spaces, covered || pickerOpen || menu ? null : cardId, pointer, cardLook);
  const over = shown.findIndex((item) => item.id === (menu ?? hovered));
  const expanded = layout.expandedIndex(active, over < 0 ? null : over);
  function face(index: number) {
    if (layout.mode === 'dots') return index === expanded ? 'expanded' : 'dot';
    if (index === active) return 'selected';
    return index === over ? 'hover' : 'muted';
  }

  // Mac: SidebarSpacesStripFooter.swift:253-283,362-411.
  return (
    <div className="bottom-space-strip" ref={strip} inert={covered}>
      <ol
        className="bottom-space-viewport"
        ref={viewport}
        draggable={canDrag}
        data-reordering={preview && !preview.dropped ? '' : undefined}
        style={
          {
            '--fade-start': String(layout.fadeStart) + 'px',
            '--fade-end': String(layout.fadeEnd) + 'px',
          } as React.CSSProperties
        }
        onPointerDown={onDown}
        onPointerUp={onUp}
        onPointerCancel={() => {
          press.current = null;
        }}
        onPointerMove={(event) => {
          trackPress(event);
          hover(event);
        }}
        onPointerLeave={() => {
          press.current = null;
          hover(null);
        }}
      >
        {shown.map((space, index) => (
          <li key={space.id}>
            <button
              type="button"
              data-space-id={space.id}
              data-face={face(index)}
              disabled={covered}
              onKeyDown={(event) => {
                if (event.key !== 'ContextMenu' && !(event.shiftKey && event.key === 'F10')) return;
                event.preventDefault();
                openMenu(index);
              }}
              onFocus={() => {
                if (!covered && !dragging.current && !press.current)
                  place(scrollOffset.current, index);
              }}
              onClick={(event) => {
                if (event.detail === 0) activate(space.id);
              }}
              aria-label={space.name}
              aria-pressed={space.id === current}
              style={{
                opacity: preview && !preview.dropped && preview.id === space.id ? 0 : undefined,
                left: layout.center(index) - layout.slotWidth / 2,
                width: layout.slotWidth,
              }}
            >
              <span className="bottom-space-face" style={layout.background ?? undefined}>
                {face(index) === 'dot' ? null : isAgentImage(space.agent_image) ? (
                  <AgentMark image={space.agent_image} />
                ) : (
                  <PhiIcon value={space.icon} name={space.name} />
                )}
              </span>
            </button>
          </li>
        ))}
      </ol>
    </div>
  );
}
