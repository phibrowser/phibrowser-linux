// Copyright 2026 Phinomenon Inc.
// Licensed under the Apache License, Version 2.0; see the LICENSE file.

// The Space row is there only when there is something to switch to, or while a
// Space is being made (Mac SidebarHeaderView.swift:516-548,
// SidebarViewController.swift:1429-1434, :1563-1567).

import { act, fireEvent, render, screen } from '@testing-library/react';
import { afterEach, beforeEach, describe, expect, it, vi } from 'vitest';
import { createClientStore, FakeBridge, type ShellState, type SpaceItem } from '../bridge';
import { App } from './App';

class FakeResizeObserver {
  observe(): void {
    // Not needed here.
  }
  disconnect(): void {
    // As above.
  }
}

beforeEach(() => {
  vi.stubGlobal('ResizeObserver', FakeResizeObserver);
});

afterEach(() => {
  vi.unstubAllGlobals();
  vi.restoreAllMocks();
  vi.useRealTimers();
});

const space = (id: string, kind?: SpaceItem['kind']): SpaceItem => ({
  id,
  name: `Space ${id}`,
  color: '#000000',
  icon: 'phi:phi-icon-mail',
  theme: '',
  profile: '',
  profile_id: 'Default',
  ...(kind ? { kind } : {}),
});

const listed = (...items: SpaceItem[]): ShellState => ({
  spaces: { items, current: items[0]?.id ?? '', profiles: [] },
});

function setup(state: ShellState) {
  const bridge = new FakeBridge();
  render(<App client={createClientStore(bridge)} />);
  const emit = (next: ShellState) => {
    act(() => {
      bridge.emit({ type: 'state', state: next });
    });
  };
  const event = (message: Parameters<FakeBridge['emit']>[0]) => {
    act(() => {
      bridge.emit(message);
    });
  };
  emit(state);
  return { bridge, emit, event };
}

const row = () => screen.queryByRole('group', { name: 'Spaces' });
const header = () => document.querySelector<HTMLElement>('.sidebar .header')!;
const sentOf = (bridge: FakeBridge, type: string) => bridge.sent.filter((m) => m.type === type);

const bottom = () => document.querySelector<HTMLElement>('.bottom-space-strip');

// Mac: SidebarViewController.swift:737-791, SidebarSpacesStripFooter.swift:190-224.
// The client publishes the list for this window, including its own agent.
describe.each(['performance', 'balanced'] as const)('Space placement in %s', (layout_mode) => {
  it('switches rows once and removes the entire bottom row with the last alternative', () => {
    const { emit } = setup({ layout_mode, ...listed(space('a'), space('b')) });
    expect(row()).not.toBeNull();
    expect(bottom()).toBeNull();
    emit({ sidebar_space_strip_position: 'bottom' });
    expect(row()).toBeNull();
    expect(header().dataset['spaceRow']).toBe('hidden');
    expect(bottom()?.querySelectorAll('button')).toHaveLength(2);
    expect(screen.getAllByRole('button', { name: 'Space a' })).toHaveLength(1);
    emit(listed(space('a')));
    expect(bottom()).toBeNull();
    expect(row()).toBeNull();
    emit(listed(space('a'), space('b', 'incognito'), space('c', 'agent')));
    expect(bottom()?.querySelectorAll('button')).toHaveLength(3);
    emit({ sidebar_space_strip_position: 'top' });
    expect(bottom()).toBeNull();
    expect(row()).not.toBeNull();
    expect(header().dataset['spaceRow']).toBeUndefined();
  });

  it('keeps the strip between notifications and downloads and works without the toolbar', () => {
    const { emit } = setup({
      layout_mode,
      sidebar_space_strip_position: 'bottom',
      ...listed(space('a'), space('b')),
      agent_notifications: {
        current: 0,
        shown: true,
        cards: [{ id: 'one', title: 'Ready', message: 'Done', button: 'Run' }],
      },
    });
    expect(bottom()?.previousElementSibling?.className).toBe('notification-area');
    expect(bottom()?.nextElementSibling?.querySelector('.sidebar-footer-downloads')).toBeTruthy();
    emit({
      agent_notifications: { current: 0, shown: false, cards: [] },
      footer_buttons: {
        profile: false,
        downloads: false,
        feedback: false,
        signedIn: false,
        avatar: 0,
      },
    });
    expect(document.querySelector('.sidebar-footer')).toBeNull();
    expect(bottom()?.previousElementSibling?.className).toBe('tabs');
  });

  it('never adds a switcher to an independent incognito window', () => {
    setup({
      layout_mode,
      sidebar_space_strip_position: 'bottom',
      window: { mode: 'incognito' },
      ...listed(space('a'), space('b')),
    });
    expect(row()).toBeNull();
    expect(bottom()).toBeNull();
  });
});

// Mac: SidebarSpacesStripFooter.swift:588-670. A stale menu cannot edit
// the last remaining Space in place of the one that was removed.
it('answers from a real bottom slot or the lone Space anchor exactly once', () => {
  vi.spyOn(HTMLElement.prototype, 'getBoundingClientRect').mockImplementation(function (
    this: HTMLElement,
  ) {
    if (this.classList.contains('bottom-space-strip')) return new DOMRect(0, 600, 240, 32);
    if (this.classList.contains('bottom-space-viewport')) return new DOMRect(10, 600, 220, 32);
    return new DOMRect(8, 8, 224, 24);
  });
  const { bridge, event, emit } = setup({
    sidebar_space_strip_position: 'bottom',
    ...listed(space('a'), space('b')),
  });
  event({ type: 'open_icon_picker', space_id: 'b' });
  event({ type: 'open_theme_picker' });
  expect(sentOf(bridge, 'icon_picker')).toMatchObject([
    { space_id: 'b', x: 120, y: 600, width: 32 },
  ]);
  expect(sentOf(bridge, 'theme_picker')).toMatchObject([{ space_id: 'a', x: 88, y: 600 }]);
  emit(listed(space('a')));
  event({ type: 'open_icon_picker', space_id: 'b' });
  expect(sentOf(bridge, 'icon_picker')).toHaveLength(1);
  event({ type: 'open_icon_picker' });
  expect(sentOf(bridge, 'icon_picker')).toMatchObject([
    { space_id: 'b' },
    { space_id: 'a', y: 44 },
  ]);
});

describe('the Space row', () => {
  it('is not in the header with one Space', () => {
    setup(listed(space('a')));
    expect(row()).toBeNull();
    expect([...header().children].map((child) => child.className)).toEqual([
      'row navigation',
      'row address',
    ]);
    expect(header().dataset['spaceRow']).toBe('hidden');
  });

  it('comes with the second Space and goes when one is left', () => {
    const { emit } = setup(listed(space('a')));
    emit(listed(space('a'), space('b')));
    expect(row()).not.toBeNull();
    expect(header().dataset['spaceRow']).toBeUndefined();
    emit(listed(space('a')));
    expect(row()).toBeNull();
  });

  it.each(['agent', 'incognito'] as const)('counts an %s Space', (kind) => {
    setup(listed(space('a'), space('x', kind)));
    expect(row()).not.toBeNull();
  });

  it('is there while a Space is made from one Space, with the placeholder, until Cancel', () => {
    const { event } = setup(listed(space('a')));
    event({ type: 'open_create_form' });
    expect(row()?.querySelector('.space-item.creating')).not.toBeNull();
    fireEvent.click(screen.getByRole('button', { name: 'Cancel' }));
    expect(row()).toBeNull();
  });

  it('stays when the Space was made', () => {
    const { emit, event } = setup(listed(space('a')));
    event({ type: 'open_create_form' });
    fireEvent.click(screen.getByRole('button', { name: 'Create Space' }));
    emit(listed(space('a'), space('b')));
    event({ type: 'space_create_result', ok: true });
    expect(screen.queryByRole('form', { name: 'Create a Space' })).toBeNull();
    expect(row()).not.toBeNull();
  });

  it('leaves the header of a window that takes no part in Spaces as it was', () => {
    setup({ ...listed(space('a')), window: { mode: 'incognito' } });
    expect(row()).toBeNull();
    expect(header().dataset['spaceRow']).toBeUndefined();
  });
});

// Mac: SidebarViewController.swift:1429-1461,1577-1591. The form keeps
// the position it started with until creation ends.
describe.each(['performance', 'balanced'] as const)('creating in %s', (layout_mode) => {
  it('keeps the placeholder and original top anchor until Cancel', () => {
    const { emit } = setup({ layout_mode, ...listed(space('a'), space('b')) });
    const top = row()!;
    vi.spyOn(top, 'offsetTop', 'get').mockReturnValue(40);
    vi.spyOn(top, 'offsetHeight', 'get').mockReturnValue(32);
    fireEvent.click(screen.getByRole('button', { name: 'New Space' }));
    const layer = document.querySelector<HTMLElement>('.create-space-overlay')!;
    expect(layer.style.top).toBe('80px');
    emit({ sidebar_space_strip_position: 'bottom' });
    expect(row()).toBe(top);
    expect(top.querySelector('.space-item.creating')).toBeTruthy();
    expect(layer.style.top).toBe('80px');
    expect(bottom()).toBeNull();
    fireEvent.click(screen.getByRole('button', { name: 'Cancel' }));
    expect(row()).toBeNull();
    expect(bottom()).not.toBeNull();
  });

  it('covers the whole sidebar and keeps Tab inside the form until success', () => {
    const { emit, event, bridge } = setup({ layout_mode, ...listed(space('a'), space('b')) });
    event({ type: 'open_create_form' });
    fireEvent.click(screen.getByRole('button', { name: 'Cancel' }));
    emit({ sidebar_space_strip_position: 'bottom' });
    event({ type: 'open_create_form' });
    const layer = document.querySelector<HTMLElement>('.create-space-overlay')!;
    expect(layer.style.top).toBe('0px');
    expect(header().hasAttribute('inert')).toBe(true);
    expect(bottom()?.hasAttribute('inert')).toBe(true);
    expect(document.querySelector('.sidebar-footer')?.hasAttribute('inert')).toBe(true);
    const name = screen.getByRole('textbox', { name: 'Space name' });
    expect(document.activeElement).toBe(name);
    fireEvent.change(name, { target: { value: 'Work' } });
    emit({ sidebar_space_strip_position: 'top' });
    expect(row()).toBeNull();
    expect(document.activeElement).toBe(name);
    const controls = layer.querySelectorAll<HTMLElement>(
      ':is(button, input, [tabindex]):not([disabled]):not([tabindex="-1"])',
    );
    const last = controls[controls.length - 1]!;
    last.focus();
    fireEvent.keyDown(last, { key: 'Tab' });
    expect(document.activeElement).toBe(controls[0]);
    fireEvent.keyDown(controls[0]!, { key: 'Tab', shiftKey: true });
    expect(document.activeElement).toBe(last);
    fireEvent.click(screen.getByRole('button', { name: 'Create Space' }));
    expect(sentOf(bridge, 'space_create')).toMatchObject([{ name: 'Work' }]);
    event({ type: 'space_create_result', ok: true });
    expect(row()).not.toBeNull();
    expect(bottom()).toBeNull();
    expect(header().hasAttribute('inert')).toBe(false);
  });
});

// The first move after the pointer comes back from another window has no
// movement: it is real when it is not where the page last saw the pointer, also
// when that was before the row came.
describe('the hover card of a row that has just come', () => {
  it('shows for a pointer the page saw elsewhere before', () => {
    vi.useFakeTimers();
    const { bridge, emit } = setup(listed(space('a')));
    fireEvent.pointerMove(screen.getByRole('button', { name: 'Address' }), {
      clientX: 60,
      clientY: 90,
      movementX: 1,
    });
    emit(listed(space('a'), space('b')));
    const item = screen.getByRole('button', { name: 'Space b' });
    fireEvent.pointerEnter(item, { clientX: 50, clientY: 50 });
    fireEvent.pointerMove(item, { clientX: 50, clientY: 50 });
    act(() => {
      vi.advanceTimersByTime(300);
    });
    expect(sentOf(bridge, 'space_card')).toHaveLength(1);
  });
});

describe('the keyboard when the row goes', () => {
  it('goes back to the web page from an item of the row', () => {
    const { bridge, emit } = setup(listed(space('a'), space('b')));
    screen.getByRole('button', { name: 'Space b' }).focus();
    emit(listed(space('a')));
    expect(sentOf(bridge, 'focus_content')).toHaveLength(1);
  });

  // The item pressed last keeps the page's focus while a panel or a dialog
  // has the keyboard: the row then goes without taking it from there.
  it('stays in another view that has it', () => {
    const { bridge, emit } = setup(listed(space('a'), space('b')));
    screen.getByRole('button', { name: 'Space b' }).focus();
    vi.spyOn(document, 'hasFocus').mockReturnValue(false);
    emit(listed(space('a')));
    expect(sentOf(bridge, 'focus_content')).toHaveLength(0);
  });

  it('stays where it is when it was not in the row', () => {
    const { bridge, emit } = setup(listed(space('a'), space('b')));
    screen.getByRole('button', { name: 'Address' }).focus();
    emit(listed(space('a')));
    expect(sentOf(bridge, 'focus_content')).toHaveLength(0);
    expect(document.activeElement).toBe(screen.getByRole('button', { name: 'Address' }));
  });
});

// Edit Theme is in the menus with one Space too, and a menu may have been
// opened just before the second Space went.
describe('the pickers with no row to hang from', () => {
  const answer = (state: ShellState, type: 'open_icon_picker' | 'open_theme_picker') => {
    const { bridge, event } = setup(state);
    const navigation = document.querySelector('.row.navigation')!;
    vi.spyOn(navigation, 'getBoundingClientRect').mockReturnValue(new DOMRect(8, 8, 224, 24));
    event({ type });
    return bridge.sent.filter((m) => m.type === 'icon_picker' || m.type === 'theme_picker');
  };
  const at = (y: number) => ({
    space_id: 'a',
    x: 8,
    y,
    width: 24,
    height: 24,
    view_width: window.innerWidth,
    view_height: window.innerHeight,
  });

  it.each([
    ['open_icon_picker', 'icon_picker'],
    ['open_theme_picker', 'theme_picker'],
  ] as const)('answers %s once, for the place of the only item', (asked, type) => {
    expect(answer(listed(space('a')), asked)).toEqual([{ type, ...at(44) }]);
  });

  it('counts the wider gap of the Balanced layout', () => {
    const state = { ...listed(space('a')), layout_mode: 'balanced' as const };
    expect(answer(state, 'open_theme_picker')).toEqual([{ type: 'theme_picker', ...at(48) }]);
  });
});
