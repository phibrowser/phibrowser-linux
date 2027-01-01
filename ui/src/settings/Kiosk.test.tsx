// Copyright 2026 Phinomenon Inc.
// Licensed under the Apache License, Version 2.0; see the LICENSE file.

// The Navigation pane's Kiosk section. Expectation source (Mac
// NavigationsSettingsView.swift:42-101, :219-233): the section "Kiosk" with
// its description, above "Peek"; of its rows Linux has the one for links from
// other applications, first (:45-51), the one for a link clicked with two keys
// held, with Ctrl+Alt for Mac's Command and Option, and below them the time
// after which an unused Kiosk is archived.

import { act, cleanup, fireEvent, render, screen, within } from '@testing-library/react';
import { afterEach, describe, expect, it } from 'vitest';

import { FakeSettingsHost } from './fake-host';
import type { SettingsState } from './host';
import { SettingsApp } from './SettingsApp';

function openPane(state: Partial<SettingsState> = {}) {
  const host = new FakeSettingsHost(state);
  render(<SettingsApp host={host} />);
  fireEvent.click(screen.getByRole('tab', { name: 'Navigation' }));
  return host;
}

const section = () =>
  within(screen.getByRole('tabpanel', { name: 'Navigation' })).getByRole('region', {
    name: 'Kiosk',
  });
const toggle = () =>
  within(section()).getByRole('switch', {
    name: 'Open Kiosk when clicking links with Ctrl+Alt held',
  });

const external = () =>
  within(section()).getByRole('switch', { name: 'Open external links in Kiosk' });

const archiveAfter = () =>
  within(section()).getByRole<HTMLSelectElement>('combobox', {
    name: 'Archive inactive Kiosk windows after',
  });

afterEach(() => {
  cleanup();
});

describe('the Kiosk section of the Navigation pane', () => {
  it('has Mac\u2019s texts with the Linux keys, two switches, and a choice, Off', () => {
    openPane();
    expect(section().textContent).toBe(
      'Kiosk' +
        'Open links in a lightweight window, one page at a time.' +
        'Open external links in Kiosk' +
        'Links opened from other apps use a focused, single-page Kiosk window.' +
        'Open Kiosk when clicking links with Ctrl+Alt held' +
        'Hold Ctrl and Alt while clicking a link to open it in a Kiosk window.' +
        'Archive inactive Kiosk windows after' +
        'Off1 hour6 hours12 hours',
    );
    expect(within(section()).getAllByRole('switch')).toEqual([external(), toggle()]);
    expect(external().getAttribute('aria-checked')).toBe('false');
    expect(toggle().getAttribute('aria-checked')).toBe('true');
    expect(archiveAfter().value).toBe('0');
  });

  it('sends the chosen time in minutes and waits for the client to show it', () => {
    const host = openPane();
    for (const minutes of ['60', '360', '720']) {
      fireEvent.change(archiveAfter(), { target: { value: minutes } });
    }
    expect(host.calls).toEqual([
      'setKioskArchiveAfter:60',
      'setKioskArchiveAfter:360',
      'setKioskArchiveAfter:720',
    ]);
    // Not stored: what was there stays.
    expect(archiveAfter().value).toBe('0');
    act(() => {
      host.set({ kioskArchiveAfter: 360 });
    });
    expect(archiveAfter().value).toBe('360');
    fireEvent.change(archiveAfter(), { target: { value: '0' } });
    expect(host.calls.at(-1)).toBe('setKioskArchiveAfter:0');
  });

  it('sends the switch and waits for the client to move it', () => {
    const host = openPane();
    fireEvent.click(toggle());
    expect(host.calls).toEqual(['setKioskCtrlAltClick:off']);
    expect(toggle().getAttribute('aria-checked')).toBe('true');
    act(() => {
      host.set({ kioskCtrlAltClick: false });
    });
    expect(toggle().getAttribute('aria-checked')).toBe('false');
    fireEvent.click(toggle());
    expect(host.calls).toEqual(['setKioskCtrlAltClick:off', 'setKioskCtrlAltClick:on']);
  });

  it('sends the external links switch and waits for the client to move it', () => {
    const host = openPane();
    fireEvent.click(external());
    expect(host.calls).toEqual(['setKioskExternalLinks:on']);
    expect(external().getAttribute('aria-checked')).toBe('false');
    act(() => {
      host.set({ kioskExternalLinks: true });
    });
    expect(external().getAttribute('aria-checked')).toBe('true');
    expect(toggle().getAttribute('aria-checked')).toBe('true');
    fireEvent.click(external());
    expect(host.calls).toEqual(['setKioskExternalLinks:on', 'setKioskExternalLinks:off']);
  });

  it('does not depend on Peek', () => {
    openPane({ peekView: false });
    expect(toggle().hasAttribute('disabled')).toBe(false);
  });
});
