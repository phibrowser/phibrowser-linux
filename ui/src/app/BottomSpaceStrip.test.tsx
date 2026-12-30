// Copyright 2026 Phinomenon Inc. All rights reserved.
// Licensed under the Apache License, Version 2.0; see the LICENSE file.

import { act, createEvent, fireEvent, render, screen } from '@testing-library/react';
import { afterEach, beforeEach, expect, it, vi } from 'vitest';
import type { SpaceItem } from '../bridge';
import { BottomSpaceStrip } from './BottomSpaceStrip';
import { SPACE_DRAG_TYPE } from './space-drag';
import { makeClient } from './test-helpers';

function state(ids: string, current = ids.charAt(0)) {
  const items = Array.from(ids, (id): SpaceItem => ({
    id,
    name: 'Space ' + id,
    color: '#112233',
    icon: 'phi:phi-icon-mail',
    profile_id: 'Default',
    profile: '',
    theme: '',
    ...(id === 'i' ? { kind: 'incognito' } : {}),
    ...(id === 'g' ? { kind: 'agent', agent_image: 'agent-openai', badge: 'idle' } : {}),
  }));
  return { spaces: { items, current, profiles: [] } };
}

let width = 220;
let resize: () => void;
beforeEach(() => {
  width = 220;
  vi.stubGlobal(
    'ResizeObserver',
    class {
      constructor(callback: () => void) {
        resize = callback;
      }
      observe = vi.fn();
      disconnect = vi.fn();
    },
  );
  vi.spyOn(HTMLElement.prototype, 'getBoundingClientRect').mockImplementation(function (
    this: HTMLElement,
  ) {
    return this.classList.contains('bottom-space-viewport')
      ? new DOMRect(40, 40, width - 20, 32)
      : new DOMRect(30, 40, width, 32);
  });
});
afterEach(() => {
  vi.useRealTimers();
  vi.restoreAllMocks();
  vi.unstubAllGlobals();
});

function setup(ids = 'ABCiDg', current = ids.charAt(0)) {
  const utils = makeClient();
  const props = { client: utils.client, realMove: { current: true }, scrollOffset: { current: 0 } };
  const view = render(<BottomSpaceStrip {...props} covered={false} />);
  utils.emit(state(ids, current));
  return { ...utils, view, props };
}

const item = (id: string) => screen.getByRole('button', { name: 'Space ' + id });
const buttons = () => screen.queryAllByRole('button');

// Mac: SidebarSpacesStripFooter.swift:195-224,253-283,362-411,689-695.
it('shows only named Spaces with the selected icon and the agent driver', () => {
  const { emit } = setup();
  expect(buttons()).toHaveLength(6);
  expect(item('A').getAttribute('aria-pressed')).toBe('true');
  expect(item('B').getAttribute('aria-pressed')).toBe('false');
  expect(item('A').style.left).toBe('4px');
  expect(item('B').style.width).toBe('32px');
  expect(item('B').querySelector('svg')).not.toBeNull();
  expect(item('g').querySelector('[data-agent-image="agent-openai"]')).not.toBeNull();
  expect(document.querySelector('.space-badge, .space-agent-divider')).toBeNull();
  emit(state('A'));
  expect(buttons()).toHaveLength(0);
});

const viewport = () => document.querySelector<HTMLElement>('.bottom-space-viewport')!;
const at = (x: number, y = 16) => ({ clientX: x + 40, clientY: y + 40 });
const move = (x: number, y?: number) => fireEvent.pointerMove(viewport(), at(x, y));
const icons = () =>
  buttons()
    .filter((button) => button.dataset['face'] !== 'dot')
    .map((button) => button.dataset['spaceId']);

// Mac: SidebarSpacesStripFooter.swift:314-330,400-411,438-459,757-776.
it('reflows on resize and replaces only the hovered dot at a fixed center', () => {
  setup();
  move(52);
  expect(item('B').dataset['face']).toBe('hover');
  expect(item('A').dataset['face']).toBe('selected');
  width = 100;
  act(() => {
    resize();
  });
  fireEvent.pointerLeave(viewport());
  expect(icons()).toEqual(['A']);
  expect(item('B').style.left).toBe('14px');
  move(18);
  expect(icons()).toEqual(['B']);
  expect(item('B').style.left).toBe('14px');
  move(80);
  expect(icons()).toEqual(['A']);
  move(39);
  fireEvent.pointerLeave(viewport());
  expect(icons()).toEqual(['A']);
});

const down = (x: number) => fireEvent.pointerDown(viewport(), { button: 0, ...at(x) });
const up = (x: number) => fireEvent.pointerUp(viewport(), { button: 0, ...at(x) });

// Mac: SpacesStripView.swift:310-314,403-423,461-497, SpaceSwipeTransitionTests.swift:814-844.
it('switches only on release in the same slot within four pixels on both axes', () => {
  width = 100;
  const { bridge, emit } = setup();
  down(18);
  expect(bridge.sent).toEqual([]);
  up(22);
  fireEvent.click(item('B'), { detail: 1 });
  expect(bridge.sent).toEqual([{ type: 'space_select', space_id: 'B' }]);
  bridge.sent.length = 0;
  down(25);
  move(25, 21);
  up(25);
  down(25);
  move(30);
  up(25);
  down(25);
  up(30);
  down(32);
  up(31);
  down(25);
  fireEvent.pointerCancel(viewport());
  up(25);
  down(25);
  emit(state('ACiDg'));
  up(25);
  expect(bridge.sent).toEqual([]);
});

// Mac: SidebarSpacesStripFooter.swift:84-89,314-347,415-426,496-509.
// Choice: DOM pixel deltas pass through, line deltas travel one dot step.
it('scrolls the dominant wheel axis, updates hover and reveals only on selection or resize', () => {
  width = 100;
  const { props, emit, view } = setup('ABCDEFGHIJ');
  expect(fireEvent.wheel(viewport(), { ...at(11), deltaX: 1, deltaY: 1, deltaMode: 1 })).toBe(
    false,
  );
  expect(props.scrollOffset.current).toBe(14);
  expect(icons()).toEqual(['B']);
  expect(item('B').style.left).toBe('0px');
  expect(viewport().style.getPropertyValue('--fade-start')).toBe('16px');
  fireEvent.wheel(viewport(), { ...at(11), deltaX: 2.5, deltaY: -1 });
  expect(props.scrollOffset.current).toBe(16.5);
  emit(state('ABCDEFGHIJ', 'E'));
  expect(props.scrollOffset.current).toBe(16.5);
  emit(state('ABCDEFGHIJ', 'J'));
  expect(props.scrollOffset.current).toBe(68);
  expect(viewport().style.getPropertyValue('--fade-end')).toBe('0px');
  view.unmount();
  render(<BottomSpaceStrip {...props} covered={false} />);
  expect(item('J').style.left).toBe('58px');
  width = 260;
  act(() => {
    resize();
  });
  expect(props.scrollOffset.current).toBe(0);
  expect(fireEvent.wheel(viewport(), { deltaY: 100 })).toBe(true);
});

// Mac: SidebarSpacesStripFooter.swift:253-261,660-670,721-731, SpacesStripView.swift:381-382.
it('reveals the focused button, activates it by keyboard and blocks covered controls', () => {
  width = 100;
  const { props, view, bridge } = setup('ABCDEFGHIJ');
  const last = item('J');
  act(() => {
    last.focus();
  });
  expect(document.activeElement).toBe(last);
  expect(last.style.left).toBe('58px');
  fireEvent.click(last, { detail: 0 });
  expect(bridge.sent).toEqual([{ type: 'space_select', space_id: 'J' }]);
  bridge.sent.length = 0;
  view.rerender(<BottomSpaceStrip {...props} covered />);
  expect(viewport().closest('[inert]')).not.toBeNull();
  fireEvent.click(last, { detail: 0 });
  down(25);
  up(25);
  expect(bridge.sent).toEqual([]);
});

// Mac: SpaceSwipeTransitionTests.swift:594-622,713-737, SidebarSpacesStripFooter.swift:469-494.
it.each([100, 220])(
  'holds the hit Space through its menu at width %i and resumes hover',
  (rowWidth) => {
    width = rowWidth;
    const { bridge } = setup();
    const dots = width === 100;
    if (dots) fireEvent.wheel(viewport(), { ...at(11), deltaY: 12 });
    const x = dots ? 13 : 52;
    fireEvent.contextMenu(item('A'), { button: 2, ...at(x) });
    expect(bridge.sent).toEqual([{ type: 'space_menu', space_id: 'B', x: dots ? 53 : 92, y: 56 }]);
    act(() => {
      bridge.emit({ type: 'overlay_open', open: true });
    });
    move(dots ? 27 : 84);
    expect(item('B').dataset['face']).toBe(dots ? 'expanded' : 'hover');
    act(() => {
      bridge.emit({ type: 'overlay_open', open: false });
    });
    expect(item('C').dataset['face']).toBe(dots ? 'expanded' : 'hover');
    expect(item('A').getAttribute('aria-pressed')).toBe('true');
    fireEvent.contextMenu(viewport(), { button: 2, ...at(-1) });
    expect(bridge.sent).toHaveLength(1);
  },
);

// Mac: SidebarSpacesStripFooter.swift:569-601. Clip named requests to the visible slot.
// Choice: Reveal the current item for unnamed requests as in SpaceStrip.tsx:354-365.
it('anchors to the visible slot only and drops stale or covered picker requests', () => {
  width = 100;
  const { bridge, emit, view, props } = setup('ABCDEFGHIJ');
  fireEvent.wheel(viewport(), { ...at(11), deltaY: 30 });
  const ask = (id: string) => {
    act(() => {
      bridge.emit({ type: 'open_icon_picker', space_id: id });
    });
  };
  ask('A');
  ask('gone');
  expect(bridge.sent).toEqual([]);
  ask('B');
  expect(bridge.sent).toEqual([
    expect.objectContaining({
      type: 'icon_picker',
      space_id: 'B',
      x: 40,
      y: 40,
      width: 6,
      height: 32,
    }),
  ]);
  act(() => {
    bridge.emit({ type: 'open_theme_picker' });
  });
  expect(bridge.sent.at(-1)).toMatchObject({
    type: 'theme_picker',
    space_id: 'A',
    x: 40,
    y: 40,
    width: 22,
    height: 32,
  });
  emit(state('ACD'));
  ask('B');
  view.rerender(<BottomSpaceStrip {...props} covered />);
  ask('A');
  expect(bridge.sent).toHaveLength(2);
});

// Mac: SidebarSpacesStripFooter.swift:518-566,660-670. Linux starts
// the delay at a real move and keeps the overlay warm between items.
it('shows cards on real motion, hands off immediately and suppresses on press, menu or picker', () => {
  vi.useFakeTimers();
  const { props, bridge, emit } = setup();
  const tick = (ms: number) => {
    act(() => {
      vi.advanceTimersByTime(ms);
    });
  };
  props.realMove.current = false;
  move(52);
  tick(400);
  props.realMove.current = true;
  move(52);
  tick(299);
  move(53);
  expect(bridge.sent).toEqual([]);
  tick(1);
  expect(bridge.sent.at(-1)).toMatchObject({
    type: 'space_card',
    name: 'Space B',
    index: 1,
    x: 93,
    y: 56,
  });
  move(84);
  expect(bridge.sent.at(-1)).toMatchObject({ type: 'space_card', name: 'Space C', index: 2 });
  down(84);
  expect(bridge.sent.at(-1)).toEqual({ type: 'space_card_hide' });
  up(84);
  move(85);
  tick(400);
  expect(bridge.sent.at(-1)?.type).toBe('space_select');
  move(52);
  tick(300);
  fireEvent.contextMenu(viewport(), { button: 2, ...at(52) });
  act(() => {
    bridge.emit({ type: 'overlay_open', open: true });
  });
  move(84);
  tick(400);
  expect(bridge.sent.at(-1)?.type).toBe('space_card_hide');
  act(() => {
    bridge.emit({ type: 'overlay_open', open: false });
  });
  act(() => {
    bridge.emit({ type: 'icon_picker_state', open: true });
  });
  move(52);
  tick(400);
  expect(bridge.sent.at(-1)?.type).toBe('space_card_hide');
  act(() => {
    bridge.emit({ type: 'icon_picker_state', open: false });
  });
  move(84);
  tick(300);
  expect(bridge.sent.at(-1)?.type).toBe('space_card');
  emit(state('AB'));
  expect(bridge.sent.at(-1)?.type).toBe('space_card_hide');
});

class Transfer {
  types: string[] = [];
  setDragImage = vi.fn();
  setData(type: string, value: string) {
    expect(value).toBe('');
    this.types.push(type);
  }
}
function drag(x: number) {
  const dataTransfer = new Transfer();
  move(x);
  down(x);
  fireEvent.dragStart(viewport(), { dataTransfer });
  fireEvent.pointerCancel(viewport());
  return dataTransfer;
}
function send(type: 'dragEnter' | 'dragOver' | 'drop', x: number, dataTransfer: Transfer, y = 16) {
  const event = createEvent[type](viewport(), { dataTransfer });
  Object.defineProperties(event, { clientX: { value: x + 40 }, clientY: { value: y + 40 } });
  return fireEvent(viewport(), event);
}
const order = () =>
  buttons()
    .map((button) => button.dataset['spaceId'])
    .join('');

// Mac: SpaceSwipeTransitionTests.swift:748-780, SidebarSpacesStripFooter.swift:623-657.
it('previews an inactive Space, rechecks the final slot and sends one move on drop', () => {
  const { bridge } = setup();
  const source = drag(52);
  expect(source.types).toEqual([SPACE_DRAG_TYPE]);
  expect(send('dragEnter', 116, source)).toBe(false);
  expect(order()).toBe('ACiBDg');
  expect(bridge.sent).toEqual([]);
  send('drop', 84, source);
  send('drop', 20, source);
  fireEvent.dragEnd(viewport());
  expect(order()).toBe('ACBiDg');
  expect(bridge.sent).toEqual([{ type: 'space_move', space_id: 'B', before_space_id: 'i' }]);
  expect(item('A').getAttribute('aria-pressed')).toBe('true');
});

// Mac: SpaceSwipeTransitionTests.swift:782-812. The private Space can move too.
it('freezes the scrolled row during a drag and restores both order and offset on cancel', () => {
  width = 100;
  const { props, bridge } = setup();
  fireEvent.wheel(viewport(), { ...at(13), deltaY: 12 });
  const source = drag(13);
  send('dragOver', 55, source);
  expect(order()).toBe('ACiDBg');
  expect(item('B').style.opacity).toBe('0');
  fireEvent.wheel(viewport(), { ...at(13), deltaY: -12 });
  expect(props.scrollOffset.current).toBe(12);
  fireEvent.dragEnd(viewport());
  expect(order()).toBe('ABCiDg');
  expect(item('B').style.left).toBe('2px');
  expect(bridge.sent).toEqual([]);
  const incognito = drag(41);
  send('drop', 55, incognito);
  expect(bridge.sent).toEqual([{ type: 'space_move', space_id: 'i', before_space_id: '' }]);
});

// Mac: SidebarSpacesStripFooter.swift:195-205,624-646. Linux keeps agents
// fixed at the end (space-drag.ts:26-32).
it.each(['ACiDg', 'ABiDg', 'ABCDig', 'ABCiDEg'])(
  'invalidates a preview if the list changes to %s',
  (ids) => {
    const { emit, bridge } = setup();
    const source = drag(52);
    send('dragOver', 84, source);
    emit(state(ids));
    send('drop', 116, source);
    expect(bridge.sent).toEqual([]);
    expect(order()).toBe(ids);
  },
);

// Mac: SidebarSpacesStripFooter.swift:607-610,623-639. Require a local, valid drop.
// Linux keeps agents fixed (space-drag.ts:26-32).
it('rejects a foreign drag, an agent, an invalid slot and a damaged transfer', () => {
  const { bridge, props, view } = setup();
  const foreign = new Transfer();
  foreign.types.push(SPACE_DRAG_TYPE);
  expect(send('drop', 52, foreign)).toBe(true);
  expect(drag(180).types).toEqual([]);
  for (const [x, y] of [
    [180, 16],
    [2, 16],
    [84, 32],
  ] as const) {
    const source = drag(52);
    send('dragEnter', 84, source);
    send('drop', x, source, y);
    fireEvent.dragEnd(viewport());
    expect(order()).toBe('ABCiDg');
  }
  const broken = drag(52);
  send('dragEnter', 84, broken);
  broken.types = [];
  send('drop', 84, broken);
  fireEvent.dragEnd(viewport());
  const covered = drag(52);
  send('dragOver', 84, covered);
  view.rerender(<BottomSpaceStrip {...props} covered />);
  send('drop', 84, covered);
  expect(order()).toBe('ABCiDg');
  expect(bridge.sent).toEqual([]);
});

// Mac: SidebarSpacesStripFooter.swift:638-657. No change means no publish;
// a real change keeps the landed order while waiting for the store.
it('allows another drag after a no-op and targets the displayed order until the next list', () => {
  const { bridge, emit } = setup();
  send('drop', 52, drag(52));
  fireEvent.dragEnd(viewport());
  expect(bridge.sent).toEqual([]);
  send('drop', 84, drag(52));
  expect(order()).toBe('ACBiDg');
  down(52);
  up(52);
  expect(bridge.sent.at(-1)).toEqual({ type: 'space_select', space_id: 'C' });
  emit(state('ACBiDg', 'C'));
  expect(item('C').getAttribute('aria-pressed')).toBe('true');
});

// Mac: SidebarSpacesStripFooter.swift:238-247,648-664.
// Choice: Cancel the preview if a new selection supersedes it.
it('ignores another activation while previewing and cancels on a changed current Space', () => {
  const { bridge, emit } = setup();
  const source = drag(52);
  send('dragOver', 84, source);
  fireEvent.contextMenu(item('C'), { button: 2, ...at(84) });
  fireEvent.click(item('D'), { detail: 0 });
  emit(state('ABCiDg', 'D'));
  send('drop', 84, source);
  expect(bridge.sent).toEqual([]);
  expect(order()).toBe('ABCiDg');
});

// Mac: SidebarSpacesStripFooter.swift:253-260,469-478. The keyboard menu
// follows the focused Space, independent of the last pointer location.
it('exposes the position in the list and opens the keyboard menu for the focused Space', () => {
  const { bridge } = setup();
  const target = item('B');
  expect(screen.getAllByRole('listitem')[1]?.contains(target)).toBe(true);
  act(() => {
    target.focus();
  });
  move(20);
  fireEvent.keyDown(target, { key: 'F10', shiftKey: true });
  expect(bridge.sent).toEqual([{ type: 'space_menu', space_id: 'B', x: 92, y: 56 }]);
  expect(document.activeElement).toBe(target);
});

// Mac: SidebarSpacesStripFooter.swift:400-411,469-494. A keyboard menu
// temporarily expands its target without moving the pointer.
it.each([false, true])('restores the expanded icon after a keyboard menu with hover %s', (over) => {
  width = 100;
  const { bridge } = setup();
  const target = item('B');
  act(() => {
    target.focus();
  });
  if (over) move(39);
  const expected = over ? 'C' : 'A';
  expect(icons()).toEqual([expected]);
  fireEvent.keyDown(target, { key: 'F10', shiftKey: true });
  act(() => {
    bridge.emit({ type: 'overlay_open', open: true });
  });
  expect(icons()).toEqual(['B']);
  act(() => {
    bridge.emit({ type: 'overlay_open', open: false });
  });
  expect(icons()).toEqual([expected]);
  expect(document.activeElement).toBe(target);
  expect(bridge.sent).toEqual([{ type: 'space_menu', space_id: 'B', x: 65, y: 56 }]);
});

// Mac: SidebarSpacePagination.swift:98-104, SidebarSpacesStripFooter.swift:469-494,569-601.
// Keyboard focus survives wheel scrolling. The menu and picker share the revealed slot.
const overflowing = 'ABCDEFGHIJKLMNOPQR';
it.each([
  { id: 'A', key: 'F10', before: 60, after: 0, x: 51 },
  { id: 'R', key: 'ContextMenu', before: 0, after: 60, x: 229 },
  { id: 'B', key: 'ContextMenu', before: 60, after: 14, x: 51 },
  { id: 'Q', key: 'F10', before: 0, after: 46, x: 229 },
  { id: 'H', key: 'F10', before: 33, after: 33, x: 116 },
])(
  'anchors the keyboard menu and icon picker for $id after scrolling to $before',
  ({ id, key, before, after, x }) => {
    const { bridge, props } = setup(overflowing, 'I');
    const target = item(id);
    act(() => {
      target.focus();
    });
    fireEvent.wheel(viewport(), { ...at(80), deltaY: before - props.scrollOffset.current });
    expect(props.scrollOffset.current).toBe(before);
    expect(document.activeElement).toBe(target);
    fireEvent.keyDown(target, { key, shiftKey: key === 'F10' });
    act(() => {
      bridge.emit({ type: 'overlay_open', open: true });
    });
    expect(icons()).toEqual([id]);
    act(() => {
      bridge.emit({ type: 'overlay_open', open: false });
      bridge.emit({ type: 'open_icon_picker', space_id: id });
    });
    expect(bridge.sent).toEqual([
      { type: 'space_menu', space_id: id, x, y: 56 },
      expect.objectContaining({
        type: 'icon_picker',
        space_id: id,
        x: x - 11,
        y: 40,
        width: 22,
        height: 32,
      }),
    ]);
    expect(props.scrollOffset.current).toBe(after);
    expect(document.activeElement).toBe(target);
    expect(item('I').getAttribute('aria-pressed')).toBe('true');
  },
);

it('keeps a scrolled pointer menu at the click despite offscreen keyboard focus', () => {
  const { bridge, props } = setup(overflowing);
  const target = item('A');
  act(() => {
    target.focus();
  });
  fireEvent.wheel(viewport(), { ...at(80), deltaY: 60 });
  fireEvent.contextMenu(viewport(), { button: 2, ...at(13, 9) });
  expect(bridge.sent).toEqual([{ type: 'space_menu', space_id: 'E', x: 53, y: 49 }]);
  act(() => {
    bridge.emit({ type: 'overlay_open', open: true });
  });
  fireEvent.keyDown(target, { key: 'ContextMenu' });
  expect(props.scrollOffset.current).toBe(60);
  expect(bridge.sent).toHaveLength(1);
});

it('does not reveal an offscreen focus for plain F10 or a blocked keyboard menu', () => {
  const { bridge, props, view } = setup(overflowing);
  const target = item('A');
  act(() => {
    target.focus();
  });
  fireEvent.wheel(viewport(), { ...at(80), deltaY: 60 });
  fireEvent.keyDown(target, { key: 'F10' });
  expect(props.scrollOffset.current).toBe(60);
  drag(80);
  fireEvent.keyDown(target, { key: 'ContextMenu' });
  expect(props.scrollOffset.current).toBe(60);
  fireEvent.dragEnd(viewport());
  view.rerender(<BottomSpaceStrip {...props} covered />);
  fireEvent.keyDown(target, { key: 'F10', shiftKey: true });
  expect(props.scrollOffset.current).toBe(60);
  expect(bridge.sent).toEqual([]);
});

// Mac: SidebarSpacesStripFooter.swift:314-331,553-564. The old slot
// can move away before a delayed card opens.
it('rechecks the pointer after resize and does not open a card for an old slot', () => {
  vi.useFakeTimers();
  const { bridge } = setup();
  move(52);
  width = 100;
  act(() => {
    resize();
  });
  act(() => {
    vi.advanceTimersByTime(300);
  });
  expect(icons()).toEqual(['i']);
  expect(bridge.sent.some((message) => message.type === 'space_card')).toBe(false);
});

// Mac: SpacesStripView.swift:502-531, SidebarSpacesStripFooter.swift:351-354,643-645.
it.each([false, true])('lands at the scrolled center with reduced motion %s', (reduced) => {
  vi.stubGlobal(
    'matchMedia',
    vi.fn(() => ({ matches: reduced })),
  );
  width = 100;
  setup();
  fireEvent.wheel(viewport(), { ...at(13), deltaY: 12 });
  const animate = vi.fn();
  Object.defineProperty(item('B'), 'animate', { value: animate });
  const source = drag(13);
  expect(source.setDragImage).toHaveBeenCalledOnce();
  expect(item('B').style.opacity).not.toBe('0');
  send('dragOver', 55, source);
  send('drop', 57, source, 19);
  if (reduced) expect(animate).not.toHaveBeenCalled();
  else
    expect(animate).toHaveBeenCalledWith(
      [{ transform: 'translate(2px, 3px)' }, { transform: 'none' }],
      { duration: 150, easing: 'ease-in-out' },
    );
});

// Mac: SidebarSpacesStripFooter.swift:238-247,648-657. A different active
// Space supersedes a drag and needs to be visible in the restored order.
it('reveals a newly selected Space when the switch interrupts a scrolled drag', () => {
  width = 100;
  const { emit, props, bridge } = setup('ABCDEFGHIJ');
  const source = drag(25);
  send('dragEnter', 53, source);
  emit(state('ABCDEFGHIJ', 'J'));
  expect(props.scrollOffset.current).toBe(68);
  expect(order()).toBe('ABCDEFGHIJ');
  send('drop', 53, source);
  expect(bridge.sent).toEqual([]);
});

// Mac: SidebarSpacesStripFooter.swift:648-657. A late capture frame must
// neither reopen a cancelled gap nor outlive its row.
it('cancels a pending frame on drag end or unmount and hides the source only after capture', () => {
  vi.useFakeTimers();
  const { view } = setup();
  drag(52);
  expect(item('B').style.opacity).toBe('');
  act(() => {
    vi.advanceTimersToNextFrame();
  });
  expect(item('B').style.opacity).toBe('0');
  fireEvent.dragEnd(viewport());
  drag(52);
  fireEvent.dragEnd(viewport());
  act(() => {
    vi.advanceTimersToNextFrame();
  });
  expect(item('B').style.opacity).toBe('');
  const cancel = vi.spyOn(window, 'cancelAnimationFrame');
  drag(52);
  view.unmount();
  expect(cancel).toHaveBeenCalledOnce();
});
