// Copyright 2026 Phinomenon Inc.
// Licensed under the Apache License, Version 2.0; see the LICENSE file.

import { act, createEvent, fireEvent, render } from '@testing-library/react';
import { afterEach, beforeEach, describe, expect, it, vi } from 'vitest';
import type { BookmarkRowState, PinnedCell } from '../bridge';
import { PIN_DRAG_TYPE } from './pin-drag';
import { PinnedGrid } from './PinnedGrid';
import { endSidebarDrag, startSidebarDrag } from './sidebar-drag';
import { makeClient } from './test-helpers';

/** The parts of a DataTransfer the grid uses (jsdom has none). */
class Transfer {
  types: string[] = [];
  readonly values = new Map<string, string>();
  effectAllowed = 'uninitialized';
  dropEffect = 'none';
  setData(type: string, value: string) {
    if (!this.types.includes(type)) this.types.push(type);
    this.values.set(type, value);
  }
}

function cell(guid: string, over: Partial<PinnedCell> = {}): PinnedCell {
  return {
    guid,
    title: guid,
    url: `https://${guid}.example/`,
    icon: '',
    tab: 0,
    active: false,
    unloaded: false,
    favicon: 0,
    stored: 0,
    ...over,
  };
}
const cells = (guids: string) => Array.from(guids, (guid) => cell(guid));

/** The grid's top left in the viewport; unmeasured, it is laid out for 240: three columns. */
const LEFT = 8;
const TOP = 100;
/** Points from the grid's top left: over each cell, a gap, the end of the last row. */
const OVER = [
  [30, 20],
  [110, 20],
  [190, 20],
  [30, 70],
] as const;
const GAP = [73, 20] as const;
const PAST_LAST = [190, 70] as const;

let frames: Map<number, FrameRequestCallback>;
const requestFrame = vi.fn<typeof window.requestAnimationFrame>();
const animate = vi.fn<(frames: Keyframe[], options: KeyframeAnimationOptions) => void>();

function setup(items: readonly PinnedCell[] = cells('ABCD')) {
  const utils = makeClient();
  const { container } = render(<PinnedGrid client={utils.client} />);
  utils.emit({ pinned: { items } });
  const region = container.querySelector<HTMLElement>('.pinned')!;
  vi.spyOn(region.querySelector('.pin-grid')!, 'getBoundingClientRect').mockReturnValue({
    left: LEFT,
    top: TOP,
  } as DOMRect);
  const all = () => Array.from(region.querySelectorAll<HTMLElement>('.pin-cell'));
  const order = () =>
    all()
      .map((node) => node.dataset['guid'])
      .join('');
  const node = (guid: string) => all().find((one) => one.dataset['guid'] === guid)!;
  const send = (
    type: 'dragEnter' | 'dragOver' | 'drop',
    at: readonly [number, number],
    data: Transfer,
  ) => {
    const event = createEvent[type](region, { dataTransfer: data });
    Object.defineProperty(event, 'clientX', { value: LEFT + at[0] });
    Object.defineProperty(event, 'clientY', { value: TOP + at[1] });
    return fireEvent(region, event);
  };
  const start = (guid: string) => {
    const data = new Transfer();
    fireEvent.dragStart(node(guid), { dataTransfer: data });
    return data;
  };
  return { ...utils, region, order, node, all, send, start };
}

const runFrames = () => {
  act(() => {
    const due = [...frames.values()];
    frames.clear();
    for (const callback of due) callback(0);
  });
};

beforeEach(() => {
  frames = new Map();
  let id = 0;
  requestFrame.mockReset().mockImplementation((callback) => {
    frames.set(++id, callback);
    return id;
  });
  vi.stubGlobal('requestAnimationFrame', requestFrame);
  vi.spyOn(window, 'cancelAnimationFrame').mockImplementation((frame) => {
    frames.delete(frame);
  });
  animate.mockClear();
  Object.defineProperty(Element.prototype, 'animate', { value: animate, configurable: true });
});

afterEach(() => {
  endSidebarDrag();
  Reflect.deleteProperty(Element.prototype, 'animate');
  vi.unstubAllGlobals();
  vi.restoreAllMocks();
  vi.useRealTimers();
});

describe('dragging a pinned cell', () => {
  it('lets every cell be dragged, never an image in it', () => {
    const { all, region } = setup([
      cell('A', { tab: 3, favicon: 1 }),
      cell('B', { stored: 2 }),
      cell('S', { stored: 1, panes: [cell('T', { tab: 4, favicon: 1 })] }),
    ]);
    expect(all().map((node) => node.getAttribute('draggable'))).toEqual(['true', 'true', 'true']);
    const images = Array.from(region.querySelectorAll('img'));
    expect(images.map((image) => image.getAttribute('draggable'))).toEqual(
      Array<string>(4).fill('false'),
    );
  });

  it('carries only its own empty marker and allows a move', () => {
    const { start } = setup();
    const data = start('B');
    expect(data.types).toEqual([PIN_DRAG_TYPE]);
    expect(data.values.get(PIN_DRAG_TYPE)).toBe('');
    expect(data.effectAllowed).toBe('move');
  });

  it('makes way under the pointer, the dragged cell the same element', () => {
    const { start, send, order, node } = setup();
    const source = node('A');
    const data = start('A');
    expect(send('dragOver', OVER[2], data)).toBe(false);
    expect(data.dropEffect).toBe('move');
    expect(order()).toBe('BCAD');
    expect(node('A')).toBe(source);
    // Over a gap: accepted, as it is.
    expect(send('dragOver', GAP, data)).toBe(false);
    expect(order()).toBe('BCAD');
    send('dragOver', PAST_LAST, data);
    expect(order()).toBe('BCDA');
    send('dragOver', OVER[0], data);
    expect(order()).toBe('ABCD');
  });

  // The event for an element that comes under the pointer (one it moved onto, or
  // a cell that made way) is a dragenter alone, and on Wayland nothing follows
  // while the pointer rests.
  it('takes the element that comes under the pointer as a dragover does', () => {
    const { start, send, order } = setup();
    const data = start('A');
    send('dragOver', OVER[2], data);
    data.dropEffect = 'none';
    expect(send('dragEnter', OVER[0], data)).toBe(false);
    expect(data.dropEffect).toBe('move');
    expect(order()).toBe('ABCD');
    const other = Object.assign(new Transfer(), { types: ['Files'] });
    expect(send('dragEnter', OVER[0], other)).toBe(true);
  });

  it('takes no drag but its own', () => {
    const { start, send, order, bridge } = setup();
    const other = Object.assign(new Transfer(), { types: ['Files', 'application/x-phi-tab'] });
    expect(send('dragOver', OVER[2], other)).toBe(true);
    // Not even while one of its cells is dragged, nor its marker from elsewhere.
    start('A');
    expect(send('dragOver', OVER[2], other)).toBe(true);
    expect(send('drop', OVER[2], other)).toBe(true);
    expect(order()).toBe('ABCD');
    expect(bridge.sent.filter((message) => message.type === 'pin_move')).toEqual([]);
  });

  it('hides the dragged cell one frame after the start, until the end', () => {
    const { start, node } = setup();
    const data = start('B');
    expect(node('B').style.visibility).toBe('');
    runFrames();
    expect(node('B').style.visibility).toBe('hidden');
    expect(node('A').style.visibility).toBe('');
    fireEvent.dragEnd(node('B'), { dataTransfer: data });
    expect(node('B').style.visibility).toBe('');
    // An end before that frame.
    fireEvent.dragEnd(node('C'), { dataTransfer: start('C') });
    runFrames();
    expect(node('C').style.visibility).toBe('');
  });

  it('sends one move for the order shown and keeps it until the next slice', () => {
    const { start, send, order, node, emit, bridge } = setup();
    let data = start('A');
    send('dragOver', OVER[1], data);
    send('dragOver', OVER[2], data);
    bridge.sent.length = 0;
    // A drop on a gap lands where the order shows.
    expect(send('drop', GAP, data)).toBe(false);
    fireEvent.dragEnd(node('A'), { dataTransfer: data });
    expect(bridge.sent).toEqual([{ type: 'pin_move', guid: 'A', before_guid: 'D' }]);
    expect(order()).toBe('BCAD');
    emit({ window: { maximized: false } } as never);
    expect(order()).toBe('BCAD');
    // The client refused: its slice has the old order.
    emit({ pinned: { items: cells('ABCD') } });
    expect(order()).toBe('ABCD');
    data = start('B');
    send('dragOver', PAST_LAST, data);
    bridge.sent.length = 0;
    send('drop', PAST_LAST, data);
    expect(bridge.sent).toEqual([{ type: 'pin_move', guid: 'B', before_guid: '' }]);
  });

  it('sends nothing for a drop at its own place', () => {
    const { start, send, bridge } = setup();
    const data = start('A');
    send('drop', OVER[0], data);
    const back = start('A');
    send('dragOver', OVER[2], back);
    send('dragOver', OVER[0], back);
    send('drop', OVER[0], back);
    expect(bridge.sent).toEqual([]);
  });

  it.each(['none', 'move'])('goes back on an end without its own drop (%s)', (effect) => {
    const { start, send, order, node, bridge } = setup();
    const data = start('C');
    send('dragOver', OVER[0], data);
    expect(order()).toBe('CABD');
    // A web page that takes the drag makes the end say "move".
    data.dropEffect = effect;
    fireEvent.dragEnd(node('C'), { dataTransfer: data });
    expect(order()).toBe('ABCD');
    expect(bridge.sent).toEqual([]);
  });

  it('keeps the dragged cell at its place in a slice that comes meanwhile', () => {
    const { start, send, order, emit, bridge } = setup();
    const data = start('A');
    send('dragOver', OVER[2], data);
    emit({ pinned: { items: cells('ABXCD') } });
    expect(order()).toBe('BXACD');
    emit({ pinned: { items: cells('AD') } });
    expect(order()).toBe('DA');
    bridge.sent.length = 0;
    send('drop', GAP, data);
    expect(bridge.sent).toEqual([{ type: 'pin_move', guid: 'A', before_guid: '' }]);
  });

  it('ends a drag whose cell left the grid', () => {
    const { start, send, order, emit, bridge } = setup();
    const data = start('A');
    runFrames();
    send('dragOver', OVER[2], data);
    emit({ pinned: { items: cells('BCD') } });
    expect(order()).toBe('BCD');
    expect(send('dragOver', OVER[0], data)).toBe(true);
    send('drop', OVER[0], data);
    expect(bridge.sent).toEqual([]);
    // Pinned again later (an undone removal): not hidden, not moved.
    emit({ pinned: { items: cells('ABCD') } });
    expect(order()).toBe('ABCD');
  });

  it('never hides a cell that left before the frame of its drag and came back', () => {
    const { start, node, emit } = setup();
    start('A');
    emit({ pinned: { items: cells('BCD') } });
    runFrames();
    emit({ pinned: { items: cells('ABCD') } });
    expect(node('A').style.visibility).toBe('');
  });

  it('shows a cell again that left between its drop and the end of its drag', () => {
    const { start, send, node, emit } = setup();
    const data = start('A');
    runFrames();
    send('dragOver', OVER[2], data);
    send('drop', OVER[2], data);
    emit({ pinned: { items: cells('BCD') } });
    emit({ pinned: { items: cells('ABCD') } });
    expect(node('A').style.visibility).toBe('');
  });

  it('slides the cells that changed place from where they were', () => {
    const { start, send, node } = setup();
    const data = start('A');
    send('dragOver', OVER[1], data);
    // A and B changed places: a cell and the gap, 69.3 + 8.
    expect(animate.mock.contexts).toEqual([node('B'), node('A')]);
    const [slide, timing] = animate.mock.calls[0]!;
    expect(timing).toEqual({ duration: 200, easing: 'ease-in-out' });
    const from = /^translate\(([\d.]+)px, 0px\)$/.exec(String(slide[0]?.['transform']));
    expect(Number(from?.[1])).toBeCloseTo(224 / 3 + 8 / 3, 3);
    expect(slide[1]).toEqual({ transform: 'none' });
    animate.mockClear();
    send('dragOver', OVER[1], data);
    expect(animate).not.toHaveBeenCalled();
    fireEvent.dragEnd(node('A'), { dataTransfer: data });
    expect(animate).toHaveBeenCalledTimes(2);
  });

  it('slides nothing with reduced motion, or for a change that is no drag', () => {
    const { start, send, order, emit } = setup();
    emit({ pinned: { items: cells('DABC') } });
    expect(animate).not.toHaveBeenCalled();
    vi.stubGlobal('matchMedia', (query: string) => ({
      matches: query.includes('prefers-reduced-motion'),
    }));
    send('dragOver', OVER[2], start('D'));
    expect(order()).toBe('ABDC');
    expect(animate).not.toHaveBeenCalled();
  });

  it('moves the cells where elements cannot be animated', () => {
    Reflect.deleteProperty(Element.prototype, 'animate');
    const { start, send, order } = setup();
    send('dragOver', OVER[1], start('A'));
    expect(order()).toBe('BACD');
  });

  it('runs no timer and asks for one animation frame', () => {
    vi.useFakeTimers({ toFake: ['setTimeout', 'setInterval'] });
    const { start, send, node } = setup();
    const data = start('A');
    runFrames();
    send('dragOver', OVER[1], data);
    send('dragOver', OVER[2], data);
    send('drop', OVER[2], data);
    fireEvent.dragEnd(node('A'), { dataTransfer: data });
    expect(vi.getTimerCount()).toBe(0);
    expect(requestFrame).toHaveBeenCalledTimes(1);
  });

  it('covers the 5 above and the 6 below its rows and keeps them where they are', () => {
    const { region } = setup();
    // Two rows of 45, 8 apart.
    expect(region.style.height).toBe(`${String(5 + 98 + 6)}px`);
    expect(region.style.paddingTop).toBe('5px');
    expect(region.style.marginTop).toBe('-5px');
    expect(region.style.marginBottom).toBe('-6px');
  });
});

describe('dragging a bookmark row over the cells', () => {
  const mark = (guid: string, over: Partial<BookmarkRowState> = {}): BookmarkRowState => ({
    ...cell(guid),
    folder: false,
    level: 1,
    expanded: false,
    audible: false,
    muted: false,
    ...over,
  });

  /** The grid ABCD and the drag of the bookmark `guid`; '_' is the slot in `shown`. */
  function dragged(guid = 'm') {
    const utils = setup();
    const { emit, region, bridge } = utils;
    const panes = [{ url: 'https://two/', title: '', stored: 0 }];
    const items = [mark('m'), mark('f', { folder: true, url: '' }), mark('s', { panes })];
    emit({ bookmarks: { shown: true, title: 'Work', expanded: true, items } });
    bridge.sent.length = 0;
    const data = new Transfer();
    startSidebarDrag(data as unknown as DataTransfer, { kind: 'bookmark', guid });
    const shown = () =>
      Array.from(region.querySelectorAll<HTMLElement>('.pin-cell, .pin-slot'))
        .map((node) => node.dataset['guid'] ?? '_')
        .join('');
    const leave = (at: readonly [number, number]) => {
      vi.spyOn(region, 'getBoundingClientRect').mockReturnValue(new DOMRect(8, 95, 224, 109));
      const event = createEvent.dragLeave(region, { dataTransfer: data });
      Object.defineProperty(event, 'clientX', { value: LEFT + at[0] });
      Object.defineProperty(event, 'clientY', { value: TOP + at[1] });
      fireEvent(region, event);
    };
    return { ...utils, data, shown, leave };
  }

  it.each(['dragEnter', 'dragOver'] as const)('opens the slot a tab would get on %s', (type) => {
    const { send, data, shown } = dragged();
    expect(send(type, OVER[1], data)).toBe(false);
    expect(data.dropEffect).toBe('move');
    expect(shown()).toBe('A_BCD');
    expect(send(type, GAP, data)).toBe(false);
    expect(shown()).toBe('A_BCD');
    // Below the last row.
    send(type, [30, 101], data);
    expect(shown()).toBe('ABCD_');
  });

  it('opens it at the end when it was over no place yet', () => {
    const { send, data, shown } = dragged();
    send('dragOver', GAP, data);
    expect(shown()).toBe('ABCD_');
  });

  it.each([
    [OVER[1], 'A_BCD', 'B'],
    [[30, 101], 'ABCD_', ''],
  ] as const)('sends one bm_pin and keeps the slot until the next slice', (at, order, before) => {
    const { send, data, shown, emit, bridge } = dragged();
    send('dragOver', at, data);
    expect(send('drop', at, data)).toBe(false);
    expect(bridge.sent).toEqual([{ type: 'bm_pin', guid: 'm', before_guid: before }]);
    // The drag is over.
    expect(send('dragOver', OVER[0], data)).toBe(true);
    endSidebarDrag();
    expect(shown()).toBe(order);
    emit({ bookmarks: { shown: false, title: '', expanded: true, items: [] } });
    expect(shown()).toBe(order);
    emit({ pinned: { items: cells('ABCD') } });
    expect(shown()).toBe('ABCD');
  });

  it('closes the slot outside the grid, not between its cells', () => {
    const { send, data, shown, leave, bridge } = dragged();
    send('dragOver', OVER[1], data);
    leave(OVER[2]);
    expect(shown()).toBe('A_BCD');
    leave([30, 300]);
    expect(shown()).toBe('ABCD');
    expect(bridge.sent).toEqual([]);
  });

  it('closes the slot at an end without a drop', () => {
    const { send, data, shown, bridge } = dragged();
    send('dragOver', OVER[1], data);
    act(() => {
      endSidebarDrag();
    });
    expect(shown()).toBe('ABCD');
    expect(bridge.sent).toEqual([]);
  });

  // One cell for all its pages (Mac PinnedTabViewController.swift:1836-1856).
  it('opens one slot for a split bookmark and sends one bm_pin', () => {
    const { send, data, shown, bridge } = dragged('s');
    send('dragOver', OVER[1], data);
    expect(shown()).toBe('A_BCD');
    expect(send('drop', OVER[1], data)).toBe(false);
    expect(shown()).toBe('A_BCD');
    expect(bridge.sent).toEqual([{ type: 'bm_pin', guid: 's', before_guid: 'B' }]);
  });

  it.each(['f', 'unlisted'])('does not take %s', (guid) => {
    const { send, data, shown, bridge } = dragged(guid);
    for (const type of ['dragEnter', 'dragOver', 'drop'] as const) {
      expect(send(type, OVER[1], data)).toBe(true);
      expect(shown()).toBe('ABCD');
    }
    expect(animate).not.toHaveBeenCalled();
    expect(bridge.sent).toEqual([]);
  });
});
