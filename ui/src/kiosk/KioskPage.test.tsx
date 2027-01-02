// Copyright 2026 Phinomenon Inc. All rights reserved.
// Licensed under the Apache License, Version 2.0; see the LICENSE file.

import { StrictMode } from 'react';
import { act, fireEvent, render, screen, within } from '@testing-library/react';
import { afterEach, beforeEach, expect, it, vi } from 'vitest';
import { createWebUiBridge, FakeBridge, type NavState, type ShellState } from '../bridge';
import { pressAt, shellFocusedAt } from '../app/test-helpers';
import { KioskPage } from './KioskPage';

const nav: NavState = {
  url: 'https://first.test/path',
  copy_url: 'https://first.test/committed',
  title: '',
  not_secure: '',
  can_go_back: false,
  can_go_forward: false,
  loading: false,
  reader: false,
};

// Mac: KioskBrowserContentViewController.swift:184-215. Choice: allow a synchronous reply.
it('subscribes before reporting ready to this window', () => {
  class ImmediateBridge extends FakeBridge {
    override ready() {
      super.ready();
      this.emit({ type: 'state', state: { nav } });
    }
  }
  const bridge = new ImmediateBridge();
  render(<KioskPage bridge={bridge} />);
  expect(bridge.readyCount).toBe(1);
  expect(screen.getByRole('toolbar').textContent).toBe('first.test');
});

function update(bridge: FakeBridge, state: ShellState) {
  act(() => {
    bridge.emit({ type: 'state', state });
  });
}

const next = { ...nav, url: 'https://next.test/', can_go_back: true };

// Choice: only nav, content_fullscreen and kiosk may arrive on the dedicated bridge.
it('keeps the latest navigation per window and rejects ordinary shell snapshots', () => {
  const left = new FakeBridge();
  const right = new FakeBridge();
  const a = within(render(<KioskPage bridge={left} />).container);
  const b = within(render(<KioskPage bridge={right} />).container);
  update(left, { nav });
  update(right, { nav });
  update(left, { nav: next });
  update(left, { nav, sidebar: { width: 260 } });
  expect(a.getByRole('toolbar').textContent).toBe('next.test');
  expect(b.getByRole('toolbar').textContent).toBe('first.test');
});

// Choice: a replacement bridge starts empty and ignores callbacks already in flight.
it('drops the old window and its subscription when the bridge changes', () => {
  const old = new FakeBridge();
  const subscribe = vi.spyOn(old, 'subscribe');
  const page = render(<KioskPage bridge={old} />);
  update(old, { nav });
  const fresh = new FakeBridge();
  const listen = fresh.subscribe.bind(fresh);
  const stopped = vi.fn();
  vi.spyOn(fresh, 'subscribe').mockImplementation((listener) => {
    const stop = listen(listener);
    return () => {
      stop();
      stopped();
    };
  });
  page.rerender(<KioskPage bridge={fresh} />);
  expect(screen.queryByRole('toolbar')).toBeNull();
  update(fresh, { nav: next });
  act(() => {
    subscribe.mock.calls[0]![0]({ type: 'state', state: { nav } });
  });
  expect(screen.getByRole('toolbar').textContent).toBe('next.test');
  page.unmount();
  expect(stopped).toHaveBeenCalledOnce();
});

// Choice: follow main.tsx's one ready call per page, including StrictMode.
it('reports ready once even when React replays setup', () => {
  const bridge = new FakeBridge();
  render(
    <StrictMode>
      <KioskPage bridge={bridge} />
    </StrictMode>,
  );
  expect(bridge.readyCount).toBe(1);
  update(bridge, { nav });
  expect(screen.getByRole('toolbar').textContent).toBe('first.test');
});

class LayoutObserver {
  static latest: LayoutObserver;
  static readonly byElement = new WeakMap<Element, LayoutObserver>();
  readonly observe = vi.fn((element: Element) => {
    LayoutObserver.byElement.set(element, this);
  });
  readonly disconnect = vi.fn();

  constructor(readonly report: () => void) {
    LayoutObserver.latest = this;
  }
}

beforeEach(() => {
  vi.stubGlobal('ResizeObserver', LayoutObserver);
});

afterEach(() => {
  vi.unstubAllGlobals();
  vi.restoreAllMocks();
});

const full = { type: 'content_rect', x: 0, y: 0, width: 560, height: 650 };
const underBar = { ...full, y: 38, height: 612 };

// jsdom has no layout. Only the remaining area below the toolbar has this box.
function measure(box: DOMRect) {
  vi.spyOn(HTMLElement.prototype, 'getBoundingClientRect').mockImplementation(function (
    this: HTMLElement,
  ) {
    return this.tagName === 'MAIN' ? box : new DOMRect();
  });
}

// Choice: match App.tsx:49-85 and the content_rect units in bridge/protocol.ts:705-712.
it('reports rounded CSS pixels on mount, layout and zoom, skipping repeats and empty sizes', () => {
  vi.stubGlobal('devicePixelRatio', 2);
  const box = new DOMRect(0, 0, 560, 650);
  measure(box);
  const bridge = new FakeBridge();
  const page = render(<KioskPage bridge={bridge} />);
  expect(bridge.sent).toEqual([full]);
  const observer = LayoutObserver.latest;
  expect(observer.observe).toHaveBeenCalledWith(screen.getByRole('main'));
  observer.report();
  box.width = 0.4;
  observer.report();
  box.width = 400;
  box.height = -1;
  fireEvent.resize(window);
  expect(bridge.sent).toEqual([full]);

  Object.assign(box, { x: 1.7, y: 3.2, width: 450.6, height: 501.4 });
  observer.report();
  const resized = { ...full, x: 2, y: 3, width: 451, height: 501 };
  expect(bridge.sent).toEqual([full, resized]);
  box.width = 449;
  fireEvent.resize(window);
  expect(bridge.sent).toHaveLength(3);
  observer.report();
  expect(bridge.sent).toEqual([full, resized, { ...resized, width: 449 }]);

  page.unmount();
  expect(observer.disconnect).toHaveBeenCalledOnce();
  box.width = 480;
  observer.report();
  fireEvent.resize(window);
  expect(bridge.sent).toHaveLength(3);
});

it('rounds content dimensions independently of edges and replays for a new bridge', () => {
  const box = new DOMRect(100.7, 5.7, 23.6, 24.6);
  measure(box);
  const previous = new FakeBridge();
  const current = new FakeBridge();
  const page = render(<KioskPage bridge={previous} />);
  const retired = LayoutObserver.byElement.get(screen.getByRole('main'))!;
  page.rerender(<KioskPage bridge={current} />);
  const expected = { type: 'content_rect', x: 101, y: 6, width: 24, height: 25 };
  expect(current.sent).toEqual([expected]);
  box.x = 150;
  retired.report();
  expect(previous.sent).toEqual([expected]);
  expect(current.sent).toEqual([expected]);
  fireEvent.resize(window);
  expect(current.sent).toEqual([expected, { ...expected, x: 150 }]);
});

// Choice: the first measurement can predate the host registering this window.
it('replays even an unchanged initial rectangle once on first navigation', () => {
  measure(new DOMRect(0, 38, 560, 612));
  const bridge = new FakeBridge();
  render(
    <StrictMode>
      <KioskPage bridge={bridge} />
    </StrictMode>,
  );
  expect(bridge.sent).toEqual([underBar]);
  update(bridge, { nav });
  expect(bridge.sent).toEqual([underBar, underBar]);
  update(bridge, { nav: next });
  LayoutObserver.latest.report();
  expect(bridge.sent).toHaveLength(2);
});

// Mac: KioskBrowserToolbar.swift:77-94. Choice: yield the full area as in App.tsx:357-369.
it('remeasures on toolbar changes and restores the newest navigation after fullscreen', () => {
  const box = new DOMRect(0, 0, 560, 650);
  measure(box);
  const bridge = new FakeBridge();
  render(<KioskPage bridge={bridge} />);
  Object.assign(box, { y: 38, height: 612 });
  update(bridge, { nav });
  expect(screen.getByRole('toolbar').nextElementSibling).toBe(screen.getByRole('main'));
  expect(bridge.sent).toEqual([full, underBar]);

  Object.assign(box, { y: 0, height: 650 });
  update(bridge, { content_fullscreen: { active: true } });
  expect(screen.queryByRole('toolbar')).toBeNull();
  expect(bridge.sent).toEqual([full, underBar, full]);
  update(bridge, { nav: next });
  expect(screen.queryByRole('toolbar')).toBeNull();

  Object.assign(box, { y: 38, height: 612 });
  update(bridge, { content_fullscreen: { active: false } });
  expect(screen.getByRole('toolbar').textContent).toBe('next.test');
  expect(bridge.sent).toEqual([full, underBar, full, underBar]);
});

// Choice: state slices can arrive in either order or in one update.
it('honours fullscreen received before or together with navigation', () => {
  const bridge = new FakeBridge();
  render(<KioskPage bridge={bridge} />);
  update(bridge, { content_fullscreen: { active: true } });
  update(bridge, { nav });
  expect(screen.queryByRole('toolbar')).toBeNull();
  update(bridge, { nav: next, content_fullscreen: { active: false } });
  expect(screen.getByRole('toolbar').textContent).toBe('next.test');
});

// Mac: KioskBrowserWindowController.swift:1171-1185. The connected
// page offers its own centred panel by default.
it('opens the address of the current window without an opt-in', () => {
  const bridge = new FakeBridge();
  render(<KioskPage bridge={bridge} />);
  update(bridge, { nav: next });
  fireEvent.click(screen.getByRole('button', { name: 'Address' }));
  expect(bridge.sent).toEqual([{ type: 'address_panel', text: next.url, x: 0, y: 0, width: 0 }]);
});

// Choice: the address stays readable before a native panel is available.
it('does not offer address entry on the navigation-only host', () => {
  const bridge = new FakeBridge();
  render(<KioskPage bridge={bridge} addressEnabled={false} />);
  update(bridge, { nav: next });
  const location = screen.getByRole('button', { name: 'Address' });
  expect(location.textContent).toBe('next.test');
  expect(location.hasAttribute('disabled')).toBe(true);
  fireEvent.click(location);
  expect(bridge.sent).toEqual([]);
});

// Mac: CommandDispatcher.swift:306-310. The host picks the committed
// target for the shortcut, independent of toolbar visibility.
it('copies the shortcut target only for the currently attached shell page', () => {
  const writeText = vi.fn().mockResolvedValue(undefined);
  vi.stubGlobal('navigator', { clipboard: { writeText } });
  const old = new FakeBridge();
  const current = new FakeBridge();
  const page = render(<KioskPage bridge={old} />);
  page.rerender(<KioskPage bridge={current} />);
  update(current, { nav, content_fullscreen: { active: true } });
  const copy = { type: 'copy_url' as const, text: 'https://example.test/committed' };
  old.emit(copy);
  expect(writeText).not.toHaveBeenCalled();
  current.emit(copy);
  expect(writeText.mock.calls).toEqual([[copy.text]]);
  page.unmount();
  current.emit(copy);
  expect(writeText).toHaveBeenCalledOnce();
});

// Mac: KioskBrowserWindowController.swift:326-346,1171-1185. Clicks use the centred panel.
it('sends Back and the current address only through the originating bridge', () => {
  const left = new FakeBridge();
  const right = new FakeBridge();
  const a = within(render(<KioskPage bridge={left} addressEnabled />).container);
  const b = within(render(<KioskPage bridge={right} addressEnabled />).container);
  update(left, { nav: next });
  update(right, { nav: next });
  fireEvent.click(a.getByRole('button', { name: 'Back' }));
  fireEvent.click(a.getByRole('button', { name: 'Address' }));
  expect(left.sent).toEqual([
    { type: 'nav_back' },
    { type: 'address_panel', text: next.url, x: 0, y: 0, width: 0 },
  ]);
  expect(right.sent).toEqual([]);
  update(right, { nav: { ...nav, url: 'about:blank', copy_url: '' } });
  expect(b.getAllByRole('button')).toHaveLength(1);
  fireEvent.click(b.getByRole('button', { name: 'Address' }));
  expect(right.sent).toEqual([{ type: 'address_panel', text: '', x: 0, y: 0, width: 0 }]);
  expect(left.sent).toHaveLength(2);
});

const copyButton = { name: 'Copy URL' };

// Mac: BrowserState.swift:2173-2189, KioskBrowserToolbar.swift:711-735,752-756.
it('confirms only a successful write of the committed target', async () => {
  const writeText = vi.fn().mockResolvedValueOnce(undefined).mockRejectedValueOnce(new Error());
  vi.stubGlobal('navigator', { clipboard: { writeText } });
  const bridge = new FakeBridge();
  render(<KioskPage bridge={bridge} />);
  update(bridge, { nav });
  const button = screen.getByRole('button', copyButton);
  const link = button.innerHTML;
  await act(async () => {
    fireEvent.click(button);
    await Promise.resolve();
  });
  expect(button.innerHTML).not.toBe(link);
  await act(async () => {
    fireEvent.click(button);
    await Promise.resolve();
  });
  expect(button.innerHTML).toBe(link);
  expect(writeText.mock.calls).toEqual([[nav.copy_url], [nav.copy_url]]);
  expect(bridge.sent).toEqual([]);
});

// Choice: do not offer an action that cannot be performed.
it.each([{}, { clipboard: {} }])('hides Copy without clipboard writing (%j)', (environment) => {
  vi.stubGlobal('navigator', environment);
  const bridge = new FakeBridge();
  render(<KioskPage bridge={bridge} />);
  update(bridge, { nav });
  expect(screen.queryByRole('button', copyButton)).toBeNull();
});

// Choice: pending feedback belongs to one toolbar, even when two windows show the same URL.
it('discards late copy feedback on navigation or window replacement', async () => {
  const first = Promise.withResolvers<undefined>();
  const second = Promise.withResolvers<undefined>();
  const writeText = vi.fn().mockReturnValueOnce(first.promise).mockReturnValueOnce(second.promise);
  vi.stubGlobal('navigator', { clipboard: { writeText } });
  const bridge = new FakeBridge();
  const page = render(<KioskPage bridge={bridge} />);
  update(bridge, { nav });
  const button = () => screen.getByRole('button', copyButton);
  const link = button().innerHTML;
  fireEvent.click(button());
  update(bridge, { nav: next });
  await act(async () => {
    first.resolve(undefined);
    await first.promise;
  });
  expect(button().innerHTML).toBe(link);

  fireEvent.click(button());
  const replacement = new FakeBridge();
  page.rerender(<KioskPage bridge={replacement} />);
  update(replacement, { nav: next });
  await act(async () => {
    second.resolve(undefined);
    await second.promise;
  });
  expect(button().innerHTML).toBe(link);
  expect(writeText).toHaveBeenCalledTimes(2);
});

const extensions = { name: 'Extensions' };

// The real menu may have no entries. A dedicated host advertises
// the action, and replacing the bridge drops that capability.
it('enables the menu only for a host that sent its extensions slice', () => {
  const bridge = new FakeBridge();
  const page = render(<KioskPage bridge={bridge} />);
  update(bridge, { nav });
  expect(screen.queryByRole('button', extensions)).toBeNull();
  update(bridge, { extensions: { items: [] } });
  expect(screen.getByRole('button', extensions)).toBeTruthy();
  const nextBridge = new FakeBridge();
  page.rerender(<KioskPage bridge={nextBridge} />);
  update(nextBridge, { nav });
  expect(screen.queryByRole('button', extensions)).toBeNull();
});

// Choice: exercise the same versioned messages as the WebUI, including the ready reply.
// Mac: KioskBrowserToolbar.swift:634-641, HeaderExtensionsView.swift:301-309.
it('uses only this WebUI channel for navigation and the optional extensions menu', () => {
  let receive: (json: string) => void;
  const post = (state: unknown) => {
    receive(JSON.stringify({ v: 1, type: 'state', state }));
  };
  const send = vi.fn((name: string, args: string[]) => {
    if (name === 'ready' && args.length === 0) post({ nav });
  });
  const target = {
    chrome: { send },
    set phiShell(port: { onMessage(json: unknown): void }) {
      receive = (json) => {
        port.onMessage(json);
      };
    },
  };
  const bridge = createWebUiBridge(target as unknown as Window);
  const command = (message: object) => ['phi', [JSON.stringify({ v: 1, ...message })]];
  extensionBox(new DOMRect(100.7, 5.1, 23.6, 24));
  render(<KioskPage bridge={bridge} addressEnabled extensionsEnabled />);
  expect(send.mock.calls).toEqual([['ready', []], command(anchor)]);
  expect(screen.getByRole('toolbar').textContent).toBe('first.test');

  const warn = vi.spyOn(console, 'warn').mockImplementation(() => undefined);
  act(() => {
    post({ nav: next });
    post({ nav: { ...nav, can_go_back: 1 } });
    post({ nav, sidebar: { width: 260 }, content_fullscreen: { active: true } });
  });
  expect(warn).toHaveBeenCalledOnce();
  expect(screen.getByRole('toolbar').textContent).toBe('next.test');
  act(() => {
    post({ content_fullscreen: { active: true } });
  });
  expect(screen.queryByRole('toolbar')).toBeNull();
  act(() => {
    post({ content_fullscreen: { active: false } });
  });
  fireEvent.click(screen.getByRole('button', { name: 'Back' }));
  fireEvent.click(screen.getByRole('button', { name: 'Address' }));
  const button = screen.getByRole('button', extensions);
  vi.stubGlobal('innerWidth', 760);
  vi.stubGlobal('innerHeight', 460);
  fireEvent.mouseDown(button, { button: 2 });
  fireEvent.mouseDown(button, { button: 0 });
  fireEvent.click(button);
  expect(send.mock.calls.slice(2)).toEqual([
    command(anchor),
    command({ type: 'nav_back' }),
    command({ type: 'address_panel', text: next.url, x: 0, y: 0, width: 0 }),
    command({ type: 'extensions_press', left: false }),
    command({ type: 'extensions_press', left: true }),
    command({
      type: 'extensions_menu',
      x: 101,
      y: 5,
      width: 23,
      height: 24,
      view_width: 760,
      view_height: 460,
    }),
  ]);
});

function extensionBox(box: DOMRect) {
  vi.spyOn(HTMLElement.prototype, 'getBoundingClientRect').mockImplementation(function (
    this: HTMLElement,
  ) {
    return this.getAttribute('aria-label') === extensions.name ? box : new DOMRect();
  });
}

const anchor = { type: 'extensions_button', x: 101, y: 5, width: 23, height: 24 };

// Choice: report the first valid box per mount even when the same host and pixels return.
// Mac: HeaderExtensionsView.swift:268,301-309. Linux uses the button as the popup anchor.
it('reports one anchor per mount after navigation, fullscreen or re-enabling', () => {
  extensionBox(new DOMRect(100.7, 5.1, 23.6, 24));
  const bridge = new FakeBridge();
  const view = (enabled: boolean) => (
    <StrictMode>
      <KioskPage bridge={bridge} extensionsEnabled={enabled} />
    </StrictMode>
  );
  const page = render(view(true));
  expect(screen.queryByRole('button', extensions)).toBeNull();
  expect(bridge.sent).toEqual([]);
  update(bridge, { nav });
  expect(bridge.sent).toEqual([anchor]);
  update(bridge, { nav: next });
  update(bridge, { content_fullscreen: { active: true } });
  expect(screen.queryByRole('button', extensions)).toBeNull();
  expect(bridge.sent).toEqual([anchor]);
  update(bridge, { content_fullscreen: { active: false } });
  expect(bridge.sent).toEqual([anchor, anchor]);

  page.rerender(view(false));
  expect(screen.queryByRole('button', extensions)).toBeNull();
  page.rerender(view(true));
  expect(bridge.sent).toEqual([anchor, anchor, anchor]);
});

// Choice: as in ExtensionsMenuButton, remeasure on layout and on a move without a resize.
it('waits for a usable box and reports moves from resize, reflow and navigation', () => {
  const box = new DOMRect(100.7, 5.1, 0, 24);
  extensionBox(box);
  const bridge = new FakeBridge();
  render(<KioskPage bridge={bridge} extensionsEnabled />);
  update(bridge, { nav });
  fireEvent.click(screen.getByRole('button', extensions));
  expect(bridge.sent).toEqual([]);
  // Non-finite coordinates would become null in the WebUI message.
  box.width = Number.POSITIVE_INFINITY;
  fireEvent.resize(window);
  fireEvent.click(screen.getByRole('button', extensions));
  expect(bridge.sent).toEqual([]);
  box.width = 23.6;
  fireEvent.resize(window);
  expect(bridge.sent).toEqual([anchor]);
  const toolbar = screen.getByRole('toolbar');
  const observer = LayoutObserver.byElement.get(toolbar)!;
  observer.report();
  box.x = 90;
  observer.report();
  expect(bridge.sent).toEqual([anchor, { ...anchor, x: 90, width: 24 }]);
  box.x = 40;
  update(bridge, { nav: next });
  expect(bridge.sent.at(-1)).toEqual({ ...anchor, x: 40, width: 24 });
  expect(bridge.sent).toHaveLength(3);
});

// Shell rule 31: the popup restores the owner it found at open time.
it('hands back a keyboard taken by the press before asking for the extensions menu', () => {
  extensionBox(new DOMRect(100, 5, 24, 24));
  const bridge = new FakeBridge();
  render(<KioskPage bridge={bridge} extensionsEnabled />);
  update(bridge, { nav });
  const button = screen.getByRole('button', extensions);
  const press = { type: 'extensions_press', left: true };
  const menu = {
    type: 'extensions_menu',
    x: 100,
    y: 5,
    width: 24,
    height: 24,
    view_width: window.innerWidth,
    view_height: window.innerHeight,
  };
  bridge.sent.length = 0;
  try {
    shellFocusedAt(8000);
    pressAt(button, 0, 7999);
    expect(bridge.sent).toEqual([{ type: 'focus_content' }, press]);
    fireEvent.mouseUp(button);
    expect(bridge.sent).toEqual([{ type: 'focus_content' }, press]);
    fireEvent.click(button);
    expect(bridge.sent).toEqual([{ type: 'focus_content' }, press, menu]);

    // A later press while the shell already owns the keyboard just toggles.
    bridge.sent.length = 0;
    pressAt(button, 0, 9000);
    fireEvent.mouseUp(button);
    fireEvent.click(button);
    expect(bridge.sent).toEqual([press, menu]);
  } finally {
    shellFocusedAt(Number.NEGATIVE_INFINITY);
  }
});

it('reports each press before its own menu request without moving keyboard focus', () => {
  const box = new DOMRect(100.7, 5.7, 23.6, 24.6);
  extensionBox(box);
  const bridge = new FakeBridge();
  render(<KioskPage bridge={bridge} extensionsEnabled />);
  update(bridge, { nav });
  const button = screen.getByRole('button', extensions);
  const observer = LayoutObserver.byElement.get(button)!;
  expect(observer).toBe(LayoutObserver.byElement.get(screen.getByRole('toolbar')));
  expect(button.hasAttribute('title')).toBe(false);
  button.focus();
  const menu = {
    type: 'extensions_menu',
    x: 101,
    y: 6,
    width: 23,
    height: 24,
    view_width: window.innerWidth,
    view_height: window.innerHeight,
  };
  bridge.sent.length = 0;
  fireEvent.mouseDown(button, { button: 2 });
  fireEvent.mouseDown(button, { button: 0 });
  fireEvent.click(button);
  fireEvent.mouseDown(button, { button: 0 });
  box.x = 200.7;
  fireEvent.click(button);
  expect(document.activeElement).toBe(button);
  expect(bridge.sent).toEqual([
    { type: 'extensions_press', left: false },
    { type: 'extensions_press', left: true },
    menu,
    { type: 'extensions_press', left: true },
    { ...menu, x: 201 },
  ]);
});

// Choice: retired observers and bridges must not reach another window with the same URL.
it('keeps press, click and late layout callbacks local to the live button', () => {
  const box = new DOMRect(100.7, 5.1, 23.6, 24);
  extensionBox(box);
  const old = new FakeBridge();
  const other = new FakeBridge();
  const page = render(<KioskPage bridge={old} extensionsEnabled />);
  const peer = render(<KioskPage bridge={other} extensionsEnabled />);
  update(old, { nav });
  update(other, { nav });
  const toolbar = within(page.container).getByRole('toolbar');
  const retired = LayoutObserver.byElement.get(toolbar)!;
  const button = within(peer.container).getByRole('button', extensions);
  fireEvent.mouseDown(button, { button: 0 });
  box.x = 200;
  fireEvent.click(button);
  expect(other.sent).toEqual([
    anchor,
    { type: 'extensions_press', left: true },
    {
      type: 'extensions_menu',
      x: 200,
      y: 5,
      width: 24,
      height: 24,
      view_width: window.innerWidth,
      view_height: window.innerHeight,
    },
  ]);
  const fresh = new FakeBridge();
  page.rerender(<KioskPage bridge={fresh} extensionsEnabled />);
  update(fresh, { nav });
  expect(retired.disconnect).toHaveBeenCalledOnce();
  box.x = 300;
  retired.report();
  update(old, { nav: next });
  expect(old.sent).toEqual([anchor]);
  expect(fresh.sent).toEqual([{ ...anchor, x: 200, width: 24 }]);
  const current = LayoutObserver.byElement.get(within(page.container).getByRole('toolbar'))!;
  page.unmount();
  expect(current.disconnect).toHaveBeenCalledOnce();
  current.report();
  fireEvent.resize(window);
  expect(fresh.sent).toHaveLength(1);
});

const kiosk = {
  incognito: false,
  fullscreen: false,
  busy: false,
  space_menu: true,
  profile_menu: true,
  keys: { copy_url: '', open_in_space: 'Ctrl+O', choose_space: 'Ctrl+Shift+O' },
  profile: { id: 'Default', name: 'Personal' },
  primary_space: { id: 's-2', name: 'Reading', icon: 'book', offer: 7 },
};
const box = { x: 500, y: 7, width: 20, height: 24 };

function boxed() {
  vi.spyOn(HTMLElement.prototype, 'getBoundingClientRect').mockReturnValue(
    new DOMRect(box.x, box.y, box.width, box.height),
  );
}
const sentBy = (bridge: FakeBridge) =>
  bridge.sent.filter(({ type }) => type.startsWith('kiosk_') || type === 'profile_menu');

// Mac: KioskBrowserToolbar.swift:109-120,978-1043. The host resolves the
// Space and shows both menus; the page only names the choice or the button.
it('hands the toolbar actions to this window and waits while one is under way', () => {
  boxed();
  const bridge = new FakeBridge();
  const other = new FakeBridge();
  const a = within(render(<KioskPage bridge={bridge} />).container);
  render(<KioskPage bridge={other} />);
  // The slice may come before the first navigation.
  update(bridge, { kiosk });
  expect(a.queryByRole('toolbar')).toBeNull();
  update(bridge, { nav });
  fireEvent.click(a.getByRole('button', { name: 'Open in Reading' }));
  fireEvent.click(a.getByRole('button', { name: 'Choose Space' }));
  fireEvent.click(a.getByRole('button', { name: 'Switch Profile' }));
  const sent = [
    { type: 'kiosk_open_in_space', offer: 7 },
    { type: 'kiosk_space_menu', ...box },
    { type: 'profile_menu', ...box },
  ];
  expect(sentBy(bridge)).toEqual(sent);
  expect(sentBy(other)).toEqual([]);

  update(bridge, { kiosk: { ...kiosk, busy: true } });
  for (const name of ['Open in Reading', 'Choose Space', 'Switch Profile']) {
    expect(a.getByRole<HTMLButtonElement>('button', { name }).disabled).toBe(true);
  }
  update(bridge, { kiosk: { ...kiosk, space_menu: false, profile_menu: false } });
  expect(a.queryByRole('button', { name: 'Choose Space' })).toBeNull();
  expect(a.queryByRole('button', { name: 'Switch Profile' })).toBeNull();
  expect(a.getByText('Personal')).toBeTruthy();
  update(bridge, { kiosk: { ...kiosk, incognito: true } });
  expect(a.queryByRole('button', { name: 'Open in Reading' })).toBeNull();
});

// The keys come in the kiosk slice, with the first state and again whenever
// one changes; the open page follows without being reopened.
it('names the keys of the slice in the tooltips and follows a change', () => {
  vi.stubGlobal('navigator', { clipboard: { writeText: vi.fn() } });
  const bridge = new FakeBridge();
  render(<KioskPage bridge={bridge} />);
  update(bridge, { nav });
  update(bridge, { kiosk });
  const title = (name: string) => screen.getByRole('button', { name }).title;
  expect(title('Open in Reading')).toBe('Open in Reading (Ctrl+O)');
  expect(title('Choose Space')).toBe('Choose Space (Ctrl+Shift+O)');
  expect(title('Copy URL')).toBe('Copy URL');
  update(bridge, {
    kiosk: { ...kiosk, keys: { copy_url: 'Ctrl+Shift+C', open_in_space: '', choose_space: 'F4' } },
  });
  expect(title('Copy URL')).toBe('Copy URL (Ctrl+Shift+C)');
  expect(title('Open in Reading')).toBe('Open in Reading');
  expect(title('Choose Space')).toBe('Choose Space (F4)');
});

// An Incognito page has no Space buttons but keeps its Copy URL key.
it('names the Copy URL key of an Incognito page', () => {
  vi.stubGlobal('navigator', { clipboard: { writeText: vi.fn() } });
  const bridge = new FakeBridge();
  render(<KioskPage bridge={bridge} />);
  update(bridge, { nav });
  update(bridge, {
    kiosk: { ...kiosk, incognito: true, keys: { ...kiosk.keys, copy_url: 'Ctrl+K' } },
  });
  expect(screen.getByRole('button', { name: 'Copy URL' }).title).toBe('Copy URL (Ctrl+K)');
});

// Choice: the keyboard goes back to the page before a menu opens, with or
// without the extensions menu.
it('gives the keyboard back before a menu press without the extensions menu', () => {
  const bridge = new FakeBridge();
  render(<KioskPage bridge={bridge} />);
  update(bridge, { nav });
  update(bridge, { kiosk });
  try {
    shellFocusedAt(8000);
    pressAt(screen.getByRole('button', { name: 'Choose Space' }), 0, 7999);
    expect(bridge.sent.filter(({ type }) => type === 'focus_content')).toHaveLength(1);
  } finally {
    shellFocusedAt(Number.NEGATIVE_INFINITY);
  }
});

// Choice: a key opens the list where a press on its button would.
it('answers the Space list key with the box of its button', () => {
  boxed();
  const bridge = new FakeBridge();
  render(<KioskPage bridge={bridge} />);
  const ask = () => {
    act(() => {
      bridge.emit({ type: 'open_kiosk_space_menu' });
    });
  };
  ask();
  update(bridge, { nav });
  update(bridge, { kiosk: { ...kiosk, busy: true } });
  ask();
  expect(sentBy(bridge)).toEqual([]);
  update(bridge, { kiosk });
  ask();
  expect(sentBy(bridge)).toEqual([{ type: 'kiosk_space_menu', ...box }]);
  update(bridge, { content_fullscreen: { active: true } });
  ask();
  expect(sentBy(bridge)).toHaveLength(1);
});
