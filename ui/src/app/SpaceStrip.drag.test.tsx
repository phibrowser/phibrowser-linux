// Copyright 2026 Phinomenon Inc.
// Licensed under the Apache License, Version 2.0; see the LICENSE file.

// Dragging a Space's pip along the strip.
import { act, createEvent, fireEvent, render } from '@testing-library/react';
import { afterEach, beforeEach, describe, expect, it, vi } from 'vitest';
import type { SpaceItem } from '../bridge';
import { dragOf, endSidebarDrag, startSidebarDrag } from './sidebar-drag';
import { SPACE_DRAG_TYPE } from './space-drag';
import { SpaceStrip } from './SpaceStrip';
import { TAB_DRAG_TYPE } from './tab-drag';
import { makeClient } from './test-helpers';
import css from './shell.css?raw';

/** The parts of a DataTransfer the strip uses (jsdom has none). */
class Transfer {
  types: string[] = [];
  readonly values = new Map<string, string>();
  effectAllowed = 'uninitialized';
  dropEffect = 'none';
  readonly setDragImage = vi.fn<(image: Element, x: number, y: number) => void>();
  setData(type: string, value: string) {
    if (!this.types.includes(type)) this.types.push(type);
    this.values.set(type, value);
  }
}

/** A stored Space per capital, an Incognito one for "i", an agent's for "g". */
const spaces = (ids: string): SpaceItem[] =>
  Array.from(ids, (id) => ({
    id,
    name: `Space ${id}`,
    color: '#112233',
    icon: 'phi:phi-icon-mail',
    theme: '',
    profile: '',
    profile_id: 'Default',
    ...(id === 'i' ? { kind: 'incognito' } : id === 'g' ? { kind: 'agent' } : {}),
  }));
const state = (ids: string, current = ids.charAt(0)) => ({
  spaces: { items: spaces(ids), current, profiles: [] },
});

/** The strip's left edge in the page and the room for its pips: seven. */
const LEFT = 8;
const WIDTH = 196;
/** The page's x of the middle of the pip at `index`, and of the gap after it. */
const over = (index: number) => LEFT + index * 28 + 12;
const gapAfter = (index: number) => LEFT + index * 28 + 26;

let frames: Map<number, FrameRequestCallback>;
const requestFrame = vi.fn<typeof window.requestAnimationFrame>();
const animate = vi.fn<(frames: Keyframe[], options: KeyframeAnimationOptions) => void>();

const DRAFT = { icon: 'phi:phi-icon-mail', theme: '' };

function setup(ids = 'ABCD') {
  const utils = makeClient();
  const props = { client: utils.client, onAdd: vi.fn(), realMove: { current: true } };
  const view = render(<SpaceStrip {...props} draft={null} />);
  utils.emit(state(ids));
  utils.bridge.sent.length = 0;
  const strip = () => view.container.querySelector<HTMLElement>('.space-strip')!;
  const viewport = () => view.container.querySelector<HTMLElement>('.space-viewport')!;
  const pips = () =>
    Array.from(view.container.querySelectorAll<HTMLElement>('.space-item[data-space-id]'));
  const order = () =>
    pips()
      .map((pip) => pip.dataset['spaceId'])
      .join('');
  const pip = (id: string) => pips().find((one) => one.dataset['spaceId'] === id)!;
  /** A drag event on the strip at the page's `x`; false when it was accepted. */
  const send = (type: 'dragEnter' | 'dragOver' | 'drop', x: number, data: Transfer, y = 52) => {
    const event = createEvent[type](strip(), { dataTransfer: data });
    Object.defineProperties(event, { clientX: { value: x }, clientY: { value: y } });
    return fireEvent(strip(), event);
  };
  const press = (target: Element, init: PointerEventInit = {}) =>
    fireEvent.pointerDown(target, { button: 0, ...init });
  /** The dragstart that follows a press, on `source`: false when it was refused. */
  const begin = (source: Element, data: Transfer) =>
    fireEvent.dragStart(source, { dataTransfer: data });
  const start = (id: string) => {
    const data = new Transfer();
    press(pip(id));
    begin(pip(id), data);
    utils.bridge.sent.length = 0;
    return data;
  };
  const end = (id: string, data: Transfer) => fireEvent.dragEnd(pip(id), { dataTransfer: data });
  const setDraft = (draft: typeof DRAFT | null) => {
    view.rerender(<SpaceStrip {...props} draft={draft} />);
  };
  const moves = () => utils.bridge.sent.filter((message) => message.type === 'space_move');
  return {
    ...utils,
    view,
    strip,
    viewport,
    pips,
    order,
    pip,
    send,
    press,
    begin,
    start,
    end,
    setDraft,
    moves,
  };
}

const runFrames = () => {
  act(() => {
    const due = [...frames.values()];
    frames.clear();
    for (const callback of due) callback(0);
  });
};
const draggable = (elements: Iterable<Element>) =>
  Array.from(elements, (element) => element.getAttribute('draggable'));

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
  vi.spyOn(HTMLElement.prototype, 'clientWidth', 'get').mockReturnValue(WIDTH);
  vi.spyOn(HTMLElement.prototype, 'getBoundingClientRect').mockImplementation(function (
    this: HTMLElement,
  ) {
    const index = Array.from(this.parentElement?.children ?? []).indexOf(this);
    const left = this.closest('.space-track')
      ? LEFT - (this.closest('.space-viewport')?.scrollLeft ?? 0)
      : LEFT;
    return { left: this.matches('.space-item') ? left + index * 28 : left, top: 40 } as DOMRect;
  });
  animate.mockClear();
  Object.defineProperty(Element.prototype, 'animate', { value: animate, configurable: true });
});

afterEach(() => {
  endSidebarDrag();
  vi.unstubAllGlobals();
  vi.restoreAllMocks();
  vi.useRealTimers();
  Reflect.deleteProperty(Element.prototype, 'animate');
});

describe('which pips can be dragged', () => {
  it('are the stored and the Incognito ones, no agent one', () => {
    const { pips, emit } = setup('ABig');
    expect(draggable(pips())).toEqual(['true', 'true', 'true', 'false']);
    // One stored Space and an Incognito one are two that can change places.
    emit(state('Ai'));
    expect(draggable(pips())).toEqual(['true', 'true']);
  });

  it('are none while one Space could move, or the create form is open', () => {
    const { pips, emit, setDraft, view } = setup('Ag');
    expect(draggable(pips())).toEqual(['false', 'false']);
    emit(state('AB'));
    expect(draggable(pips())).toEqual(['true', 'true']);
    setDraft(DRAFT);
    const all = view.container.querySelectorAll('.space-item, .space-viewport');
    expect(all).toHaveLength(4);
    expect(Array.from(all).filter((one) => one.matches('[draggable="true"]'))).toEqual([]);
  });

  it('are those that show whole, as the row scrolls', () => {
    const { pips, viewport } = setup('ABCDEFGHIJ');
    const whole = () =>
      pips()
        .filter((pip) => pip.draggable)
        .map((pip) => pip.dataset['spaceId'])
        .join('');
    expect(whole()).toBe('ABCDEFG');
    viewport().scrollLeft = 40;
    fireEvent.scroll(viewport());
    expect(whole()).toBe('CDEFGH');
  });
});

describe('the start of a drag', () => {
  it('carries only its own empty marker and allows a move', () => {
    const { start } = setup();
    const data = start('B');
    expect(data.types).toEqual([SPACE_DRAG_TYPE]);
    expect(data.values.get(SPACE_DRAG_TYPE)).toBe('');
    expect(data.effectAllowed).toBe('move');
  });

  it('still switches on the press', () => {
    const { press, pip, bridge } = setup();
    press(pip('B'));
    expect(bridge.sent).toEqual([{ type: 'space_select', space_id: 'B' }]);
  });

  it('draws the icon alone, where it was under the pointer', () => {
    const { press, begin, pip } = setup();
    const data = new Transfer();
    const icon = pip('B').querySelector('svg')!;
    // 2 in from its pip on every side.
    vi.spyOn(icon, 'getBoundingClientRect').mockReturnValue({
      left: LEFT + 30,
      top: 42,
    } as DOMRect);
    press(pip('B'), { clientX: LEFT + 28 + 9, clientY: 40 + 15 });
    begin(pip('B'), data);
    expect(data.setDragImage.mock.calls).toEqual([[icon, 7, 13]]);
  });

  // The press centres the pip where the row scrolls, and the browser takes what
  // is then under the point of the press for the source.
  it('drags the pip that was pressed, whatever is at that point by then', () => {
    const { press, begin, pip, send, order, viewport } = setup();
    const data = new Transfer();
    press(pip('A'));
    expect(begin(pip('C'), data)).toBe(true);
    send('dragOver', over(1), data);
    expect(order()).toBe('BACD');
    fireEvent.dragEnd(pip('C'), { dataTransfer: data });
    expect(order()).toBe('ABCD');
    // A gap: the row itself is the source.
    expect(viewport().draggable).toBe(true);
    press(pip('D'));
    expect(begin(viewport(), data)).toBe(true);
    send('dragOver', over(0), data);
    expect(order()).toBe('DABC');
  });

  it('is refused for a press that was on no pip that can be dragged', () => {
    const { press, begin, pip, viewport, send, order } = setup('ABg');
    const data = new Transfer();
    for (const target of [viewport(), pip('g')]) {
      press(target);
      expect(begin(viewport(), data)).toBe(false);
    }
    press(pip('A'), { button: 2 });
    expect(begin(pip('A'), data)).toBe(false);
    expect(data.types).toEqual([]);
    expect(send('dragOver', over(1), data)).toBe(true);
    expect(order()).toBe('ABg');
  });

  it('takes the hover card away and stops one that was to come', () => {
    vi.useFakeTimers({ toFake: ['setTimeout', 'clearTimeout'] });
    const { press, begin, pip, bridge } = setup();
    const hover = (id: string) => {
      fireEvent.pointerEnter(pip(id));
      fireEvent.pointerMove(pip(id));
    };
    const cards = () =>
      bridge.sent.filter((message) => message.type.startsWith('space_card')).map((m) => m.type);
    hover('A');
    act(() => {
      vi.advanceTimersByTime(300);
    });
    expect(cards()).toEqual(['space_card']);
    // A press with a key held switches nothing and leaves the card up.
    press(pip('A'), { shiftKey: true });
    expect(cards()).toEqual(['space_card']);
    begin(pip('A'), new Transfer());
    expect(cards()).toEqual(['space_card', 'space_card_hide']);
    hover('B');
    press(pip('B'), { shiftKey: true });
    begin(pip('B'), new Transfer());
    act(() => {
      vi.advanceTimersByTime(1000);
    });
    expect(cards()).toEqual(['space_card', 'space_card_hide']);
  });
});

describe('a drag over the strip', () => {
  it('makes way under the pointer, the dragged pip the same element', () => {
    const { start, send, order, pip } = setup();
    const source = pip('A');
    const data = start('A');
    expect(send('dragOver', over(2), data)).toBe(false);
    expect(data.dropEffect).toBe('move');
    expect(order()).toBe('BCAD');
    expect(pip('A')).toBe(source);
    send('dragOver', over(0), data);
    expect(order()).toBe('ABCD');
  });

  it('is accepted everywhere on it, also where nothing changes', () => {
    const { start, send, order } = setup();
    const data = start('A');
    for (const x of [over(0), gapAfter(0), LEFT + WIDTH + 10]) {
      data.dropEffect = 'none';
      expect(send('dragOver', x, data)).toBe(false);
      expect(data.dropEffect).toBe('move');
      expect(order()).toBe('ABCD');
    }
  });

  it('leaves agent Spaces in their places', () => {
    const { start, send, order } = setup('ABCg');
    const data = start('A');
    send('dragOver', over(1), data);
    expect(send('dragOver', over(3), data)).toBe(false);
    expect(order()).toBe('BACg');
  });

  it('moves an Incognito Space among the stored ones, and one of them past it', () => {
    const { start, end, send, order } = setup('ABig');
    const own = start('i');
    send('dragOver', over(0), own);
    expect(order()).toBe('iABg');
    end('i', own);
    expect(order()).toBe('ABig');
    send('dragOver', over(2), start('A'));
    expect(order()).toBe('BiAg');
  });

  it('finds the pips of a scrolled row, one that peeks too', () => {
    const { start, send, order, viewport } = setup('ABCDEFGHIJ');
    viewport().scrollLeft = 40;
    fireEvent.scroll(viewport());
    const data = start('D');
    // The second pip shows its last 12.
    send('dragOver', LEFT + 5, data);
    expect(order()).toBe('ADBCEFGHIJ');
  });

  // The event for a pip that comes under the pointer (one it moved onto, or one
  // that made way) is a dragenter alone, and on Wayland nothing follows while
  // the pointer rests.
  it('takes the pip that comes under the pointer as a dragover does', () => {
    const { start, send, order } = setup();
    const data = start('A');
    expect(send('dragEnter', over(2), data)).toBe(false);
    expect(data.dropEffect).toBe('move');
    expect(order()).toBe('BCAD');
  });

  it('takes no drag but its own', () => {
    const { start, send, order, moves } = setup();
    const other = Object.assign(new Transfer(), {
      types: ['Files', 'text/uri-list', 'application/x-phi-tab', 'application/x-phi-pin'],
    });
    const foreign = Object.assign(new Transfer(), { types: [SPACE_DRAG_TYPE] });
    // Its marker with no drag of this strip, then anything else during one.
    for (const data of [foreign, other]) {
      for (const type of ['dragEnter', 'dragOver', 'drop'] as const) {
        expect(send(type, over(2), data)).toBe(true);
      }
      start('A');
    }
    expect(order()).toBe('ABCD');
    expect(moves()).toEqual([]);
  });

  it('is no drag of a tab or a pinned cell', () => {
    const { start } = setup();
    const event = { dataTransfer: start('A') } as unknown as DragEvent;
    expect(dragOf(event)).toBeNull();
    // Nor with one of those left over.
    startSidebarDrag(new Transfer() as unknown as DataTransfer, { kind: 'tab', id: 1 });
    expect(dragOf(event)).toBeNull();
    expect(event.dataTransfer?.types).not.toContain(TAB_DRAG_TYPE);
  });
});

describe('the slot of the dragged pip', () => {
  it('is empty from one frame after the start until the end', () => {
    const { start, end, pip } = setup();
    const data = start('B');
    expect(pip('B').style.opacity).toBe('');
    expect(requestFrame).toHaveBeenCalledTimes(1);
    runFrames();
    expect(pip('B').style.opacity).toBe('0');
    expect(pip('A').style.opacity).toBe('');
    end('B', data);
    expect(pip('B').style.opacity).toBe('');
  });

  it('is never empty after an end before that frame', () => {
    const { start, end, pip } = setup();
    end('B', start('B'));
    runFrames();
    expect(pip('B').style.opacity).toBe('');
  });
});

describe('the drop', () => {
  it('sends one move for the order shown and keeps it until the next list', () => {
    const { start, end, send, order, emit, bridge } = setup();
    const data = start('B');
    send('dragOver', over(2), data);
    send('dragOver', over(0), data);
    // On a gap: it lands where the order shows.
    expect(send('drop', gapAfter(5), data)).toBe(false);
    end('B', data);
    expect(bridge.sent).toEqual([{ type: 'space_move', space_id: 'B', before_space_id: 'A' }]);
    expect(order()).toBe('BACD');
    emit({ window: { maximized: false } } as never);
    expect(order()).toBe('BACD');
    // The client refused: its list has the old order.
    emit(state('ABCD'));
    expect(order()).toBe('ABCD');
  });

  // The browser may send the drop before the page has drawn the last move.
  it('counts the last move although it is not drawn yet', () => {
    const { start, strip, order, moves } = setup();
    const data = start('A');
    act(() => {
      for (const [type, x] of [
        ['dragover', over(1)],
        ['dragover', over(2)],
        ['drop', over(2)],
      ] as const) {
        const event = new MouseEvent(type, { bubbles: true, cancelable: true, clientX: x });
        Object.defineProperty(event, 'dataTransfer', { value: data });
        strip().dispatchEvent(event);
      }
    });
    expect(moves()).toEqual([{ type: 'space_move', space_id: 'A', before_space_id: 'D' }]);
    expect(order()).toBe('BCAD');
  });

  it('follows a list that comes before the end of the drag', () => {
    const { start, end, send, order, pip, emit } = setup();
    const data = start('A');
    runFrames();
    send('dragOver', over(2), data);
    send('drop', over(2), data);
    expect(order()).toBe('BCAD');
    emit(state('BCADE'));
    expect(order()).toBe('BCADE');
    end('A', data);
    expect(order()).toBe('BCADE');
    expect(pip('A').style.opacity).toBe('');
  });

  it('names no Space before an agent one', () => {
    const { start, send, moves } = setup('ABCig');
    const data = start('A');
    send('dragOver', over(3), data);
    send('drop', over(3), data);
    expect(moves()).toEqual([{ type: 'space_move', space_id: 'A', before_space_id: '' }]);
  });

  it('names an Incognito Space, the dragged one or the one after it', () => {
    const { start, end, send, moves, emit } = setup('ABi');
    const own = start('i');
    send('dragOver', over(1), own);
    send('drop', over(1), own);
    end('i', own);
    expect(moves()).toEqual([{ type: 'space_move', space_id: 'i', before_space_id: 'B' }]);
    emit(state('ABi'));
    const data = start('A');
    send('dragOver', over(1), data);
    send('drop', over(1), data);
    expect(moves()).toEqual([{ type: 'space_move', space_id: 'A', before_space_id: 'i' }]);
  });

  it('sends nothing when the order is the listed one', () => {
    const { start, end, send, order, moves } = setup();
    const data = start('A');
    expect(send('drop', over(0), data)).toBe(false);
    end('A', data);
    const back = start('A');
    send('dragOver', over(2), back);
    send('dragOver', over(0), back);
    send('drop', over(0), back);
    end('A', back);
    expect(moves()).toEqual([]);
    expect(order()).toBe('ABCD');
  });
});

describe('a drag that ends without a drop on the strip', () => {
  // A web page that takes the drag makes the end say "move".
  it.each(['none', 'move'])('shows the listed order again (%s)', (effect) => {
    const { start, end, send, order, bridge } = setup();
    const data = start('C');
    send('dragOver', over(0), data);
    expect(order()).toBe('CABD');
    data.dropEffect = effect;
    end('C', data);
    expect(order()).toBe('ABCD');
    expect(bridge.sent).toEqual([]);
  });

  it('is over when the dragged Space left the list', () => {
    const { start, send, order, emit, pip, moves } = setup();
    const data = start('A');
    send('dragOver', over(2), data);
    emit(state('BCD'));
    expect(order()).toBe('BCD');
    expect(send('dragOver', over(0), data)).toBe(true);
    expect(send('drop', over(0), data)).toBe(true);
    expect(moves()).toEqual([]);
    // It is back (an undone deletion): shown, not moved.
    runFrames();
    emit(state('ABCD'));
    expect(order()).toBe('ABCD');
    expect(pip('A').style.opacity).toBe('');
  });

  // No dragend comes from an element that is gone.
  it('is over when the element the browser drags is gone', () => {
    const { press, begin, pip, send, order, emit } = setup();
    const data = new Transfer();
    press(pip('A'));
    begin(pip('D'), data);
    runFrames();
    send('dragOver', over(1), data);
    emit(state('ABC'));
    expect(order()).toBe('ABC');
    expect(pip('A').style.opacity).toBe('');
  });

  it('is over when the create form opens', () => {
    const { start, send, order, pip, setDraft, moves } = setup();
    const data = start('A');
    runFrames();
    send('dragOver', over(2), data);
    setDraft(DRAFT);
    expect(order()).toBe('ABCD');
    expect(pip('A').style.opacity).toBe('');
    expect(send('dragOver', over(2), data)).toBe(true);
    send('drop', over(2), data);
    expect(moves()).toEqual([]);
  });

  it('is over when the strip goes', () => {
    const { start, send, view, client, bridge, moves } = setup();
    const data = start('A');
    send('dragOver', over(2), data);
    view.unmount();
    expect(frames.size).toBe(0);
    // The strip is there again while the browser still drags.
    bridge.sent.length = 0;
    const again = render(
      <SpaceStrip client={client} draft={null} onAdd={vi.fn()} realMove={{ current: true }} />,
    );
    const strip = again.container.querySelector('.space-strip')!;
    expect(fireEvent.dragOver(strip, { dataTransfer: data })).toBe(true);
    fireEvent.drop(strip, { dataTransfer: data });
    expect(again.container.querySelector('.space-item')?.getAttribute('data-space-id')).toBe('A');
    expect(moves()).toEqual([]);
  });
});

describe('a list that comes during a drag', () => {
  it('is shown with the dragged Space where it was', () => {
    const { start, send, order, emit, moves } = setup();
    const data = start('A');
    emit(state('ABDC'));
    expect(order()).toBe('ABDC');
    send('dragOver', over(2), data);
    expect(order()).toBe('BDAC');
    emit(state('ABXCDg'));
    expect(order()).toBe('BXACDg');
    emit(state('ADg'));
    expect(order()).toBe('DAg');
    send('drop', gapAfter(0), data);
    expect(moves()).toEqual([{ type: 'space_move', space_id: 'A', before_space_id: '' }]);
  });
});

describe('the row during a drag', () => {
  /** Ten Spaces, three more than show; what the row was scrolled to, each time. */
  function long(current = 'A') {
    const all = setup('ABCDEFGHIJ');
    const element = all.viewport();
    Object.defineProperty(element, 'scrollWidth', { value: 276 });
    let at = 0;
    const scrolls: number[] = [];
    Object.defineProperty(element, 'scrollLeft', {
      get: () => at,
      set: (to: number) => {
        at = to;
        scrolls.push(to);
      },
    });
    all.emit(state('ABCDEFGHIJ', current));
    scrolls.length = 0;
    return { ...all, scrolls };
  }

  it('is not moved by the wheel until the drag is over', () => {
    const { start, end, viewport, scrolls } = long();
    const data = start('A');
    fireEvent.wheel(viewport(), { deltaY: 56 });
    expect(scrolls).toEqual([]);
    end('A', data);
    scrolls.length = 0;
    // Nor is the wheel's turn kept for later.
    fireEvent.wheel(viewport(), { deltaY: 28 });
    expect(scrolls).toEqual([28]);
  });

  it('centres on the current Space once, after a drag that ends without a drop', () => {
    const { start, end, send, emit, scrolls } = long();
    const data = start('A');
    send('dragOver', over(3), data);
    emit(state('ABCDEFGHIJ', 'F'));
    emit(state('ABCDEFGHIJK', 'F'));
    expect(scrolls).toEqual([]);
    end('A', data);
    // The sixth in the middle: 5 * 28 + 12 - 98.
    expect(scrolls).toEqual([54]);
  });

  it('centres once after a drop, where the order shown has the current Space', () => {
    const { start, end, send, emit, scrolls } = long('F');
    const data = start('F');
    // Scrolled by 54: the fifth is at 4 * 28 - 54.
    send('dragOver', over(4) - 54, data);
    expect(scrolls).toEqual([]);
    send('drop', over(4) - 54, data);
    end('F', data);
    emit(state('ABCDFEGHIJ', 'F'));
    expect(scrolls).toEqual([26]);
  });

  it('shows no pip as hovered', () => {
    const { start, end, send, strip } = setup();
    const data = start('A');
    expect(strip().hasAttribute('data-dragging')).toBe(true);
    send('dragOver', over(1), data);
    expect(strip().hasAttribute('data-dragging')).toBe(true);
    end('A', data);
    expect(strip().hasAttribute('data-dragging')).toBe(false);
    const hovers = css.match(/^.*\.space-item:hover.*$/gm);
    expect(hovers).toEqual([
      ".space-strip:not([data-dragging]) .space-item:hover:not([aria-pressed='true']) {",
    ]);
  });

  it('opens no hover card', () => {
    vi.useFakeTimers({ toFake: ['setTimeout', 'clearTimeout'] });
    const { start, pip, bridge } = setup();
    start('A');
    fireEvent.pointerEnter(pip('B'));
    fireEvent.pointerMove(pip('B'));
    act(() => {
      vi.advanceTimersByTime(1000);
    });
    expect(bridge.sent.filter((message) => message.type === 'space_card')).toEqual([]);
  });
});

describe('the motion', () => {
  /** What was animated since the last call: the pip, the first transform and the options. */
  const motions = () => {
    const all = animate.mock.calls.map(([frames, options], index) => {
      expect(frames).toHaveLength(2);
      expect(frames[1]).toEqual({ transform: 'none' });
      const pip = animate.mock.contexts[index] as HTMLElement;
      return [pip.dataset['spaceId'], frames[0]?.['transform'], options];
    });
    animate.mockClear();
    return all;
  };
  /** 150 ms, added to a slide that still runs. */
  const SLIDE = { duration: 150, easing: 'ease-in-out', composite: 'add' };

  it('slides each pip whose place changed from its old place', () => {
    const { start, send } = setup();
    const data = start('A');
    runFrames();
    expect(motions()).toEqual([]);
    send('dragOver', over(2), data);
    expect(motions()).toEqual([
      ['B', 'translate(28px, 0px)', SLIDE],
      ['C', 'translate(28px, 0px)', SLIDE],
      ['A', 'translate(-56px, 0px)', SLIDE],
    ]);
    send('dragOver', gapAfter(2), data);
    expect(motions()).toEqual([]);
    send('dragOver', over(1), data);
    expect(motions()).toEqual([
      ['A', 'translate(28px, 0px)', SLIDE],
      ['C', 'translate(-28px, 0px)', SLIDE],
    ]);
  });

  it('slides them back when the drag ends without a drop', () => {
    const { start, end, send } = setup();
    const data = start('A');
    send('dragOver', over(1), data);
    motions();
    end('A', data);
    expect(motions()).toEqual([
      ['A', 'translate(28px, 0px)', SLIDE],
      ['B', 'translate(-28px, 0px)', SLIDE],
    ]);
  });

  // Mac SpacesStripRowView.swift:339.
  it('is none for a list that comes, during a drag or not', () => {
    const { start, send, emit, order } = setup();
    emit(state('BACD'));
    const data = start('A');
    send('dragOver', over(2), data);
    motions();
    emit(state('DBAC'));
    expect(order()).toBe('DBAC');
    send('drop', over(2), data);
    emit(state('ABCD'));
    expect(motions().filter(([id]) => id !== 'A')).toEqual([]);
  });

  it('is none when the create form opens', () => {
    const { start, send, setDraft, order } = setup();
    const data = start('A');
    send('dragOver', over(2), data);
    motions();
    setDraft(DRAFT);
    expect(order()).toBe('ABCD');
    expect(motions()).toEqual([]);
  });

  // Mac keeps this motion with Reduce Motion on (SpacesStripRowView.swift:183-189).
  it('is the same where less motion is asked for', () => {
    vi.stubGlobal('matchMedia', () => ({ matches: true }));
    const { start, send } = setup();
    const data = start('A');
    send('dragOver', over(1), data);
    expect(motions()).toHaveLength(2);
    send('drop', over(1), data);
    expect(motions()).toHaveLength(1);
  });

  it('flies the dropped pip from the drag image into its slot, shown at once', () => {
    const { press, begin, pip, send, end } = setup();
    const data = new Transfer();
    // 9 and 15 into the pip.
    press(pip('A'), { clientX: LEFT + 9, clientY: 40 + 15 });
    begin(pip('A'), data);
    runFrames();
    send('dragOver', over(2), data);
    motions();
    send('drop', over(2) + 5, data, 60);
    expect(pip('A').style.opacity).toBe('');
    // The image's corner: 8 + 56 + 12 + 5 - 9 and 60 - 15; the slot's: 8 + 56 and 40.
    const flight = [
      'A',
      'translate(8px, 5px)',
      { duration: 150, easing: 'ease-in-out', composite: 'replace' },
    ];
    expect(motions()).toEqual([flight]);
    end('A', data);
    expect(motions()).toEqual([]);
  });

  it('flies it back to its own slot after a drop that changes nothing', () => {
    const { press, begin, pip, send } = setup();
    const data = new Transfer();
    press(pip('B'), { clientX: over(1), clientY: 52 });
    begin(pip('B'), data);
    send('drop', over(1) + 6, data);
    expect(motions().map(([id, from]) => [id, from])).toEqual([['B', 'translate(6px, 0px)']]);
  });

  it('flies it to where its slot is once the row is centred', () => {
    const { press, begin, pip, send, viewport, emit } = setup('ABCDEFGHIJ');
    emit(state('ABCDEFGHIJ', 'F'));
    expect(viewport().scrollLeft).toBe(54);
    const data = new Transfer();
    press(pip('F'), { clientX: over(5) - 54, clientY: 52 });
    begin(pip('F'), data);
    send('dragOver', over(4) - 54, data);
    motions();
    send('drop', over(4) - 54, data);
    expect(viewport().scrollLeft).toBe(26);
    // The row moved right by 28 under the pointer.
    expect(motions().map(([id, from]) => [id, from])).toEqual([['F', 'translate(-28px, 0px)']]);
  });

  it('is left out where elements cannot be animated', () => {
    Reflect.deleteProperty(Element.prototype, 'animate');
    const { start, send, order } = setup();
    const data = start('A');
    send('dragOver', over(1), data);
    send('drop', over(1), data);
    expect(order()).toBe('BACD');
  });
});

it('runs no timer in a whole drag and asks for one animation frame', () => {
  vi.useFakeTimers({ toFake: ['setTimeout', 'setInterval'] });
  const { start, end, send } = setup();
  const data = start('A');
  runFrames();
  send('dragOver', over(1), data);
  send('dragOver', over(2), data);
  send('drop', over(2), data);
  end('A', data);
  expect(vi.getTimerCount()).toBe(0);
  expect(requestFrame).toHaveBeenCalledTimes(1);
});
