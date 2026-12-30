// Copyright 2026 Phinomenon Inc.
// Licensed under the Apache License, Version 2.0; see the LICENSE file.

// The hidden sidebar over the web content: started by the pointer at the window's
// left edge, kept while it is used, and the web content whole again after it.

import { act, fireEvent, render, screen } from '@testing-library/react';
import { afterEach, beforeEach, describe, expect, it, vi } from 'vitest';
import { createClientStore, FakeBridge, type PointerZone } from '../bridge';
import { App } from './App';

let observers: (() => void)[] = [];
let drawnWidth = 260;
/** Called in the commit that shows the sidebar, before anything React leaves for later. */
let onSidebarLaidOut: (() => void) | undefined;

class FakeResizeObserver {
  constructor(callback: () => void) {
    observers.push(callback);
  }
  observe(target: Element): void {
    // jsdom has no layout: the test calls the callbacks.
    if (target.classList.contains('sidebar')) onSidebarLaidOut?.();
  }
  unobserve(): void {
    // As above.
  }
  disconnect(): void {
    // As above.
  }
}

beforeEach(() => {
  observers = [];
  drawnWidth = 260;
  onSidebarLaidOut = undefined;
  vi.useFakeTimers();
  vi.stubGlobal('ResizeObserver', FakeResizeObserver);
  vi.spyOn(Element.prototype, 'getBoundingClientRect').mockImplementation(function (this: Element) {
    // The strip keeps its full width while the sidebar slides away.
    if (this.classList.contains('bottom-space-strip')) return new DOMRect(0, 700, drawnWidth, 32);
    if (this.classList.contains('bottom-space-viewport'))
      return new DOMRect(10, 700, drawnWidth - 20, 32);
    if (!this.classList.contains('sidebar')) return new DOMRect();
    // The revealed sidebar stands 5 inside the window's edges, the docked one on them.
    return this.closest('[data-sidebar-revealed]')
      ? new DOMRect(5, 5, drawnWidth, 790)
      : new DOMRect(0, 0, drawnWidth, 800);
  });
});

afterEach(() => {
  vi.useRealTimers();
  vi.unstubAllGlobals();
  vi.restoreAllMocks();
});

const HIDDEN = { layout_mode: 'performance', sidebar: { width: 260, hidden: true } };
const SPACES = {
  current: 'a',
  items: [
    {
      id: 'a',
      name: 'A',
      color: '',
      icon: '',
      theme: '',
      profile: '',
      profile_id: 'Default',
    },
  ],
  profiles: [{ id: 'Default', name: 'Person 1' }],
};

function setup(first: Record<string, unknown> = HIDDEN) {
  const bridge = new FakeBridge();
  const view = render(<App client={createClientStore(bridge)} />);
  const emit = (state: Record<string, unknown>) => {
    act(() => {
      bridge.emit({ type: 'state', state });
    });
  };
  const pass = (ms: number) => {
    act(() => {
      vi.advanceTimersByTime(ms);
    });
  };
  emit(first);
  pass(1000);
  return {
    bridge,
    emit,
    pass,
    unmount: view.unmount,
    openForm: () => {
      act(() => {
        bridge.emit({ type: 'open_create_form' });
      });
    },
    zone: (zone: PointerZone) => {
      act(() => {
        bridge.emit({ type: 'pointer_zone', zone });
      });
    },
    overlay: (open: boolean) => {
      act(() => {
        bridge.emit({ type: 'overlay_open', open });
      });
    },
    shell: () => document.querySelector<HTMLElement>('.shell')!,
    aside: () => document.querySelector<HTMLElement>('aside.sidebar')!,
    shown: () => document.querySelector('.shell[data-sidebar-revealed]') !== null,
    covers: () => bridge.sent.filter((m) => m.type === 'content_cover').map((m) => m.left),
  };
}

/** Shown from the edge, the pointer in the sidebar, its shortest time over. */
function revealed(first?: Record<string, unknown>) {
  const s = setup(first);
  s.zone('left_edge');
  s.pass(150);
  fireEvent.pointerEnter(s.aside());
  s.zone('elsewhere');
  s.pass(1000);
  expect(s.shown()).toBe(true);
  return s;
}

describe.each(['performance', 'balanced'])('the hidden sidebar at the left edge (%s)', (mode) => {
  const first = { ...HIDDEN, layout_mode: mode };

  // Mac: SidebarSpacesStripFooter.swift:496-509. The docked and floating
  // views in this window share a scroll position, other windows do not.
  it('keeps this window scrolled across hiding, revealing and docking', () => {
    const spaces = {
      ...SPACES,
      items: Array.from('abcdefghijklmnopqrstuv', (id) => ({ ...SPACES.items[0], id, name: id })),
    };
    const initial = {
      layout_mode: mode,
      spaces,
      sidebar: { width: 260 },
      sidebar_space_strip_position: 'bottom',
    };
    const s = setup(initial);
    const slot = () => s.aside().querySelector<HTMLElement>('[data-space-id="b"]')!;
    expect(slot().style.left).toBe('14px');
    fireEvent.wheel(s.aside().querySelector('.bottom-space-viewport')!, { deltaY: 12 });
    expect(slot().style.left).toBe('2px');
    s.emit(first);
    s.pass(1000);
    s.zone('left_edge');
    s.pass(150);
    expect(s.shown()).toBe(true);
    expect(slot().style.left).toBe('2px');
    s.emit({ sidebar: { width: 260 } });
    expect(s.shown()).toBe(false);
    expect(slot().style.left).toBe('2px');
    const second = setup(initial);
    const slots = document.querySelectorAll<HTMLElement>('.bottom-space-strip [data-space-id="b"]');
    expect([...slots].map((item) => item.style.left)).toEqual(['2px', '14px']);
    second.unmount();
  });

  it('applies the new position on reveal and still anchors downloads to the footer', () => {
    const spaces = { ...SPACES, items: [...SPACES.items, { ...SPACES.items[0], id: 'b' }] };
    const s = setup({ ...first, spaces });
    s.emit({ sidebar_space_strip_position: 'bottom' });
    s.zone('left_edge');
    s.pass(150);
    expect(s.shown()).toBe(true);
    expect(s.aside().querySelector('.row.spaces')).toBeNull();
    expect(s.aside().querySelector('.bottom-space-strip')).not.toBeNull();
    act(() => {
      s.bridge.emit({ type: 'open_downloads' });
    });
    expect(s.bridge.sent.filter((m) => m.type === 'downloads')).toMatchObject([{ footer: true }]);
  });

  // Mac: FloatingSidebarViewController.swift:980-1066. When both panels
  // are closed Linux temporarily reveals the same form at the window edge.
  it('uses a full temporary sheet from one Space and restores the hidden panel', () => {
    const s = setup({ ...first, spaces: SPACES, sidebar_space_strip_position: 'bottom' });
    s.openForm();
    expect(s.shown()).toBe(true);
    expect(s.aside().querySelector('.row.spaces')).toBeNull();
    expect(s.aside().querySelector('.bottom-space-strip')).toBeNull();
    expect(s.aside().querySelector<HTMLElement>('.create-space-overlay')?.style.top).toBe('0px');
    const name = screen.getByRole('textbox', { name: 'Space name' });
    expect(document.activeElement).toBe(name);
    fireEvent.change(name, { target: { value: 'Project' } });
    s.zone('left_edge');
    fireEvent.pointerLeave(s.aside());
    s.pass(5000);
    expect(s.shown()).toBe(true);
    fireEvent.keyDown(name, { key: 'Escape' });
    expect(s.shown()).toBe(false);
    s.zone('elsewhere');
    s.openForm();
    fireEvent.click(screen.getByRole('button', { name: 'Cancel' }));
    expect(s.shown()).toBe(false);
    s.openForm();
    fireEvent.click(screen.getByRole('button', { name: 'Create Space' }));
    act(() => {
      s.bridge.emit({ type: 'space_create_result', ok: false });
    });
    expect(s.shown()).toBe(true);
    fireEvent.click(screen.getByRole('button', { name: 'Create Space' }));
    act(() => {
      s.bridge.emit({ type: 'space_create_result', ok: true });
    });
    expect(s.shown()).toBe(false);
    expect(s.covers()).toEqual([275, 0, 275, 0, 275, 0]);
    expect(s.bridge.sent.some((m) => m.type === 'toggle_sidebar')).toBe(false);
  });

  it('keeps an existing floating sidebar and applies a pending placement after cancel', () => {
    const spaces = { ...SPACES, items: [...SPACES.items, { ...SPACES.items[0], id: 'b' }] };
    const s = revealed({ ...first, spaces, sidebar_space_strip_position: 'bottom' });
    s.openForm();
    s.emit({ sidebar_space_strip_position: 'top' });
    expect(s.aside().querySelector('.row.spaces')).toBeNull();
    expect(s.aside().querySelector('.bottom-space-strip')?.hasAttribute('inert')).toBe(true);
    fireEvent.click(screen.getByRole('button', { name: 'Cancel' }));
    s.pass(1000);
    expect(s.shown()).toBe(true);
    expect(s.aside().querySelector('.row.spaces')).not.toBeNull();
    expect(s.covers()).toEqual([275]);
  });

  it('reveals the New Space form without a visit to the edge and hides it on Escape', () => {
    const s = setup({ ...first, spaces: SPACES });
    s.openForm();
    expect(s.shown()).toBe(true);
    expect(s.aside().hasAttribute('inert')).toBe(false);
    const name = screen.getByRole('textbox', { name: 'Space name' });
    expect(document.activeElement).toBe(name);
    s.pass(5000);
    expect(s.shown()).toBe(true);
    fireEvent.keyDown(name, { key: 'Escape' });
    expect(s.shown()).toBe(false);
    expect(s.covers()).toEqual([275, 0]);
    expect(s.bridge.sent.some((m) => m.type === 'toggle_sidebar')).toBe(false);
  });

  it('keeps the temporary cover through a refusal and releases it when creation succeeds', () => {
    const s = setup({ ...first, spaces: SPACES });
    s.openForm();
    fireEvent.click(screen.getByRole('button', { name: 'Create Space' }));
    act(() => {
      s.bridge.emit({ type: 'space_create_result', ok: false });
    });
    expect(s.shown()).toBe(true);
    fireEvent.click(screen.getByRole('button', { name: 'Create Space' }));
    act(() => {
      s.bridge.emit({ type: 'space_create_result', ok: true });
    });
    expect(s.shown()).toBe(false);
    expect(s.covers()).toEqual([275, 0]);
    expect(s.bridge.sent.some((m) => m.type === 'toggle_sidebar')).toBe(false);
  });

  it('shows, usable, and takes its panel and shadow of the web content, at once (no slide)', () => {
    const s = setup(first);
    expect(s.covers()).toEqual([]);
    s.zone('left_edge');
    s.pass(150);
    expect(s.shown()).toBe(true);
    expect(s.shell().hasAttribute('data-sidebar-hidden')).toBe(false);
    expect(s.shell().hasAttribute('data-sidebar-toggling')).toBe(false);
    expect(s.aside().hasAttribute('inert')).toBe(false);
    expect(document.querySelector('.resize-edge')).not.toBeNull();
    expect(s.bridge.sent).toContainEqual({ type: 'content_cover', left: 275, duration_ms: 0 });
  });

  it('goes after the pointer left it, and the web content is whole again', () => {
    const s = revealed(first);
    fireEvent.pointerLeave(s.aside());
    s.pass(120);
    expect(s.shown()).toBe(false);
    expect(s.aside().hasAttribute('inert')).toBe(true);
    expect(s.covers()).toEqual([275, 0]);
  });
});

/** The edge handle pressed and moved to |clientX|; the width the client is told. */
function dragEdge(s: ReturnType<typeof setup>, clientX: number) {
  fireEvent.pointerDown(document.querySelector('.resize-edge')!, { button: 0 });
  act(() => {
    document.dispatchEvent(new MouseEvent('pointermove', { clientX }));
    document.dispatchEvent(new MouseEvent('pointerup', { clientX }));
  });
  return s.bridge.sent.filter((m) => m.type === 'set_sidebar_width').map((m) => m.width);
}

describe('a drag of the edge', () => {
  it('leaves the revealed panel edge under the pointer', () => {
    expect(dragEdge(revealed(), 305)).toEqual([300]);
  });

  it('measures the docked sidebar from the window edge', () => {
    const s = setup({ layout_mode: 'performance', sidebar: { width: 260 } });
    expect(dragEdge(s, 300)).toEqual([300]);
  });
});

describe('the cover', () => {
  it('does not turn a temporary form into an edge reveal while the form is open', () => {
    const s = setup({ ...HIDDEN, spaces: SPACES });
    s.openForm();
    s.zone('left_edge');
    s.pass(1000);
    fireEvent.pointerEnter(s.aside());
    s.zone('elsewhere');
    fireEvent.click(screen.getByRole('button', { name: 'Cancel' }));
    expect(s.shown()).toBe(false);
    expect(s.covers()).toEqual([275, 0]);
    s.zone('left_edge');
    s.pass(150);
    expect(s.shown()).toBe(true);
  });

  it('drops the temporary cover when a different Space replaces the form', () => {
    const s = setup({ ...HIDDEN, spaces: SPACES });
    s.openForm();
    s.emit({ spaces: { ...SPACES, current: 'b', items: [{ ...SPACES.items[0], id: 'b' }] } });
    expect(s.shown()).toBe(false);
    expect(s.covers()).toEqual([275, 0]);
  });

  it('uses a docked sidebar in place', () => {
    const s = setup({ spaces: SPACES, sidebar: { width: 260 } });
    s.openForm();
    expect(screen.getByRole('textbox', { name: 'Space name' })).toBe(document.activeElement);
    fireEvent.click(screen.getByRole('button', { name: 'Cancel' }));
    expect(s.covers()).toEqual([]);
  });

  it('does not cover fullscreen content', () => {
    const s = setup({ ...HIDDEN, spaces: SPACES, content_fullscreen: { active: true } });
    s.openForm();
    expect(s.shown()).toBe(false);
    expect(s.covers()).toEqual([]);
  });

  it('ignores a request to create a Space in an incognito window', () => {
    const s = setup({ ...HIDDEN, window: { mode: 'incognito' } });
    s.openForm();
    expect(s.covers()).toEqual([]);
    expect(document.querySelector('.create-space-overlay')).toBeNull();
  });

  it('follows the width while the edge is dragged, each width once', () => {
    const s = revealed();
    drawnWidth = 317;
    act(() => {
      for (const changed of observers) changed();
      for (const changed of observers) changed();
    });
    expect(s.covers()).toEqual([275, 332]);
  });

  it('is nothing for a sidebar that is not hidden', () => {
    const s = setup({ layout_mode: 'performance', sidebar: { width: 260 } });
    s.zone('left_edge');
    s.pass(5000);
    expect(s.covers()).toEqual([]);
  });

  it('ends when the sidebar is docked again, without a flight that never ends', () => {
    const s = revealed();
    s.emit({ sidebar: { width: 260 } });
    expect(s.shown()).toBe(false);
    expect(s.covers()).toEqual([275, 0]);
    expect(s.shell().hasAttribute('data-sidebar-toggling')).toBe(false);
  });

  it('ends when a page goes fullscreen, and none comes under it', () => {
    const s = revealed();
    s.emit({ content_fullscreen: { active: true } });
    expect(s.covers()).toEqual([275, 0]);
    s.zone('left_edge');
    s.pass(5000);
    expect(s.shown()).toBe(false);
  });

  it('ends with a layout switch, which calls a pending one off too', () => {
    const s = revealed();
    s.emit({ layout_mode: 'balanced' });
    expect(s.shown()).toBe(false);
    expect(s.covers()).toEqual([275, 0]);
    s.pass(1000);
    s.zone('left_edge');
    s.pass(100);
    s.emit({ layout_mode: 'performance' });
    s.pass(100);
    expect(s.shown()).toBe(false);
  });

  it('is called off by the sidebar docked while it is pending', () => {
    const s = setup();
    s.zone('left_edge');
    s.pass(100);
    s.emit({ sidebar: { width: 260 } });
    s.pass(5000);
    expect(s.shown()).toBe(false);
    expect(s.covers()).toEqual([]);
  });

  it('has no wait to go left over after the sidebar was docked and hidden again', () => {
    const s = revealed();
    s.pass(1000);
    s.zone('elsewhere');
    s.pass(60);
    s.emit({ sidebar: { width: 260 } });
    s.emit(HIDDEN);
    s.zone('left_edge');
    s.pass(350);
    expect(s.shown()).toBe(true);
    s.pass(2000);
    expect(s.shown()).toBe(true);
  });

  it('ends when the window is hidden', () => {
    const s = revealed();
    vi.spyOn(document, 'visibilityState', 'get').mockReturnValue('hidden');
    act(() => {
      document.dispatchEvent(new Event('visibilitychange'));
    });
    expect(s.covers()).toEqual([275, 0]);
  });

  it('ends with the page', () => {
    const s = revealed();
    s.unmount();
    expect(s.covers()).toEqual([275, 0]);
  });
});

describe('the revealed sidebar stays', () => {
  // With no web content over this page (a window that never had a tab) the pointer at the
  // edge is in the sidebar as soon as it is laid out, and enters it once.
  it('while the pointer it appeared under is in it', () => {
    const s = setup();
    onSidebarLaidOut = () => {
      s.aside().dispatchEvent(new Event('pointerenter'));
    };
    s.zone('left_edge');
    s.pass(150);
    s.zone('elsewhere');
    s.pass(5000);
    expect(s.shown()).toBe(true);
    fireEvent.pointerLeave(s.aside());
    s.pass(120);
    expect(s.shown()).toBe(false);
  });

  it('while a menu or a panel of the overlay is open', () => {
    const s = revealed();
    s.overlay(true);
    fireEvent.pointerLeave(s.aside());
    s.pass(5000);
    expect(s.shown()).toBe(true);
    s.overlay(false);
    s.pass(120);
    expect(s.shown()).toBe(false);
  });

  it('while its edge is dragged past the pointer', () => {
    const s = revealed();
    fireEvent.pointerDown(document.querySelector('.resize-edge')!, { button: 0 });
    fireEvent.pointerLeave(s.aside());
    s.pass(5000);
    expect(s.shown()).toBe(true);
    fireEvent.pointerUp(document);
    s.pass(120);
    expect(s.shown()).toBe(false);
  });

  it('while the New Space form is open', () => {
    const s = revealed({ ...HIDDEN, spaces: SPACES });
    s.openForm();
    expect(document.querySelector('.create-space-overlay')).not.toBeNull();
    fireEvent.pointerLeave(s.aside());
    s.pass(5000);
    expect(s.shown()).toBe(true);
    fireEvent.click(screen.getByRole('button', { name: 'Cancel' }));
    s.pass(120);
    expect(s.shown()).toBe(false);
    expect(s.covers()).toEqual([275, 0]);
  });

  it('still follows the pointer after closing a form in an already revealed sidebar', () => {
    const s = revealed({ ...HIDDEN, spaces: SPACES });
    s.openForm();
    fireEvent.click(screen.getByRole('button', { name: 'Cancel' }));
    s.pass(1000);
    expect(s.shown()).toBe(true);
    expect(s.covers()).toEqual([275]);
  });
});

it('gives the keyboard back to the web page when it goes with the focus inside', () => {
  const s = revealed();
  act(() => {
    screen.getAllByRole('button', { name: 'Toggle Sidebar' })[0]!.focus();
  });
  fireEvent.pointerLeave(s.aside());
  s.pass(120);
  expect(s.bridge.sent).toContainEqual({ type: 'focus_content' });
});
