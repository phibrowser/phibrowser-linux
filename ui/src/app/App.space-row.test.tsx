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
