// Copyright 2026 Phinomenon Inc.
// Licensed under the Apache License, Version 2.0; see the LICENSE file.

import {
  useCallback,
  useEffect,
  useLayoutEffect,
  useRef,
  useState,
  useSyncExternalStore,
  type RefObject,
} from 'react';
import type { ClientStore, SpaceItem } from '../bridge';
import { isAgentImage } from '../bridge/agent-images';
import { AgentMark } from '../shared/AgentMark';
import { PhiIcon } from './PhiIcon';
import { showsProfile } from './hover-card-content';
import { answerPicker, visiblePart } from './picker-anchor';
import { keepPageKeyboard } from './press-keyboard';
import { t } from './i18n';
import type { CreateDraft } from './create-draft';
import { STEP, startRevealing, stepStart, stripWindow, type StripWindow } from './strip-scroll';
import type { Point } from './hover-card-place';
import { isMovable } from './space-drag';
import { useSpaceDrag, useSpaceLanding } from './use-space-drag';

/** The pause before the hover card (SpacesStripView.swift:443). */
const CARD_DELAY_MS = 300;
/** How long after a card was up the next item's card still comes at once. */
const HANDOFF_MS = 100;
/** How the row slides to the current Space and with the wheel (Mac SpacesStripRowView.swift:40-54). */
const SWITCH = { duration: 100, easing: 'ease-in-out' } as const;
const WHEEL = { duration: 150, easing: 'ease-out' } as const;
type Motion = typeof SWITCH | typeof WHEEL;

type Viewport = RefObject<HTMLElement | null>;

/** The room for the pips, 0 while nothing is laid out. */
function widthOf(viewport: Viewport): number {
  return viewport.current?.clientWidth ?? 0;
}

/**
 * Scrolls the row to `offset` at once and has it travel there from where it
 * was; without a motion a slide that runs stops (Mac
 * SpacesStripRowView.swift:479-481, :532-558).
 */
function scrollRow(viewport: Viewport, offset: number, motion: Motion | null): void {
  const element = viewport.current;
  if (!element) return;
  const track = element.firstElementChild;
  if (!motion && typeof track?.getAnimations === 'function') {
    for (const slide of track.getAnimations()) slide.cancel();
  }
  const by = offset - element.scrollLeft;
  // The browser may round a scroll position to a device pixel.
  if (Math.abs(by) < 1) return;
  element.scrollLeft = offset;
  if (motion && typeof track?.animate === 'function') {
    track.animate([{ transform: `translateX(${String(by)}px)` }, { transform: 'none' }], {
      ...motion,
      composite: 'add',
    });
  }
}

interface CardState {
  readonly id: string;
  readonly index: number;
  /** Where the pointer was when the card came up, in the page's coordinates. */
  readonly pointer: Point;
}

interface SpaceStripProps {
  readonly client: ClientStore;
  /** The create form's draft while it is open: the strip is then read-only. */
  readonly draft: CreateDraft | null;
  /** The + button. */
  readonly onAdd: () => void;
  /** Whether the page's latest pointer move was real (useRealPointerMove). */
  readonly realMove: RefObject<boolean>;
  /**
   * The hover card's colours: the window theme's accent for the window's appearance, and that
   * appearance (Mac SpacesStripView.swift:2697-2700). Pure's light accent without a window.
   */
  readonly cardLook?: CardLook;
}

/** What the hover card is drawn in. */
export interface CardLook {
  /** "#rrggbb". */
  readonly accent: string;
  readonly dark: boolean;
}

const DEFAULT_LOOK: CardLook = { accent: '#3aa4d5', dark: false };

/** What the row was last laid out for. */
interface LaidOut {
  /** The Spaces shown, in their order. */
  readonly ids: string;
  readonly current: string;
  readonly creating: boolean;
  readonly width: number;
  readonly dragging: boolean;
}

interface RowOptions {
  readonly viewport: Viewport;
  /** The Spaces in the order shown. */
  readonly shown: readonly SpaceItem[] | undefined;
  readonly current: string;
  readonly creating: boolean;
  readonly dragging: boolean;
}

/**
 * The part of the row that shows. The row keeps still until the current Space,
 * or the slot of the one being made, is not whole in it, and then moves just
 * far enough (Mac SpacesStripRowView.swift:468-477): with motion when only the
 * current Space changed (:395-412), at once for a new list (:335-339) and a new
 * width (:434-455). The create form moves it at once too, a Linux choice: here
 * the form slides no pip (Mac slides them all, :414-430). During a drag nothing
 * moves it, and it does not catch up afterwards (:338, :991-1010).
 */
function useStripWindow({ viewport, shown, current, creating, dragging }: RowOptions): {
  readonly part: StripWindow;
  /** Moves the row to show the current Space whole, at once without a motion. */
  readonly reveal: (motion?: Motion | null) => void;
  /** Slides the row by whole pips, also past the current Space. */
  readonly step: (steps: number) => void;
} {
  const start = useRef(0);
  const laidOut = useRef<LaidOut | null>(null);
  // What is drawn: the start above and the width it was laid out in.
  const [row, setRow] = useState({ start: 0, width: 0 });
  // The width the observer saw last; a change lays the row out again.
  const [seenWidth, setSeenWidth] = useState(0);

  const ids = shown?.map((space) => space.id).join('\n');
  // The dashed placeholder is one more slot of the row, after the current
  // Space, while the form is open (Mac SpacesStripRowView.swift:459-466).
  const count = (shown?.length ?? 0) + (creating ? 1 : 0);
  const currentIndex = shown?.findIndex((space) => space.id === current) ?? -1;
  const target = currentIndex >= 0 && creating ? currentIndex + 1 : currentIndex;

  /** Puts the row at the window from pip `from`. */
  const place = useCallback(
    (from: number, motion: Motion | null) => {
      const width = widthOf(viewport);
      if (width === 0) return;
      const { first, offset } = stripWindow(count, width, from);
      start.current = first;
      setRow((was) => (was.start === first && was.width === width ? was : { start: first, width }));
      scrollRow(viewport, offset, motion);
    },
    [viewport, count],
  );
  const reveal = useCallback(
    (motion: Motion | null = null) => {
      const from = start.current;
      const to = target < 0 ? from : startRevealing(target, from, count, widthOf(viewport));
      place(to, motion);
    },
    [viewport, place, target, count],
  );

  const drawn = shown !== undefined;
  useEffect(() => {
    const element = viewport.current;
    if (!drawn || !element || typeof ResizeObserver === 'undefined') return;
    const observer = new ResizeObserver(() => {
      setSeenWidth(element.clientWidth);
    });
    observer.observe(element);
    return () => {
      observer.disconnect();
    };
  }, [viewport, drawn]);

  useLayoutEffect(() => {
    const element = viewport.current;
    if (!element || ids === undefined) {
      laidOut.current = null;
      return;
    }
    const was = laidOut.current;
    const width = element.clientWidth;
    laidOut.current = {
      ids,
      current,
      // The form ends a drag: it is looked at after that.
      creating: dragging && was ? was.creating : creating,
      width,
      dragging,
    };
    const sameRow = was?.ids === ids && was.creating === creating && was.width === width;
    if (sameRow && was.current === current) return;
    if (dragging || (was?.dragging && was.creating === creating)) place(start.current, null);
    else reveal(sameRow ? SWITCH : null);
  }, [viewport, ids, current, creating, dragging, seenWidth, place, reveal]);

  return {
    // Until it is laid out, as a row that fits.
    part:
      row.width > 0 ? stripWindow(count, row.width, row.start) : stripWindow(count, Infinity, 0),
    reveal,
    step: (steps) => {
      place(stepStart(start.current, steps, count, widthOf(viewport)), WHEEL);
    },
  };
}

/**
 * The Space strip: one 24 square item per Space, icon only, the
 * current one on a selection block, a mouse down switches. Mac
 * SpacesStripView (19-mac-space-strip-details section 1). The Sidebar says when it is shown.
 */
export function SpaceStrip({
  client,
  draft,
  onAdd,
  realMove,
  cardLook = DEFAULT_LOOK,
}: SpaceStripProps) {
  const spaces = useSyncExternalStore(client.subscribe, () => client.getState().spaces);
  const viewport = useRef<HTMLDivElement>(null);
  const wheelRest = useRef(0);
  const [card, setCard] = useState<CardState | null>(null);
  const timer = useRef<ReturnType<typeof setTimeout> | null>(null);
  const handoff = useRef(false);
  const handoffTimer = useRef<ReturnType<typeof setTimeout> | null>(null);
  const clicked = useRef<string | null>(null);
  // The item pressed that only peeks: it switches when it is let go.
  const peeking = useRef<string | null>(null);
  // The item the pointer is on before it has moved there: a window that
  // appears under a resting pointer gets an enter and a move that did not move
  // (the browser's synthesized move; on Wayland at a place that may belong to
  // another window). The card starts at the first real move over the item
  // (Mac starts it on the pointer's hover, SpacesStripView.swift:1457-1464,
  // and presents it only under the real pointer, :2935-2937).
  const unmoved = useRef<string | null>(null);
  // The pointer's last position over an item; the card opens there.
  const pointer = useRef<Point>({ x: 0, y: 0 });
  // The icon picker or the theme strip is open in the overlay: no hover card
  // meanwhile.
  const [pickerOpen, setPickerOpen] = useState(false);
  const more = useRef<HTMLButtonElement>(null);

  const items = spaces?.items;
  const current = spaces?.current ?? '';
  const creating = draft !== null;

  const stopTimer = useCallback(() => {
    if (timer.current !== null) clearTimeout(timer.current);
    timer.current = null;
  }, []);
  useEffect(
    () => () => {
      stopTimer();
      if (handoffTimer.current !== null) clearTimeout(handoffTimer.current);
    },
    [stopTimer],
  );

  // The card is the overlay's (Mac's is a panel of its own, SpacesStripView.swift:3104-3116):
  // the strip says what it shows and where the pointer was, and that it goes.
  const cardSpace = card ? items?.find((space) => space.id === card.id) : undefined;
  const cardName = cardSpace?.name;
  const cardProfile =
    cardSpace && spaces && showsProfile(cardSpace, spaces.profiles) ? cardSpace.profile : '';
  const cardIndex = card?.index ?? 0;
  const cardX = Math.max(0, Math.round(card?.pointer.x ?? 0));
  const cardY = Math.max(0, Math.round(card?.pointer.y ?? 0));
  const { accent, dark } = cardLook;
  useEffect(() => {
    if (cardName === undefined) return;
    client.send({
      type: 'space_card',
      name: cardName,
      profile: cardProfile,
      index: cardIndex,
      accent,
      dark,
      x: cardX,
      y: cardY,
    });
    return () => {
      client.send({ type: 'space_card_hide' });
    };
  }, [client, cardName, cardProfile, cardIndex, accent, dark, cardX, cardY]);

  // The strip goes when one Space is left: what had the keyboard in it gives
  // it back to the web page. Read before the elements leave the document.
  const strip = useRef<HTMLDivElement>(null);
  const drawn = items !== undefined;
  useLayoutEffect(() => {
    const element = strip.current;
    if (!drawn || !element) return;
    return () => {
      if (document.hasFocus() && element.contains(document.activeElement)) {
        client.send({ type: 'focus_content' });
      }
    };
  }, [client, drawn]);

  const hideCard = useCallback(() => {
    stopTimer();
    setCard(null);
  }, [stopTimer]);
  const { shown, hidden, dragging, landing } = useSpaceDrag({
    client,
    strip,
    viewport,
    spaces,
    creating,
    onStart: hideCard,
  });

  const { part, reveal, step } = useStripWindow({ viewport, shown, current, creating, dragging });
  // After what places the row: the slot is where it leaves it.
  useSpaceLanding(viewport, landing);

  // The menus' Change Icon... and Edit Theme hang from the current Space's
  // item. No current item (the form is open): no answer, and no picker.
  useEffect(
    () =>
      client.subscribeEvents((event) => {
        // Mac's HoverShield also holds the strip's hover while a pinned
        // cell's picker is open (PinnedTabItem.swift:407-409).
        if (event.type === 'icon_picker_state' || event.type === 'pin_icon_picker_state') {
          setPickerOpen(event.open);
          if (event.open) {
            stopTimer();
            setCard(null);
          }
          return;
        }
        if (event.type !== 'open_icon_picker' && event.type !== 'open_theme_picker') return;
        const row = viewport.current;
        if (event.type === 'open_icon_picker' && event.space_id !== undefined) {
          // From the menu of an item: under that item, where it is, cut to the
          // row; none out of view (Mac SpacesStripRowView.swift:985-1000).
          const { space_id: asked } = event;
          const named = [...(row?.querySelectorAll<HTMLElement>('[data-space-id]') ?? [])].find(
            (element) => element.dataset['spaceId'] === asked,
          );
          if (!row || !named || creating) return;
          const box = visiblePart(named.getBoundingClientRect(), row.getBoundingClientRect());
          if (box) answerPicker(client, event.type, asked, box);
          return;
        }
        const item = row?.querySelector<HTMLElement>('[aria-pressed="true"]');
        if (!item) return;
        // The wheel may have moved it out of view (Mac SpacesStripRowView.swift:975-979).
        reveal();
        answerPicker(
          client,
          event.type,
          item.dataset['spaceId'] ?? '',
          item.getBoundingClientRect(),
        );
      }),
    [client, stopTimer, reveal, creating],
  );

  if (!shown) return null;
  // Mac counts every pip (SpacesStripRowView.swift:527); here an agent one does
  // not move, so one Space beside those has no other place.
  const reorders = !creating && shown.filter(isMovable).length > 1;
  const isWhole = (index: number) => index >= part.first && index <= part.last;

  const showCardFor = (space: SpaceItem, index: number) => {
    setCard({ id: space.id, index, pointer: pointer.current });
  };
  const trackPointer = (event: React.PointerEvent) => {
    pointer.current = { x: event.clientX, y: event.clientY };
  };
  const onEnter = (space: SpaceItem, index: number) => {
    if (clicked.current === space.id || pickerOpen || dragging) return;
    stopTimer();
    if (handoff.current) {
      showCardFor(space, index);
      return;
    }
    timer.current = setTimeout(() => {
      timer.current = null;
      showCardFor(space, index);
    }, CARD_DELAY_MS);
  };
  const onLeave = (space: SpaceItem) => {
    stopTimer();
    if (clicked.current === space.id) clicked.current = null;
    if (card !== null) {
      handoff.current = true;
      if (handoffTimer.current !== null) clearTimeout(handoffTimer.current);
      handoffTimer.current = setTimeout(() => {
        handoff.current = false;
      }, HANDOFF_MS);
    }
    setCard(null);
  };
  const select = (space: SpaceItem) => {
    if (creating || space.id === current) return;
    client.send({ type: 'space_select', space_id: space.id });
  };
  const onPointerDown = (event: React.PointerEvent, space: SpaceItem, index: number) => {
    peeking.current = null;
    if (event.button !== 0 || event.ctrlKey || event.shiftKey || event.altKey || event.metaKey) {
      return;
    }
    clicked.current = space.id;
    stopTimer();
    setCard(null);
    // One that only peeks switches when it is let go, as the row then moves to
    // show it: it never moves under a held button (Mac
    // SpacesStripRowView.swift:801-816, SpacesStripView.swift:366-372).
    if (isWhole(index)) select(space);
    else peeking.current = space.id;
  };
  // The menu of the item under the pointer; the press switches nothing (Mac
  // SpacesStripRowView.swift:806-857).
  const onContextMenu = (event: React.MouseEvent, space: SpaceItem) => {
    event.preventDefault();
    if (creating || dragging) return;
    hideCard();
    client.send({
      type: 'space_menu',
      space_id: space.id,
      x: Math.max(0, Math.round(event.clientX)),
      y: Math.max(0, Math.round(event.clientY)),
    });
  };
  const onWheel = (event: React.WheelEvent<HTMLDivElement>) => {
    // The row is horizontal; only the vertical wheel moves it (Mac
    // SpacesStripWheelTracker: horizontal gestures belong to the Space swipe).
    if (dragging || Math.abs(event.deltaX) > Math.abs(event.deltaY)) return;
    wheelRest.current += event.deltaY;
    const steps = Math.trunc(wheelRest.current / STEP);
    if (steps === 0) return;
    wheelRest.current -= steps * STEP;
    step(steps);
  };

  const track: React.ReactNode[] = [];
  shown.forEach((space, index) => {
    const pressed = !creating && space.id === current;
    // The agent group's divider sits in the gap before its first
    // pip, drawn inside that pip so the row's slots stay uniform (Mac
    // SpacesStripView.swift:975-977, :1159-1169).
    const firstAgent = space.kind === 'agent' && shown[index - 1]?.kind !== 'agent';
    track.push(
      <button
        key={space.id}
        type="button"
        className="space-item"
        aria-label={space.name}
        aria-pressed={pressed}
        aria-disabled={creating ? true : undefined}
        data-space-id={space.id}
        draggable={reorders && isMovable(space) && isWhole(index)}
        style={space.id === hidden ? { opacity: 0 } : undefined}
        onPointerDown={(event) => {
          onPointerDown(event, space, index);
        }}
        onMouseDown={(event) => {
          keepPageKeyboard(client, event.nativeEvent);
        }}
        onContextMenu={(event) => {
          onContextMenu(event, space);
        }}
        onClick={(event) => {
          // A click from the keyboard (Enter, Space) has no pointer; a mouse
          // one already switched on the mouse down, unless the item only peeked.
          if (event.detail === 0 || peeking.current === space.id) select(space);
        }}
        onPointerEnter={(event) => {
          trackPointer(event);
          unmoved.current = space.id;
        }}
        onPointerMove={(event) => {
          trackPointer(event);
          if (unmoved.current === space.id && realMove.current) {
            unmoved.current = null;
            onEnter(space, index);
          }
        }}
        onPointerLeave={() => {
          if (unmoved.current === space.id) unmoved.current = null;
          onLeave(space);
        }}
      >
        {firstAgent && <span className="space-agent-divider" aria-hidden="true" />}
        {isAgentImage(space.agent_image) ? (
          <AgentMark image={space.agent_image} />
        ) : (
          <PhiIcon value={space.icon} name={space.name} />
        )}
        {space.badge !== undefined && (
          <span className="space-badge" data-badge={space.badge} aria-hidden="true" />
        )}
      </button>,
    );
    if (creating && space.id === current) {
      track.push(
        <div key="creating" className="space-item creating" aria-hidden="true">
          <PhiIcon value={draft.icon} name="" />
        </div>,
      );
    }
  });

  return (
    <div className="space-strip" ref={strip} data-dragging={dragging ? '' : undefined}>
      <div
        className="space-viewport"
        ref={viewport}
        style={
          {
            '--fade-start': `${String(part.fadeStart)}px`,
            '--fade-end': `${String(part.fadeEnd)}px`,
          } as React.CSSProperties
        }
        // A list or a new width can move the row between the press and the first
        // motion, and a gap may then be under the pointer, where the browser
        // looks for what to drag.
        draggable={reorders}
        onWheel={onWheel}
      >
        <div className="space-track">{track}</div>
      </div>
      {part.overflow ? (
        <button
          ref={more}
          type="button"
          className="space-add space-more"
          aria-label={t('sidebar.spacesOverflowButtonTooltip')}
          title={t('sidebar.spacesOverflowButtonTooltip')}
          aria-haspopup="menu"
          onClick={() => {
            const box = more.current?.getBoundingClientRect();
            if (!box) return;
            client.send({
              type: 'space_overflow',
              x: Math.max(0, Math.round(box.left)),
              y: Math.max(0, Math.round(box.bottom + 2)),
            });
          }}
        >
          <svg width="14" height="14" viewBox="0 0 14 14" aria-hidden="true">
            <circle cx="2.5" cy="7" r="1.3" fill="currentColor" />
            <circle cx="7" cy="7" r="1.3" fill="currentColor" />
            <circle cx="11.5" cy="7" r="1.3" fill="currentColor" />
          </svg>
        </button>
      ) : (
        <button
          type="button"
          className="space-add"
          aria-label={t('sidebar.spacesStrip.addSpaceButtonTooltip')}
          title={t('sidebar.spacesStrip.addSpaceButtonTooltip')}
          onClick={onAdd}
        >
          <svg width="14" height="14" viewBox="0 0 14 14" aria-hidden="true">
            <path
              d="M7 1.5v11M1.5 7h11"
              stroke="currentColor"
              strokeWidth="1.6"
              strokeLinecap="round"
            />
          </svg>
        </button>
      )}
    </div>
  );
}
