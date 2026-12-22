// Copyright 2026 Phinomenon Inc.
// Licensed under the Apache License, Version 2.0; see the LICENSE file.

// Dragging a row of the Spaces pane's list. Expectation sources: Mac
// SpacesSettingsView.swift:245-247 (the handle), :305-318 (the drag, the
// hidden source), :206-219 (the drop anywhere on the card), :89-95, :774,
// :827 (a list change, the keys and a rename during a drag) and
// SpacesStripView.swift:188-237 (make way, the drop, the fade).
import { act, cleanup, createEvent, fireEvent, render, screen } from '@testing-library/react';
import { afterEach, beforeEach, describe, expect, it, vi } from 'vitest';
import { FakeSettingsHost } from './fake-host';
import type { SettingsSpace } from './host';
import css from './settings.css?raw';
import { SettingsApp } from './SettingsApp';
import { SPACE_ROW_DRAG_TYPE } from './space-row-drag';

/** The parts of a DataTransfer the list uses (jsdom has none). */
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

const space = (id: string): SettingsSpace => ({
  id,
  name: id,
  icon: 'phi:phi-icon-1',
  theme: 'pure',
  profileId: 'Default',
  deletable: true,
  profileLocked: false,
});
const spacesOf = (ids: string) => Array.from(ids, space);

/** The list's box in the viewport; the rows are 6 in from its top and sides. */
const LIST = { left: 100, top: 90, width: 280, height: 340 };
const ROW = 38;
/** The middle of the row at `index`, from the list's top left. */
const over = (index: number) => [40, 6 + ROW * index + 19] as const;
/** The empty part below the rows, and the card's title, above the list. */
const EMPTY = [40, 300] as const;
const TITLE = [40, -20] as const;

let frames: Map<number, FrameRequestCallback>;
const requestFrame = vi.fn<typeof window.requestAnimationFrame>();
const animate = vi.fn<(frames: Keyframe[], options: KeyframeAnimationOptions) => void>();

function open(ids = 'ABCD') {
  const host = new FakeSettingsHost({
    spaces: spacesOf(ids),
    defaultSpace: 'A',
    profiles: [{ id: 'Default', name: 'Person 1', isDefault: true, spaceCount: 4 }],
  });
  render(<SettingsApp host={host} />);
  fireEvent.click(screen.getByRole('tab', { name: 'Spaces' }));
  const card = document.querySelector<HTMLElement>('.spaces-list-card')!;
  const list = screen.getByRole('listbox');
  const rows = () => Array.from(card.querySelectorAll<HTMLElement>('.space-row'));
  const row = (name: string) =>
    rows().find((one) => one.querySelector('.space-row-name')?.textContent === name)!;
  const order = () =>
    rows()
      .map((one) => one.querySelector('.space-row-name')?.textContent)
      .join('');
  const send = (
    type: 'dragEnter' | 'dragOver' | 'drop',
    at: readonly [number, number],
    data: Transfer,
  ) => {
    const event = createEvent[type](card, { dataTransfer: data });
    Object.defineProperty(event, 'clientX', { value: LIST.left + at[0] });
    Object.defineProperty(event, 'clientY', { value: LIST.top + at[1] });
    // False when a handler prevented the default: the drag is accepted.
    return !fireEvent(card, event);
  };
  const start = (name: string) => {
    const data = new Transfer();
    fireEvent.dragStart(row(name), { dataTransfer: data });
    return data;
  };
  const end = (name: string, data: Transfer) => {
    fireEvent.dragEnd(row(name), { dataTransfer: data });
  };
  const selected = () =>
    rows()
      .filter((one) => one.getAttribute('aria-selected') === 'true')
      .map((one) => one.querySelector('.space-row-name')?.textContent)
      .join('');
  const hidden = () =>
    rows()
      .filter((one) => one.classList.contains('dragged'))
      .map((one) => one.querySelector('.space-row-name')?.textContent)
      .join('');
  return { host, card, list, rows, row, order, send, start, end, selected, hidden };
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
  vi.spyOn(Element.prototype, 'getBoundingClientRect').mockImplementation(function (this: Element) {
    if (this.getAttribute('role') === 'listbox') return new DOMRect(...Object.values(LIST));
    if (!this.classList.contains('space-row')) return new DOMRect();
    const index = Array.from(this.parentElement!.children).indexOf(this);
    const scrolled = this.parentElement!.scrollTop;
    return new DOMRect(LIST.left + 6, LIST.top + 6 + ROW * index - scrolled, 268, ROW);
  });
  vi.spyOn(HTMLElement.prototype, 'offsetHeight', 'get').mockReturnValue(ROW);
  // Without it the list would scroll to show the selected row.
  vi.spyOn(Element.prototype, 'clientHeight', 'get').mockReturnValue(LIST.height);
});

afterEach(() => {
  cleanup();
  Reflect.deleteProperty(Element.prototype, 'animate');
  vi.unstubAllGlobals();
  vi.restoreAllMocks();
  vi.useRealTimers();
});

describe('a row of the Spaces list', () => {
  it('starts with the handle and can be dragged', () => {
    const { rows } = open();
    expect(rows().map((one) => one.firstElementChild?.className)).toEqual(
      Array(4).fill('space-row-handle'),
    );
    expect(rows().map((one) => one.getAttribute('draggable'))).toEqual(Array(4).fill('true'));
    // 12 px, the secondary text colour, white on the selected row.
    const handle = rows()[0]?.querySelector('.space-row-handle svg');
    expect(handle?.getAttribute('width')).toBe('12');
    expect(css).toMatch(/\.space-row-handle \{[^}]*color: var\(--muted\);/);
    expect(css).toMatch(/\[aria-selected='true'\] \.space-row-handle[^{]*\{\s*color: #fff;/);
  });

  it('cannot be dragged while it is renamed; the others can', () => {
    const { row, rows } = open();
    fireEvent.doubleClick(row('B'));
    expect(rows().map((one) => one.getAttribute('draggable'))).toEqual([
      'true',
      'false',
      'true',
      'true',
    ]);
  });

  it('cannot be dragged when it is the only one', () => {
    const { rows } = open('A');
    expect(rows().map((one) => one.getAttribute('draggable'))).toEqual(['false']);
  });
});

describe('dragging a row of the Spaces list', () => {
  it('selects it and carries one empty marker, as a move', () => {
    const { start, selected, host } = open();
    const data = start('B');
    expect(selected()).toBe('B');
    expect([...data.values]).toEqual([[SPACE_ROW_DRAG_TYPE, '']]);
    expect(data.effectAllowed).toBe('move');
    expect(host.calls).toEqual([]);
  });

  it('ends the rename of another row', () => {
    const { start, row, card } = open();
    fireEvent.doubleClick(row('A'));
    start('B');
    expect(card.querySelector('.space-row input')).toBeNull();
  });

  it('does not start from the profile menu or the name field', () => {
    const { row, card, send, order } = open();
    fireEvent.doubleClick(row('A'));
    const field = card.querySelector('.space-row input')!;
    for (const control of [row('B').querySelector('select')!, field]) {
      const data = new Transfer();
      expect(fireEvent.dragStart(control, { dataTransfer: data })).toBe(false);
      expect(data.types).toEqual([]);
      expect(send('dragOver', over(2), data)).toBe(false);
    }
    expect(field.isConnected).toBe(true);
    fireEvent.keyDown(field, { key: 'Escape' });
    expect(order()).toBe('ABCD');
  });

  it('shows the order the drop would make, the same row moved', () => {
    const { start, send, order, row, rows } = open();
    const data = start('B');
    const source = row('B');
    expect(send('dragOver', over(3), data)).toBe(true);
    expect(data.dropEffect).toBe('move');
    expect(order()).toBe('ACDB');
    expect(rows()[3]).toBe(source);
    send('dragOver', over(0), data);
    expect(order()).toBe('BACD');
    expect(rows()[0]).toBe(source);
  });

  it('is accepted anywhere on the card, where the order stays', () => {
    const { start, send, order } = open();
    const data = start('B');
    send('dragOver', over(3), data);
    for (const at of [EMPTY, TITLE, [2, 30], [40, 360]] as const) {
      expect(send('dragOver', at, data)).toBe(true);
      expect(order()).toBe('ACDB');
    }
  });

  // The browser's update for an element that comes under the pointer is a
  // dragenter alone, and on Wayland none follows while the pointer rests.
  it('takes a dragenter as a dragover', () => {
    const { start, send, order } = open();
    const data = start('B');
    expect(send('dragEnter', over(3), data)).toBe(true);
    expect(order()).toBe('ACDB');
    expect(send('dragEnter', EMPTY, data)).toBe(true);
    expect(order()).toBe('ACDB');
  });

  it('counts the rows from the scrolled list', () => {
    const { start, send, order, list } = open();
    const data = start('A');
    list.scrollTop = ROW;
    send('dragOver', over(1), data);
    expect(order()).toBe('BCAD');
  });

  it('takes no other drag', () => {
    const { start, send, end, order } = open();
    const file = new Transfer();
    file.setData('Files', '');
    const old = start('B');
    end('B', old);
    for (const data of [file, old]) {
      expect(send('dragEnter', over(3), data)).toBe(false);
      expect(send('dragOver', over(3), data)).toBe(false);
      expect(send('drop', over(3), data)).toBe(false);
    }
    start('B');
    expect(send('dragOver', over(3), file)).toBe(false);
    expect(order()).toBe('ABCD');
  });

  it('hides the row one frame after the start, its place kept', () => {
    const { start, hidden } = open();
    start('B');
    expect(hidden()).toBe('');
    runFrames();
    expect(hidden()).toBe('B');
    expect(requestFrame).toHaveBeenCalledTimes(1);
    expect(css).toMatch(/\.space-row\.dragged \{\s*opacity: 0;\s*\}/);
  });

  it('hides nothing when it ends before that frame', () => {
    const { start, end, hidden } = open();
    end('B', start('B'));
    runFrames();
    expect(hidden()).toBe('');
  });

  it('asks for one move at the drop and keeps the order until the client answers', () => {
    const { start, send, end, order, hidden, host, row } = open();
    const data = start('B');
    runFrames();
    send('dragOver', over(2), data);
    animate.mockClear();
    expect(send('drop', EMPTY, data)).toBe(true);
    expect(host.calls).toEqual(['moveSpace:B:D']);
    // Shown again at once, faded in (Mac SpacesStripView.swift:230-235).
    expect(hidden()).toBe('');
    expect(animate.mock.contexts).toEqual([row('B')]);
    expect(animate).toHaveBeenCalledWith([{ opacity: 0 }, { opacity: 1 }], {
      duration: 150,
      easing: 'ease-in-out',
    });
    end('B', data);
    expect(order()).toBe('ACBD');
    // The next state's list is followed, also when it is the old order: the
    // store refused the move.
    act(() => {
      host.set({ spaces: spacesOf('ABCD') });
    });
    expect(order()).toBe('ABCD');
    expect(host.calls).toEqual(['moveSpace:B:D']);
  });

  it('asks with no Space after it when it is last', () => {
    const { start, send, host } = open();
    const data = start('B');
    send('dragOver', over(3), data);
    send('drop', over(3), data);
    expect(host.calls).toEqual(['moveSpace:B:']);
  });

  it('asks nothing when it is dropped at its own place', () => {
    const { start, send, end, order, hidden, host } = open();
    const data = start('B');
    runFrames();
    send('dragOver', over(3), data);
    send('dragOver', over(1), data);
    send('drop', over(1), data);
    end('B', data);
    expect(host.calls).toEqual([]);
    expect(order()).toBe('ABCD');
    expect(hidden()).toBe('');
  });

  // A web page that takes the drag makes the end say "move".
  it.each(['none', 'move'])('is undone by an end of its own that says %s', (effect) => {
    const { start, send, end, order, hidden, host } = open();
    const data = start('B');
    runFrames();
    send('dragOver', over(3), data);
    data.dropEffect = effect;
    end('B', data);
    expect(order()).toBe('ABCD');
    expect(hidden()).toBe('');
    expect(host.calls).toEqual([]);
    expect(animate).not.toHaveBeenCalledWith([{ opacity: 0 }, { opacity: 1 }], expect.anything());
  });

  it('keeps its place in a list that comes meanwhile', () => {
    const { start, send, order, host } = open();
    const data = start('A');
    send('dragOver', over(2), data);
    act(() => {
      host.set({ spaces: spacesOf('ABXCD') });
    });
    expect(order()).toBe('BXACD');
    act(() => {
      host.set({ spaces: spacesOf('AD') });
    });
    expect(order()).toBe('DA');
    send('drop', EMPTY, data);
    expect(host.calls).toEqual(['moveSpace:A:']);
  });

  it('ends when its Space is gone', () => {
    const { start, send, order, hidden, host } = open();
    const data = start('A');
    runFrames();
    send('dragOver', over(2), data);
    act(() => {
      host.set({ spaces: spacesOf('BCD') });
    });
    expect(order()).toBe('BCD');
    expect(send('dragOver', over(0), data)).toBe(false);
    send('drop', over(0), data);
    expect(host.calls).toEqual([]);
    act(() => {
      host.set({ spaces: spacesOf('ABCD') });
    });
    expect(order()).toBe('ABCD');
    expect(hidden()).toBe('');
  });

  it('leaves the arrow keys and Enter without effect until it ends', () => {
    const { start, end, list, selected, card } = open();
    const data = start('B');
    for (const key of ['ArrowDown', 'ArrowUp', 'Enter']) fireEvent.keyDown(list, { key });
    expect(selected()).toBe('B');
    expect(card.querySelector('.space-row input')).toBeNull();
    end('B', data);
    fireEvent.keyDown(list, { key: 'ArrowDown' });
    expect(selected()).toBe('C');
  });

  // Mac's animation there does not look at Reduce Motion
  // (SpacesStripView.swift:193).
  it.each([false, true])('slides the rows that changed place (reduced motion %s)', (reduced) => {
    vi.stubGlobal('matchMedia', () => ({
      matches: reduced,
      addEventListener: () => undefined,
      removeEventListener: () => undefined,
    }));
    const { start, send, end, row } = open();
    const data = start('B');
    send('dragOver', over(2), data);
    expect(animate.mock.contexts).toEqual([row('C'), row('B')]);
    expect(animate.mock.calls).toEqual([
      [
        [{ transform: 'translateY(38px)' }, { transform: 'none' }],
        { duration: 150, easing: 'ease-in-out' },
      ],
      [
        [{ transform: 'translateY(-38px)' }, { transform: 'none' }],
        { duration: 150, easing: 'ease-in-out' },
      ],
    ]);
    animate.mockClear();
    send('dragOver', over(2), data);
    expect(animate).not.toHaveBeenCalled();
    end('B', data);
    expect(animate).toHaveBeenCalledTimes(2);
  });

  it('slides nothing for a change that is no drag', () => {
    const { host } = open();
    act(() => {
      host.set({ spaces: spacesOf('DABC') });
    });
    expect(animate).not.toHaveBeenCalled();
  });

  it('moves the rows where elements cannot be animated', () => {
    Reflect.deleteProperty(Element.prototype, 'animate');
    const { start, send, order, host } = open();
    const data = start('B');
    send('dragOver', over(3), data);
    expect(order()).toBe('ACDB');
    send('drop', over(3), data);
    expect(host.calls).toEqual(['moveSpace:B:']);
  });

  it('runs no timer and asks for one animation frame', () => {
    vi.useFakeTimers({ toFake: ['setTimeout', 'setInterval'] });
    const { start, send, end } = open();
    const before = vi.getTimerCount();
    const data = start('B');
    runFrames();
    send('dragOver', over(2), data);
    send('dragOver', over(3), data);
    send('drop', over(3), data);
    end('B', data);
    expect(vi.getTimerCount()).toBe(before);
    expect(requestFrame).toHaveBeenCalledTimes(1);
  });
});
