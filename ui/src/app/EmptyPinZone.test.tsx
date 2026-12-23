// Copyright 2026 Phinomenon Inc.
// Licensed under the Apache License, Version 2.0; see the LICENSE file.

/*
 * The drop zone that opens for a tab's or a bookmark row's drag while nothing is
 * pinned, in a sidebar of a header, the pinned grid and the tab list. jsdom has
 * no DataTransfer and no layout: the events carry a plain object and every box
 * is stubbed.
 */

import { createEvent, fireEvent, render, screen } from '@testing-library/react';
import { afterEach, describe, expect, it, vi } from 'vitest';
import type { PinnedCell } from '../bridge';
import { PinnedGrid } from './PinnedGrid';
import { endSidebarDrag } from './sidebar-drag';
import { TabList } from './TabList';
import { makeClient, makeTab } from './test-helpers';

const HINT = 'Drag tabs here or pin them from the tab list';

class Transfer {
  types: string[] = [];
  effectAllowed = 'uninitialized';
  dropEffect = 'none';
  setData(type: string) {
    if (!this.types.includes(type)) this.types.push(type);
  }
}

const pin = (guid: string): PinnedCell => ({
  guid,
  title: guid,
  url: `https://${guid}.example/`,
  icon: '',
  tab: 0,
  active: false,
  unloaded: false,
  favicon: 0,
  stored: 0,
});

function box(element: Element, left: number, top: number, width: number, height: number) {
  vi.spyOn(element, 'getBoundingClientRect').mockReturnValue(new DOMRect(left, top, width, height));
}

type Point = readonly [number, number];

/*
 * The sidebar is 240 wide from 0, 0; its tab area starts at 120, below a
 * header that ends at 112. The zone takes 100 from 120 on.
 */
const TABS_TOP = 120;
const HEADER: Point = [100, 60];
const GAP: Point = [100, 116];
const ZONE: Point = [100, 170];

function setup(items: readonly PinnedCell[] | null = []) {
  const utils = makeClient();
  const { container, unmount } = render(
    <aside className="sidebar">
      <section className="header" />
      <PinnedGrid client={utils.client} />
      <section className="tabs">
        <TabList client={utils.client} />
      </section>
    </aside>,
  );
  utils.emit({ tabs: { items: [makeTab(1), makeTab(2), makeTab(3)] } });
  if (items) utils.emit({ pinned: { items } });
  utils.bridge.sent.length = 0;
  const part = (selector: string) => container.querySelector<HTMLElement>(selector)!;
  const sidebar = part('.sidebar');
  const header = part('.header');
  const region = part('.pinned');
  const list = part('.tab-list');
  box(sidebar, 0, 0, 240, 800);
  box(region, 8, TABS_TOP, 224, 100);
  /** The tab area and its rows (36 each) from `top` down. */
  const layTabs = (top: number) => {
    box(part('.tabs'), 8, top, 224, 500);
    box(list, 8, top, 224, 500);
    [...list.querySelectorAll('.tab-rows .tab-row'), part('.new-tab-row')].forEach((row, index) => {
      box(row, 8, top + index * 36, 224, 36);
    });
  };
  layTabs(TABS_TOP);
  const row = (id: number) => part(`[data-tab-id="${String(id)}"]`);
  const start = (id = 1) => {
    const data = new Transfer();
    fireEvent.dragStart(row(id), { dataTransfer: data });
    return data;
  };
  const end = (id: number, data: Transfer) => fireEvent.dragEnd(row(id), { dataTransfer: data });
  const send = (
    type: 'dragEnter' | 'dragOver' | 'dragLeave' | 'drop',
    target: Element,
    at: Point,
    data: Transfer,
  ) => {
    const event = createEvent[type](target, { dataTransfer: data });
    Object.defineProperty(event, 'clientX', { value: at[0] });
    Object.defineProperty(event, 'clientY', { value: at[1] });
    return fireEvent(target, event);
  };
  const zone = () => container.querySelector<HTMLElement>('.pin-zone');
  const closed = () =>
    zone() === null && region.hasAttribute('data-empty') && region.style.height === '0px';
  /** A drag of tab 1 that has opened the zone; the list is 100 further down. */
  const open = (id = 1) => {
    const data = start(id);
    send('dragOver', header, HEADER, data);
    expect(zone()).not.toBeNull();
    layTabs(TABS_TOP + 100);
    return data;
  };
  return { ...utils, unmount, sidebar, header, region, list, start, end, send, zone, closed, open };
}

afterEach(() => {
  endSidebarDrag();
  vi.restoreAllMocks();
  vi.unstubAllGlobals();
  vi.useRealTimers();
});

describe('opening the empty pinned zone', () => {
  it('is not there at rest or when a drag starts', () => {
    const { closed, start } = setup();
    expect(closed()).toBe(true);
    start();
    expect(closed()).toBe(true);
  });

  it('opens 100 high, adding no second gap, for a tab dragged over the header', () => {
    const { start, send, header, region, zone } = setup();
    // The header itself takes no drop.
    expect(send('dragOver', header, HEADER, start())).toBe(true);
    expect(region.hasAttribute('data-empty')).toBe(false);
    expect(region.style.height).toBe('100px');
    // The sidebar's 8 px gap that the shown region adds.
    expect(region.style.marginBottom).toBe('-8px');
    expect(zone()?.contains(screen.getByText(HINT))).toBe(true);
    expect(zone()?.querySelector('svg')?.getAttribute('aria-hidden')).toBe('true');
    expect(zone()?.hasAttribute('data-over')).toBe(false);
  });

  it('opens for a dragenter alone and in the gap above the tab area', () => {
    const { start, send, sidebar, zone } = setup();
    send('dragEnter', sidebar, GAP, start());
    expect(zone()).not.toBeNull();
  });

  it.each<[string, Point]>([
    ['at the top of the tab area', [100, TABS_TOP]],
    ['right of the sidebar', [240, 60]],
    ['left of the sidebar', [-1, 60]],
  ])('stays closed with the pointer %s', (_, at) => {
    const { start, send, sidebar, closed } = setup();
    send('dragOver', sidebar, at, start());
    expect(closed()).toBe(true);
  });

  it('stays closed without a tab drag', () => {
    const { send, start, header, closed } = setup();
    const other = Object.assign(new Transfer(), { types: ['Files', 'application/x-phi-tab'] });
    send('dragOver', header, HEADER, other);
    expect(closed()).toBe(true);
    // Not for another drag's data while a tab is dragged either.
    start();
    send('dragOver', header, HEADER, Object.assign(new Transfer(), { types: ['Files'] }));
    expect(closed()).toBe(true);
  });

  it('stays closed while a tab is pinned', () => {
    const { start, send, header, region, zone } = setup([pin('A')]);
    send('dragOver', header, HEADER, start());
    expect(zone()).toBeNull();
    expect(region.querySelectorAll('.pin-cell')).toHaveLength(1);
  });

  it('stays closed until the client has told what is pinned', () => {
    const { start, send, header, closed, zone, emit } = setup(null);
    const data = start();
    send('dragOver', header, HEADER, data);
    expect(closed()).toBe(true);
    emit({ pinned: { items: [] } });
    expect(closed()).toBe(true);
    send('dragOver', header, HEADER, data);
    expect(zone()).not.toBeNull();
  });
});

describe('an open empty pinned zone', () => {
  it('stays while the pointer is in the list, which takes a drop where it is now', () => {
    const { open, send, end, list, zone, closed, bridge } = setup();
    const data = open(1);
    // The lower half of the second row, 100 further down.
    const at: Point = [100, TABS_TOP + 100 + 36 + 28];
    expect(send('dragOver', list, at, data)).toBe(false);
    expect(zone()).not.toBeNull();
    // The line is centred on the edge below the second row.
    expect(list.querySelector<HTMLElement>('.tab-drop-line')?.style.top).toBe('71px');
    send('drop', list, at, data);
    end(1, data);
    expect(bridge.sent).toEqual([{ type: 'tab_move', id: 1, before: 3 }]);
    expect(closed()).toBe(true);
  });

  it.each(['dragEnter', 'dragOver'] as const)('takes a tab and is highlighted on %s', (type) => {
    const { open, send, zone, region } = setup();
    const data = open();
    expect(send(type, zone()!, ZONE, data)).toBe(false);
    expect(data.dropEffect).toBe('move');
    expect(zone()!.dataset['over']).toBe('true');
    // Not a slot of the grid as well.
    expect(region.querySelector('.pin-slot')).toBeNull();
    expect(region.style.height).toBe('100px');
  });

  it('is highlighted until the pointer is outside it, not between its parts', () => {
    const { open, send, zone } = setup();
    const data = open();
    send('dragOver', zone()!, ZONE, data);
    send('dragLeave', zone()!.querySelector('svg')!, ZONE, data);
    expect(zone()!.dataset['over']).toBe('true');
    send('dragLeave', zone()!, [100, 230], data);
    expect(zone()!.dataset['over']).toBeUndefined();
    send('dragEnter', zone()!, ZONE, data);
    expect(zone()!.dataset['over']).toBe('true');
  });

  it('pins the dropped tab with one message and stays until the next pinned slice', () => {
    const { open, send, end, zone, region, emit, bridge } = setup();
    const data = open(2);
    send('dragOver', zone()!, ZONE, data);
    expect(send('drop', zone()!, ZONE, data)).toBe(false);
    end(2, data);
    expect(bridge.sent).toEqual([{ type: 'tab_pin', id: 2, before_guid: '' }]);
    expect(zone()).not.toBeNull();
    expect(zone()!.dataset['over']).toBeUndefined();
    emit({ tabs: { items: [makeTab(1), makeTab(3)] } });
    expect(zone()).not.toBeNull();
    emit({ pinned: { items: [pin('A')] } });
    expect(zone()).toBeNull();
    expect(region.querySelectorAll('.pin-cell')).toHaveLength(1);
    expect(region.querySelector('.pin-slot')).toBeNull();
  });

  it('goes with the next slice when the client pinned nothing', () => {
    const { open, send, end, zone, closed, emit } = setup();
    const data = open();
    send('dragOver', zone()!, ZONE, data);
    send('drop', zone()!, ZONE, data);
    end(1, data);
    expect(zone()).not.toBeNull();
    emit({ pinned: { items: [] } });
    expect(closed()).toBe(true);
  });

  it('takes nothing but a tab', () => {
    const { open, send, zone, bridge } = setup();
    open();
    const other = Object.assign(new Transfer(), { types: ['Files', 'text/plain'] });
    expect(send('dragOver', zone()!, ZONE, other)).toBe(true);
    expect(zone()!.dataset['over']).toBeUndefined();
    expect(send('drop', zone()!, ZONE, other)).toBe(true);
    expect(bridge.sent).toEqual([]);
  });

  it.each(['none', 'move'])('goes on an end without its own drop (%s)', (effect) => {
    const { open, send, end, zone, closed, bridge } = setup();
    const data = open();
    send('dragOver', zone()!, ZONE, data);
    data.dropEffect = effect;
    end(1, data);
    expect(closed()).toBe(true);
    expect(bridge.sent).toEqual([]);
  });

  it('goes when a tab is pinned meanwhile, for the rest of its own opening', () => {
    const { open, zone, closed, emit } = setup();
    open();
    emit({ pinned: { items: [pin('A')] } });
    expect(zone()).toBeNull();
    emit({ pinned: { items: [] } });
    expect(closed()).toBe(true);
  });

  it('is not highlighted by a drag that was over a cell since unpinned', () => {
    const { start, send, header, region, zone, emit } = setup([pin('A')]);
    const data = start();
    send('dragOver', region, ZONE, data);
    emit({ pinned: { items: [] } });
    send('dragOver', header, HEADER, data);
    expect(zone()).not.toBeNull();
    expect(zone()!.dataset['over']).toBeUndefined();
  });

  it('stays for a slice that comes meanwhile and pins nothing', () => {
    const { open, zone, emit } = setup();
    open();
    emit({ pinned: { items: [] } });
    expect(zone()).not.toBeNull();
  });

  it('is gone when the dragged tab closes or the grid does', () => {
    const { open, closed, emit, unmount, start, send, header } = setup();
    open();
    emit({ tabs: { items: [makeTab(2), makeTab(3)] } });
    expect(closed()).toBe(true);
    const data = start(2);
    send('dragOver', header, HEADER, data);
    unmount();
    expect(() => {
      send('dragOver', header, HEADER, data);
      endSidebarDrag();
    }).not.toThrow();
  });

  it('runs no timer and asks for no animation frame', () => {
    vi.useFakeTimers({ toFake: ['setTimeout', 'setInterval'] });
    const frame = vi.fn();
    vi.stubGlobal('requestAnimationFrame', frame);
    const { open, send, end, zone } = setup();
    const data = open();
    send('dragOver', zone()!, ZONE, data);
    send('drop', zone()!, ZONE, data);
    end(1, data);
    expect(vi.getTimerCount()).toBe(0);
    expect(frame).not.toHaveBeenCalled();
  });
});

describe('a bookmark row dragged with nothing pinned', () => {
  const PANES = [{ url: 'https://two/', title: '', stored: 0 }];
  /** The zone opened by the drag of the only row of the section. */
  function opened(kind: string) {
    const utils = setup();
    const { emit, list, header, send, zone, bridge } = utils;
    const mark = {
      ...pin('X'),
      folder: kind === 'folder',
      level: 1,
      expanded: false,
      audible: false,
      muted: false,
      ...(kind === 'split bookmark' ? { panes: PANES } : {}),
    };
    emit({ bookmarks: { shown: true, title: 'Work', expanded: true, items: [mark] } });
    const row = list.querySelector('.bm-row')!;
    const data = new Transfer();
    fireEvent.dragStart(row, { dataTransfer: data });
    expect(zone()).toBeNull();
    send('dragOver', header, HEADER, data);
    bridge.sent.length = 0;
    const finish = () => fireEvent.dragEnd(row, { dataTransfer: data });
    return { ...utils, data, finish };
  }

  it.each(['bookmark', 'folder', 'split bookmark'])('opens and stays for a %s', (kind) => {
    const { region, list, send, zone, closed, data, finish, bridge } = opened(kind);
    expect(zone()).not.toBeNull();
    expect(region.style.height).toBe('100px');
    send('dragOver', list, [100, 400], data);
    expect(zone()).not.toBeNull();
    finish();
    expect(closed()).toBe(true);
    expect(bridge.sent).toEqual([]);
  });

  it('takes a bookmark as the first cell', () => {
    const { region, send, zone, emit, data, finish, bridge } = opened('bookmark');
    expect(send('dragOver', zone()!, ZONE, data)).toBe(false);
    expect(zone()!.dataset['over']).toBe('true');
    expect(send('drop', zone()!, ZONE, data)).toBe(false);
    finish();
    expect(bridge.sent).toEqual([{ type: 'bm_pin', guid: 'X', before_guid: '' }]);
    expect(zone()).not.toBeNull();
    emit({ pinned: { items: [pin('A')] } });
    expect(zone()).toBeNull();
    expect(region.querySelectorAll('.pin-cell')).toHaveLength(1);
  });

  it('goes with the next slice when the client pinned nothing', () => {
    const { send, zone, emit, closed, data, finish } = opened('bookmark');
    send('dragOver', zone()!, ZONE, data);
    send('drop', zone()!, ZONE, data);
    finish();
    emit({ pinned: { items: [] } });
    expect(closed()).toBe(true);
  });

  it.each(['folder', 'split bookmark'])('takes no %s', (kind) => {
    const { send, zone, closed, data, finish, bridge } = opened(kind);
    for (const type of ['dragEnter', 'dragOver', 'drop'] as const) {
      expect(send(type, zone()!, ZONE, data)).toBe(true);
      expect(zone()!.dataset['over']).toBeUndefined();
    }
    finish();
    expect(closed()).toBe(true);
    expect(bridge.sent).toEqual([]);
  });
});
