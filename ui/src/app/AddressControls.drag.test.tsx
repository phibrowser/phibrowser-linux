// Copyright 2026 Phinomenon Inc.
// Licensed under the Apache License, Version 2.0; see the LICENSE file.

// Dragging a pinned extension's icon along the address row.
import { act, createEvent, fireEvent, render } from '@testing-library/react';
import { afterEach, beforeEach, describe, expect, it, vi } from 'vitest';
import type { ExtensionItem, ShellState } from '../bridge';
import { App } from './App';
import { EXTENSION_DRAG_TYPE } from './extension-drag';
import { dragOf, endSidebarDrag, startSidebarDrag } from './sidebar-drag';
import { makeClient, pressAt, shellFocusedAt } from './test-helpers';

/** The parts of a DataTransfer the row uses (jsdom has none). */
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

const idOf = (letter: string) => letter.toLowerCase().repeat(32);
/** A pinned extension per letter: a capital is pinned by policy; `hidden` ones do not show on this page. */
const extensions = (letters: string, hidden = '', badge = ''): Pick<ShellState, 'extensions'> => ({
  extensions: {
    items: Array.from(letters, (letter, index): ExtensionItem => ({
      id: idOf(letter),
      name: letter,
      pinned: true,
      pinned_index: index,
      badge_text: badge,
      badge_background: '',
      badge_text_color: '',
      visible: !hidden.includes(letter),
      enabled: true,
      grayscale: false,
      force_pinned: letter !== letter.toLowerCase(),
      icon: '/exticon/3/x/1.png',
    })),
  },
});
const NAV = {
  url: 'https://example.com/',
  copy_url: 'https://example.com/',
  title: '',
  not_secure: '' as const,
  can_go_back: false,
  can_go_forward: false,
  loading: false,
  reader: true,
};

/** The left end of the row's icons in the page. */
const LEFT = 100;
/** The page's x inside the left or the right half of the slot at `index`. */
const leftOf = (index: number) => LEFT + index * 26 + 5;
const rightOf = (index: number) => LEFT + index * 26 + 19;

let frames: Map<number, FrameRequestCallback>;
const requestFrame = vi.fn<typeof window.requestAnimationFrame>();
const runFrames = () => {
  act(() => {
    const due = [...frames.values()];
    frames.clear();
    for (const callback of due) callback(0);
  });
};

function setup(letters = 'abc', state: ShellState = {}, hidden = '') {
  const utils = makeClient();
  const view = render(<App client={utils.client} />);
  utils.emit({ nav: NAV, sidebar: { width: 340 }, ...extensions(letters, hidden), ...state });
  const sidebar = view.container.querySelector<HTMLElement>('.sidebar')!;
  const row = view.container.querySelector<HTMLElement>('.address-controls')!;
  fireEvent.pointerEnter(sidebar);
  requestFrame.mockClear();
  frames.clear();
  utils.bridge.sent.length = 0;
  const icons = () => [...row.querySelectorAll<HTMLElement>('.extension-action')];
  const icon = (letter: string) => icons().find((one) => one.title === letter)!;
  const order = () =>
    icons()
      .map((one) => one.title)
      .join('');
  const hiddenOnes = () =>
    icons()
      .filter((one) => one.style.opacity === '0')
      .map((one) => one.title)
      .join('');
  const group = () => icons()[0]!.parentElement!;
  /** A drag event on the icons at the page's `x`; false when it was accepted. */
  const send = (
    type: 'dragEnter' | 'dragOver' | 'dragLeave' | 'drop',
    x: number,
    data: Transfer,
    { on = group(), to = null }: { on?: Element; to?: Element | null } = {},
  ) => {
    const event = createEvent[type](on, { dataTransfer: data });
    Object.defineProperties(event, { clientX: { value: x }, relatedTarget: { value: to } });
    return fireEvent(on, event);
  };
  /** The dragstart, and the leave of the sidebar the browser sends with it. */
  const start = (letter: string) => {
    const data = new Transfer();
    fireEvent.dragStart(icon(letter), { dataTransfer: data });
    fireEvent.pointerLeave(sidebar);
    return data;
  };
  const end = (letter: string, data: Transfer) =>
    fireEvent.dragEnd(icon(letter), { dataTransfer: data });
  const moves = () => utils.bridge.sent.filter((message) => message.type === 'extension_move');
  const shown = () => {
    expect(row.hasAttribute('inert')).toBe(row.dataset['shown'] !== 'true');
    return row.dataset['shown'] === 'true';
  };
  const parts = { view, sidebar, row, icons, icon, order, hiddenOnes, group, send, start, end };
  return { ...utils, ...parts, moves, shown };
}

beforeEach(() => {
  frames = new Map();
  let id = 0;
  requestFrame.mockReset().mockImplementation((callback) => {
    frames.set(++id, callback);
    return id;
  });
  vi.stubGlobal('requestAnimationFrame', requestFrame);
  vi.stubGlobal(
    'ResizeObserver',
    class {
      observe = vi.fn();
      unobserve = vi.fn();
      disconnect = vi.fn();
    },
  );
  vi.spyOn(window, 'cancelAnimationFrame').mockImplementation((frame) => {
    frames.delete(frame);
  });
  vi.spyOn(HTMLElement.prototype, 'getBoundingClientRect').mockImplementation(
    () => ({ left: LEFT, top: 52 }) as DOMRect,
  );
});

afterEach(() => {
  endSidebarDrag();
  shellFocusedAt(Number.NEGATIVE_INFINITY);
  Reflect.deleteProperty(Element.prototype, 'animate');
  vi.unstubAllGlobals();
  vi.restoreAllMocks();
  vi.useRealTimers();
});

// Mac SideAddressBar.swift:619, ExtensionManager.swift:156-176, :475.
describe('which icons of the address row can be dragged', () => {
  const draggable = (icons: readonly HTMLElement[]) =>
    icons
      .filter((one) => one.getAttribute('draggable') === 'true')
      .map((one) => one.title)
      .join('');

  it('are those not pinned by policy', () => {
    const { icons } = setup('abF');
    expect(draggable(icons())).toBe('ab');
  });

  it('are none while one pinned by policy is before another', () => {
    const { icons, emit } = setup('aFb');
    expect(draggable(icons())).toBe('');
    // Also when that one does not show on this page.
    emit(extensions('aFb', 'F'));
    expect(draggable(icons())).toBe('');
  });

  it('are none in an Incognito window or an Incognito Space', () => {
    const { icons, emit } = setup('ab', { window: { mode: 'incognito' } });
    expect(draggable(icons())).toBe('');
    emit({ window: { mode: 'normal' } });
    expect(draggable(icons())).toBe('ab');
    const space = {
      id: 'i',
      name: 'Incognito',
      color: '#112233',
      icon: 'phi:phi-icon-mail',
      theme: '',
      profile: '',
      profile_id: 'Default',
      kind: 'incognito' as const,
    };
    emit({ spaces: { items: [space], current: 'i', profiles: [] } });
    expect(draggable(icons())).toBe('');
  });

  it('are the buttons, not the pictures in them', () => {
    const { icon } = setup();
    expect(icon('a').querySelector('img')!.getAttribute('draggable')).toBe('false');
  });
});

describe('a press on an icon that can be dragged', () => {
  /** A left press at `time`; false when its default was prevented. */
  const press = (target: Element, time = 0) => {
    const event = new MouseEvent('mousedown', { bubbles: true, cancelable: true, button: 0 });
    Object.defineProperty(event, 'timeStamp', { value: time });
    return target.dispatchEvent(event);
  };
  /** What the browser does with a press it may act on: the button gets the focus, not a visible one. */
  const focusByPress = (target: HTMLElement) => {
    const matches = target.matches.bind(target);
    vi.spyOn(target, 'matches').mockImplementation(
      (selector) => selector !== ':focus-visible' && matches(selector),
    );
    act(() => {
      target.focus();
    });
  };

  // Blink starts no drag from a press whose default was prevented.
  it('is left to the browser, which starts the drag; no other press in the row is', () => {
    const { icon, row } = setup('abF');
    expect(press(icon('a').querySelector('img')!)).toBe(true);
    expect(press(icon('F'))).toBe(false);
    for (const other of row.querySelectorAll('button:not(.extension-action)')) {
      expect(press(other)).toBe(false);
    }
    for (const button of [1, 2]) {
      expect(fireEvent.mouseDown(icon('a'), { button })).toBe(false);
    }
  });

  it('gives the keyboard back to the web page, once', () => {
    const { icon, bridge } = setup();
    shellFocusedAt(3000);
    press(icon('a'), 2999);
    expect(bridge.sent).toEqual([{ type: 'focus_content' }]);
    bridge.sent.length = 0;
    press(icon('a'), 3001);
    expect(bridge.sent).toEqual([]);
  });

  it('runs the action once with the click, and a right press asks for the menu', () => {
    const { icon, bridge } = setup();
    press(icon('a'));
    fireEvent.click(icon('a'));
    expect(bridge.sent.map((message) => message.type)).toEqual(['extension_action']);
    bridge.sent.length = 0;
    pressAt(icon('a'), 2, 0);
    expect(bridge.sent.map((message) => message.type)).toEqual(['extension_context']);
  });

  // Blink drops the press when the focus moves on while it is being set, so the
  // button has it until the press is over.
  it.each(['pointerUp', 'pointerCancel'] as const)(
    'leaves no focus that keeps the row shown (%s)',
    (over) => {
      const { icon, sidebar, shown } = setup();
      press(icon('a'));
      focusByPress(icon('a'));
      expect(document.activeElement).toBe(icon('a'));
      fireEvent[over](document.body);
      expect(document.activeElement).toBe(document.body);
      fireEvent.pointerLeave(sidebar);
      expect(shown()).toBe(false);
    },
  );

  it('does not keep the row shown while it is held either', () => {
    const { icon, sidebar, shown } = setup();
    press(icon('a'));
    focusByPress(icon('a'));
    fireEvent.pointerLeave(sidebar);
    expect(shown()).toBe(false);
  });

  it('leaves the focus of the keyboard alone', () => {
    const { icon, sidebar, shown } = setup();
    vi.spyOn(icon('a'), 'matches').mockReturnValue(true);
    act(() => {
      icon('a').focus();
    });
    fireEvent.pointerUp(document.body);
    fireEvent.pointerLeave(sidebar);
    expect(document.activeElement).toBe(icon('a'));
    expect(shown()).toBe(true);
  });
});

describe('the start of a drag', () => {
  it('carries only its own empty marker and allows a move', () => {
    const { start } = setup();
    const data = start('b');
    expect([...data.values]).toEqual([[EXTENSION_DRAG_TYPE, '']]);
    expect(data.effectAllowed).toBe('move');
  });

  it('is no drag of a tab or a pinned cell', () => {
    const { start } = setup();
    const event = { dataTransfer: start('a') } as unknown as DragEvent;
    expect(dragOf(event)).toBeNull();
    startSidebarDrag(new Transfer() as unknown as DataTransfer, { kind: 'tab', id: 1 });
    expect(dragOf(event)).toBeNull();
  });
});

// The browser says that the pointer left the page when a drag starts.
describe('the row during a drag', () => {
  it('stays shown and takes input until the end', () => {
    const { start, end, send, shown, sidebar } = setup();
    const data = start('a');
    expect(shown()).toBe(true);
    send('dragLeave', 0, data);
    expect(shown()).toBe(true);
    end('a', data);
    expect(shown()).toBe(false);
    fireEvent.pointerEnter(sidebar);
    expect(shown()).toBe(true);
  });

  it('stays shown after the drop too, until the end', () => {
    const { start, end, send, shown } = setup();
    const data = start('a');
    send('dragOver', rightOf(1), data);
    send('drop', rightOf(1), data);
    expect(shown()).toBe(true);
    end('a', data);
    expect(shown()).toBe(false);
  });
});

describe('a drag over the icons', () => {
  it('makes way at the nearest icon, the dragged one the same element', () => {
    const { start, send, order, icon } = setup();
    const source = icon('a');
    const data = start('a');
    expect(send('dragOver', rightOf(2), data)).toBe(false);
    expect(data.dropEffect).toBe('move');
    expect(order()).toBe('bca');
    expect(icon('a')).toBe(source);
    send('dragOver', leftOf(0), data);
    expect(order()).toBe('abc');
  });

  // Mac ExtensionManager.swift:189-194.
  it('keeps the order shown over the dragged icon itself', () => {
    const { start, send, order } = setup();
    const data = start('a');
    send('dragOver', rightOf(1), data);
    expect(order()).toBe('bac');
    for (const x of [leftOf(1), rightOf(1)]) {
      expect(send('dragOver', x, data)).toBe(false);
      expect(order()).toBe('bac');
    }
  });

  // Blink sends a dragenter alone for an element that comes under the pointer,
  // and a release before the next dragover needs its answer.
  it('takes an icon that comes under the pointer as a dragover does', () => {
    const { start, send, order } = setup();
    const data = start('a');
    expect(send('dragEnter', rightOf(1), data)).toBe(false);
    expect(data.dropEffect).toBe('move');
    expect(order()).toBe('bac');
  });

  it('is accepted on the icons only, not on the rest of the row', () => {
    const { start, send, order, row } = setup();
    const data = start('a');
    const others = [row, ...row.querySelectorAll('button:not(.extension-action)')];
    expect(others).toHaveLength(4);
    for (const on of others) expect(send('dragOver', rightOf(2), data, { on })).toBe(true);
    expect(order()).toBe('abc');
  });

  // Mac ExtensionManager.swift:102-105: the ones pinned by policy stay last.
  it('is refused at an icon pinned by policy, the order shown kept', () => {
    const { start, send, order, moves } = setup('abF');
    const data = start('a');
    send('dragOver', rightOf(1), data);
    data.dropEffect = 'none';
    expect(send('dragOver', leftOf(2), data)).toBe(true);
    expect(data.dropEffect).toBe('none');
    expect(order()).toBe('baF');
    send('drop', rightOf(2), data);
    expect(moves()).toEqual([]);
  });

  it('takes no drag but its own', () => {
    const { start, send, order, moves } = setup();
    const other = Object.assign(new Transfer(), {
      types: ['Files', 'text/uri-list', 'application/x-phi-tab', 'application/x-phi-pin'],
    });
    const foreign = Object.assign(new Transfer(), { types: [EXTENSION_DRAG_TYPE] });
    // Its marker with no drag of this row, then anything else during one.
    for (const data of [foreign, other]) {
      for (const type of ['dragEnter', 'dragOver', 'drop'] as const) {
        expect(send(type, rightOf(2), data)).toBe(true);
      }
      start('a');
    }
    expect(order()).toBe('abc');
    expect(moves()).toEqual([]);
  });

  // Mac ExtensionManager.swift:223-232, SideAddressBar.swift:1180-1182.
  it('shows the listed order while it is off them, the slot still empty', () => {
    const { start, send, order, hiddenOnes, icon } = setup();
    const data = start('a');
    runFrames();
    send('dragOver', rightOf(2), data);
    send('dragLeave', rightOf(2), data, { to: icon('b') });
    expect(order()).toBe('bca');
    send('dragLeave', rightOf(2), data, { to: document.body });
    expect(order()).toBe('abc');
    expect(hiddenOnes()).toBe('a');
    send('dragOver', rightOf(1), data);
    expect(order()).toBe('bac');
    // Out of the window.
    send('dragLeave', rightOf(1), data);
    expect(order()).toBe('abc');
  });
});

// Mac SideAddressBar.swift:1072-1080.
describe('the slot of the dragged icon', () => {
  it('is empty from one frame after the start until the end', () => {
    const { start, end, hiddenOnes } = setup();
    const data = start('b');
    expect(hiddenOnes()).toBe('');
    expect(requestFrame).toHaveBeenCalledTimes(1);
    runFrames();
    expect(hiddenOnes()).toBe('b');
    end('b', data);
    expect(hiddenOnes()).toBe('');
  });

  it('is never empty after an end before that frame', () => {
    const { start, end, hiddenOnes } = setup();
    end('b', start('b'));
    runFrames();
    expect(hiddenOnes()).toBe('');
  });
});

describe('the drop', () => {
  it('sends one move and keeps the order until the next list', () => {
    const { start, end, send, order, emit, bridge } = setup();
    const data = start('a');
    send('dragOver', rightOf(2), data);
    expect(send('drop', rightOf(2), data)).toBe(false);
    end('a', data);
    expect(bridge.sent).toEqual([
      { type: 'extension_move', extension: idOf('a'), target: idOf('c'), after: true },
    ]);
    expect(order()).toBe('bca');
    emit({ nav: { ...NAV, title: 'x' } });
    expect(order()).toBe('bca');
    // The client refused: its list has the old order.
    emit(extensions('abc'));
    expect(order()).toBe('abc');
  });

  // Mac SideAddressBar.swift:1056-1066.
  it('counts the place of the drop, not of the last move', () => {
    const { start, send, order, moves } = setup();
    const data = start('a');
    send('dragOver', rightOf(1), data);
    send('drop', rightOf(2), data);
    expect(moves()).toEqual([
      { type: 'extension_move', extension: idOf('a'), target: idOf('c'), after: true },
    ]);
    expect(order()).toBe('bca');
  });

  // The browser may send the drop before the page has drawn the last move.
  it('counts the last move although it is not drawn yet', () => {
    const { start, group, moves, order } = setup();
    const data = start('a');
    const on = group();
    act(() => {
      for (const type of ['dragover', 'dragover', 'drop']) {
        // At its own slot from the second one on.
        const event = new MouseEvent(type, {
          bubbles: true,
          cancelable: true,
          clientX: rightOf(1),
        });
        Object.defineProperty(event, 'dataTransfer', { value: data });
        on.dispatchEvent(event);
      }
    });
    expect(moves()).toEqual([
      { type: 'extension_move', extension: idOf('a'), target: idOf('b'), after: true },
    ]);
    expect(order()).toBe('bac');
  });

  it('sends nothing when the order is the listed one', () => {
    const { start, end, send, order, moves } = setup();
    const data = start('a');
    expect(send('drop', leftOf(0), data)).toBe(false);
    end('a', data);
    const back = start('b');
    send('dragOver', leftOf(0), back);
    send('drop', rightOf(1), back);
    end('b', back);
    expect(moves()).toEqual([]);
    expect(order()).toBe('abc');
  });

  // The list has it, so the move counts it (the client resolves the place).
  it('moves past a pinned one that does not show on this page', () => {
    const { start, send, order, moves } = setup('axb', {}, 'x');
    const data = start('b');
    send('dragOver', rightOf(0), data);
    expect(order()).toBe('ab');
    send('drop', rightOf(0), data);
    expect(moves()).toEqual([
      { type: 'extension_move', extension: idOf('b'), target: idOf('a'), after: true },
    ]);
  });

  it('follows a list that comes before the end of the drag', () => {
    const { start, end, send, order, hiddenOnes, emit } = setup();
    const data = start('a');
    runFrames();
    send('dragOver', rightOf(2), data);
    send('drop', rightOf(2), data);
    expect(hiddenOnes()).toBe('');
    emit(extensions('bcad'));
    expect(order()).toBe('bcad');
    end('a', data);
    expect(order()).toBe('bcad');
  });
});

// The browser gives the page that takes a drop the keyboard; the press left it
// to the web page.
describe('the keyboard after the drop', () => {
  /** A press at 5000 when the shell page got the keyboard at `focused`, then a drag. */
  const pressAndDrag = (focused: number) => {
    const utils = setup();
    shellFocusedAt(focused);
    pressAt(utils.icon('a'), 0, 5000);
    const data = utils.start('a');
    utils.send('dragOver', rightOf(1), data);
    utils.bridge.sent.length = 0;
    const back = () => utils.bridge.sent.filter((m) => m.type === 'focus_content').length;
    return { ...utils, data, back };
  };

  // By the press, not by who has it when the drag starts: the client's answer
  // to the press may come later than that.
  it('goes back to the web page when the press took it from there', () => {
    const { send, data, back } = pressAndDrag(5001);
    send('drop', rightOf(1), data);
    expect(back()).toBe(1);
  });

  it('goes back after a drop that moves nothing too', () => {
    const { send, data, back, emit, moves } = pressAndDrag(5001);
    emit(extensions('bac'));
    send('drop', rightOf(1), data);
    expect(moves()).toEqual([]);
    expect(back()).toBe(1);
  });

  it('stays in the shell page when it was there before the press', () => {
    const { send, data, back } = pressAndDrag(4999);
    send('drop', rightOf(1), data);
    expect(back()).toBe(0);
  });
});

describe('a drag that ends without a drop on the icons', () => {
  // A web page that takes the drag makes the end say "move".
  it.each(['none', 'move'])('shows the listed order again (%s)', (effect) => {
    const { start, end, send, order, hiddenOnes, bridge } = setup();
    const data = start('c');
    runFrames();
    send('dragOver', leftOf(0), data);
    expect(order()).toBe('cab');
    data.dropEffect = effect;
    end('c', data);
    expect(order()).toBe('abc');
    expect(hiddenOnes()).toBe('');
    expect(bridge.sent).toEqual([]);
  });

  // Mac ExtensionManager.swift:142-153.
  it('is off once the pinned order changed, the row shown until the end', () => {
    for (const list of ['bac', 'abC', 'abcd', 'ab']) {
      const { view, start, end, send, order, hiddenOnes, moves, emit, shown } = setup();
      const data = start('a');
      runFrames();
      send('dragOver', rightOf(1), data);
      emit(extensions(list));
      expect(order()).toBe(list);
      expect(hiddenOnes()).toBe('');
      expect(send('dragOver', rightOf(1), data)).toBe(true);
      expect(send('drop', rightOf(1), data)).toBe(true);
      expect(order()).toBe(list);
      expect(moves()).toEqual([]);
      expect(shown()).toBe(true);
      end('a', data);
      expect(shown()).toBe(false);
      view.unmount();
    }
  });

  it('goes on with a list whose pinned order is the same', () => {
    const { start, send, order, hiddenOnes, moves, emit } = setup();
    const data = start('a');
    runFrames();
    send('dragOver', rightOf(1), data);
    emit(extensions('abc', '', '7'));
    expect(order()).toBe('bac');
    expect(hiddenOnes()).toBe('a');
    send('drop', rightOf(1), data);
    expect(moves()).toHaveLength(1);
  });

  // No dragend comes from an element that is gone.
  it.each([
    ['its icon does not show any more', extensions('abc', 'a')],
    ['it is not pinned any more', extensions('bc')],
    ['the icons moved above the pinned tabs', { sidebar: { width: 190 } }],
    ['the window shows its placeholder', { placeholder: { active: true } }],
  ])('is over when %s', (_, state) => {
    const { start, send, order, hiddenOnes, moves, emit, shown } = setup();
    const data = start('a');
    send('dragOver', rightOf(1), data);
    emit(state);
    expect(shown()).toBe(false);
    expect(frames.size).toBe(0);
    emit({ placeholder: { active: false }, sidebar: { width: 340 }, ...extensions('abc') });
    expect(order()).toBe('abc');
    expect(hiddenOnes()).toBe('');
    expect(send('dragOver', rightOf(1), data)).toBe(true);
    expect(moves()).toEqual([]);
  });
});

// Mac SideAddressBar.swift:535-555: the row is rebuilt at once.
it('a whole drag moves nothing gradually and leaves no timer', () => {
  vi.useFakeTimers({ toFake: ['setTimeout', 'clearTimeout', 'setInterval', 'clearInterval'] });
  const animate = vi.fn();
  Object.defineProperty(Element.prototype, 'animate', { value: animate, configurable: true });
  const { start, end, send, emit } = setup();
  const timers = vi.getTimerCount();
  const data = start('a');
  runFrames();
  send('dragOver', rightOf(1), data);
  send('dragLeave', rightOf(1), data);
  send('dragOver', rightOf(2), data);
  send('drop', rightOf(2), data);
  end('a', data);
  emit(extensions('bca'));
  expect(animate).not.toHaveBeenCalled();
  expect(vi.getTimerCount()).toBe(timers);
  expect(requestFrame).toHaveBeenCalledTimes(1);
});
