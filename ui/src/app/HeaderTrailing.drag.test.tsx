// Copyright 2026 Phinomenon Inc.
// Licensed under the Apache License, Version 2.0; see the LICENSE file.

// Dragging a pinned extension's icon at the Balanced web header's right end. What the
// address row's icons do in the same way is in AddressControls.drag.test.tsx.
import { useRef } from 'react';
import { act, createEvent, fireEvent, render } from '@testing-library/react';
import { afterEach, beforeEach, describe, expect, it, vi } from 'vitest';
import type { ClientStore, ExtensionItem, ShellState } from '../bridge';
import { AddressControls } from './AddressControls';
import { App } from './App';
import { EXTENSION_DRAG_TYPE } from './extension-drag';
import { HeaderTrailing } from './HeaderTrailing';
import { makeClient, pressAt, shellFocusedAt } from './test-helpers';

/** The parts of a DataTransfer the header uses (jsdom has none). */
class Transfer {
  types: string[] = [];
  effectAllowed = 'uninitialized';
  dropEffect = 'none';
  setData(type: string) {
    this.types.push(type);
  }
}

const idOf = (letter: string) => letter.toLowerCase().repeat(32);
/** A pinned extension per letter: a capital is pinned by policy. */
const extensions = (letters: string): Pick<ShellState, 'extensions'> => ({
  extensions: {
    items: Array.from(letters, (letter, index): ExtensionItem => ({
      id: idOf(letter),
      name: letter,
      pinned: true,
      pinned_index: index,
      badge_text: '',
      badge_background: '',
      badge_text_color: '',
      visible: true,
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
  reader: false,
};

/** The left end of the icons in the page. */
const LEFT = 100;
/** The page's x inside the left or the right half of the slot at `index`. */
const leftOf = (index: number) => LEFT + index * 26 + 5;
const rightOf = (index: number) => LEFT + index * 26 + 19;
/**
 * A header in which `count` icons fit: 100 for what is left of the bar (the
 * boxes below), 200 for the bar, 60 for the end's other parts.
 */
const widthFor = (count: number) => 360 + 26 * count;

let headerWidth: number;
const animate = vi.fn<Element['animate']>();

/** What a test does with the icons of `root`. */
function iconsOf(root: () => Element) {
  const icons = () => [...root().querySelectorAll<HTMLElement>('.extension-action')];
  const icon = (letter: string) => icons().find((one) => one.title === letter)!;
  const order = () =>
    icons()
      .map((one) => one.title)
      .join('');
  const draggable = () =>
    icons()
      .filter((one) => one.getAttribute('draggable') === 'true')
      .map((one) => one.title)
      .join('');
  const group = () => icons()[0]!.parentElement!;
  /** A drag event at the page's `x`; false when it was accepted. */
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
  const start = (letter: string) => {
    const data = new Transfer();
    fireEvent.dragStart(icon(letter), { dataTransfer: data });
    return data;
  };
  const end = (letter: string, data: Transfer) =>
    fireEvent.dragEnd(icon(letter), { dataTransfer: data });
  return { icons, icon, order, draggable, group, send, start, end };
}

/** The Balanced window with an icon per letter. */
function setup(letters = 'abc', state: ShellState = {}) {
  const utils = makeClient();
  const view = render(<App client={utils.client} />);
  utils.emit({ layout_mode: 'balanced', nav: NAV, ...extensions(letters), ...state });
  utils.bridge.sent.length = 0;
  const trailing = () => view.container.querySelector('.web-trailing')!;
  const moves = () => utils.bridge.sent.filter((message) => message.type === 'extension_move');
  return { ...utils, ...iconsOf(trailing), view, trailing, moves };
}

beforeEach(() => {
  headerWidth = widthFor(7);
  vi.stubGlobal(
    'ResizeObserver',
    class {
      observe = vi.fn();
      unobserve = vi.fn();
      disconnect = vi.fn();
    },
  );
  vi.spyOn(HTMLElement.prototype, 'getBoundingClientRect').mockImplementation(function (
    this: HTMLElement,
  ) {
    // The header is at the page's left end, the parts before the bar end at 100.
    return { left: this.matches('.web-header') ? 0 : LEFT, right: 100, top: 8 } as DOMRect;
  });
  vi.spyOn(HTMLElement.prototype, 'clientWidth', 'get').mockImplementation(function (
    this: HTMLElement,
  ) {
    return this.matches('.web-header') ? headerWidth : 0;
  });
  animate.mockReset();
  Object.defineProperty(Element.prototype, 'animate', { value: animate, configurable: true });
});

afterEach(() => {
  shellFocusedAt(Number.NEGATIVE_INFINITY);
  Reflect.deleteProperty(Element.prototype, 'animate');
  vi.unstubAllGlobals();
  vi.restoreAllMocks();
  vi.useRealTimers();
});

// Mac HeaderExtensionsView.swift:360, :604-608.
describe("which of the header's icons can be dragged", () => {
  it('are those not pinned by policy; the press on the others stays prevented', () => {
    const { draggable, icon } = setup('abF');
    expect(draggable()).toBe('ab');
    expect(fireEvent.mouseDown(icon('a'), { button: 0 })).toBe(true);
    expect(fireEvent.mouseDown(icon('F'), { button: 0 })).toBe(false);
  });

  it('are none in an Incognito window', () => {
    const { draggable, icon } = setup('ab', { window: { mode: 'incognito' } });
    expect(draggable()).toBe('');
    expect(fireEvent.mouseDown(icon('a'), { button: 0 })).toBe(false);
  });
});

describe("a press on one of the header's icons that can be dragged", () => {
  it('gives the web page its keyboard back, runs once and leaves no focus', () => {
    const { icon, bridge } = setup();
    shellFocusedAt(3000);
    pressAt(icon('a'), 0, 2999);
    // What the browser does with it: the button gets the focus, not a visible one.
    const matches = icon('a').matches.bind(icon('a'));
    vi.spyOn(icon('a'), 'matches').mockImplementation(
      (selector) => selector !== ':focus-visible' && matches(selector),
    );
    act(() => {
      icon('a').focus();
    });
    expect(document.activeElement).toBe(icon('a'));
    fireEvent.pointerUp(document.body);
    fireEvent.click(icon('a'));
    expect(document.activeElement).toBe(document.body);
    expect(bridge.sent.map((message) => message.type)).toEqual([
      'focus_content',
      'extension_action',
    ]);
  });
});

describe("a drag over the header's icons", () => {
  // Mac HeaderExtensionsView.swift:565-574, :696-742.
  it('makes way and sends one move with the drop', () => {
    const { start, end, send, order, moves, icon, emit } = setup();
    const source = icon('a');
    const data = start('a');
    expect(send('dragOver', rightOf(2), data)).toBe(false);
    expect(data.dropEffect).toBe('move');
    expect(order()).toBe('bca');
    expect(icon('a')).toBe(source);
    send('drop', rightOf(2), data);
    end('a', data);
    expect(moves()).toEqual([
      { type: 'extension_move', extension: idOf('a'), target: idOf('c'), after: true },
    ]);
    expect(order()).toBe('bca');
    emit(extensions('bca'));
    expect(order()).toBe('bca');
  });

  // Mac HeaderExtensionsView.swift:704-706, :744-756.
  it('shows the listed order off them, the preview back on them, nothing after Escape', () => {
    const { start, end, send, order, bridge, icon, trailing } = setup();
    const data = start('a');
    send('dragOver', rightOf(2), data);
    send('dragLeave', rightOf(2), data, { to: icon('b') });
    expect(order()).toBe('bca');
    send('dragLeave', rightOf(2), data, { to: trailing().querySelector('[aria-label=More]') });
    expect(order()).toBe('abc');
    send('dragOver', rightOf(1), data);
    expect(order()).toBe('bac');
    // Out of the window.
    send('dragLeave', rightOf(1), data);
    end('a', data);
    expect(order()).toBe('abc');
    const again = start('c');
    send('dragOver', leftOf(0), again);
    end('c', again);
    expect(order()).toBe('abc');
    expect(bridge.sent).toEqual([]);
  });

  // The surface that takes it lies over the icons only (Mac HeaderExtensionsView.swift:355-362).
  it('is not taken by the Extensions button or the rest of the group', () => {
    const { start, send, order, trailing } = setup();
    const data = start('a');
    const others = [
      trailing(),
      trailing().querySelector('.header-extensions')!,
      trailing().querySelector('[aria-label=Extensions]')!,
    ];
    for (const on of others) expect(send('dragOver', rightOf(2), data, { on })).toBe(true);
    expect(order()).toBe('abc');
  });

  // Mac HeaderTrailingArea.swift:134.
  it('counts only the icons that fit, and moves the icon among all of them', () => {
    headerWidth = widthFor(3);
    const { start, end, send, order, moves, emit } = setup('abcde');
    expect(order()).toBe('abc');
    const data = start('a');
    send('dragOver', rightOf(4), data);
    expect(order()).toBe('bca');
    send('drop', rightOf(4), data);
    end('a', data);
    expect(moves()).toEqual([
      { type: 'extension_move', extension: idOf('a'), target: idOf('c'), after: true },
    ]);
    // The client's answer: b c a d e.
    emit(extensions('bcade'));
    expect(order()).toBe('bca');
  });

  it('is over when its icon does not fit any more', () => {
    const { start, send, order, moves, emit } = setup('abc');
    const data = start('c');
    send('dragOver', rightOf(2), data);
    headerWidth = widthFor(2);
    emit({ nav: { ...NAV, title: 'x' } });
    expect(order()).toBe('ab');
    headerWidth = widthFor(3);
    emit({ nav: { ...NAV, title: 'y' } });
    expect(order()).toBe('abc');
    expect(send('dragOver', leftOf(0), data)).toBe(true);
    expect(moves()).toEqual([]);
  });

  it('is over when its icon goes with the preview that made it fit', () => {
    const { start, send, order, emit } = setup('abc');
    const data = start('c');
    send('dragOver', leftOf(0), data);
    headerWidth = widthFor(2);
    emit({ nav: { ...NAV, title: 'x' } });
    expect(order()).toBe('ca');
    send('dragLeave', leftOf(0), data);
    expect(order()).toBe('ab');
    expect(send('dragOver', leftOf(0), data)).toBe(true);
    expect(order()).toBe('ab');
  });

  it('works after the window showed no tab', () => {
    const { start, send, order, emit } = setup('abc', { placeholder: { active: true } });
    expect(order()).toBe('');
    emit({ placeholder: { active: false } });
    send('dragOver', rightOf(1), start('a'));
    expect(order()).toBe('bac');
  });
});

// Mac ExtensionManager.swift:178-188.
it('a drag is taken only by the icons it began on', () => {
  const utils = makeClient();
  function Both({ client }: { readonly client: ClientStore }) {
    const header = useRef<HTMLElement>(null);
    return (
      <>
        <div className="sidebar">
          <AddressControls client={client} moved={false} />
        </div>
        <header ref={header} className="web-header">
          <HeaderTrailing
            client={client}
            header={header}
            placeholder={false}
            footerDownloads={{ current: null }}
          />
        </header>
      </>
    );
  }
  const { container } = render(<Both client={utils.client} />);
  utils.emit(extensions('abc'));
  const row = iconsOf(() => container.querySelector('.sidebar')!);
  const header = iconsOf(() => container.querySelector('.web-header')!);
  for (const [from, other] of [
    [row, header],
    [header, row],
  ] as const) {
    const data = from.start('a');
    expect(data.types).toEqual([EXTENSION_DRAG_TYPE]);
    for (const type of ['dragEnter', 'dragOver', 'drop'] as const) {
      expect(other.send(type, rightOf(2), data)).toBe(true);
    }
    expect([row.order(), header.order()]).toEqual(['abc', 'abc']);
    from.send('dragOver', rightOf(2), data);
    expect([from.order(), other.order()]).toEqual(['bca', 'abc']);
    from.end('a', data);
  }
  expect(utils.bridge.sent.filter((message) => message.type === 'extension_move')).toEqual([]);
});

// Mac HeaderExtensionsView.swift:370.
describe('the slide of the icons that make way', () => {
  /** The icons that slid since the last call, each with where it came from. */
  const slides = () => {
    const found = animate.mock.contexts.map((icon, at) => {
      const [frames, options] = animate.mock.calls[at]!;
      expect(options).toEqual({ duration: 120, easing: 'ease-in-out' });
      return [(icon as HTMLElement).title, (frames as Keyframe[])[0]!['transform']];
    });
    animate.mockClear();
    return found;
  };

  it('is 120 ms from the old place, there and back, with no timer', () => {
    vi.useFakeTimers({ toFake: ['setTimeout', 'clearTimeout', 'setInterval', 'clearInterval'] });
    const { start, end, send, emit } = setup();
    const timers = vi.getTimerCount();
    expect(slides()).toEqual([]);
    const data = start('a');
    send('dragOver', rightOf(1), data);
    expect(slides()).toEqual([
      ['b', 'translateX(26px)'],
      ['a', 'translateX(-26px)'],
    ]);
    send('dragOver', rightOf(1), data);
    expect(slides()).toEqual([]);
    send('dragLeave', rightOf(1), data);
    expect(slides()).toEqual([
      ['a', 'translateX(26px)'],
      ['b', 'translateX(-26px)'],
    ]);
    send('drop', rightOf(1), data);
    slides();
    end('a', data);
    emit(extensions('bac'));
    expect(slides()).toEqual([]);
    expect(vi.getTimerCount()).toBe(timers);
  });

  it('is shown for an order that another window gave them too', () => {
    const { emit } = setup();
    emit(extensions('acb'));
    expect(slides()).toEqual([
      ['c', 'translateX(26px)'],
      ['b', 'translateX(-26px)'],
    ]);
  });

  // The group's own place changes with the number of its icons.
  it('is not shown when an icon comes or goes', () => {
    const { emit } = setup();
    emit(extensions('bc'));
    emit(extensions('abc'));
    expect(slides()).toEqual([]);
  });

  it('is left out under reduced motion', () => {
    vi.stubGlobal('matchMedia', (query: string) => ({
      matches: query.includes('prefers-reduced-motion'),
      addEventListener: vi.fn(),
      removeEventListener: vi.fn(),
    }));
    const { start, send, order } = setup();
    send('dragOver', rightOf(1), start('a'));
    expect(order()).toBe('bac');
    expect(slides()).toEqual([]);
  });

  it('is left out where elements cannot be animated', () => {
    Reflect.deleteProperty(Element.prototype, 'animate');
    const { start, send, order } = setup();
    send('dragOver', rightOf(1), start('a'));
    expect(order()).toBe('bac');
  });
});
