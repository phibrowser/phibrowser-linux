// Copyright 2026 Phinomenon Inc.
// Licensed under the Apache License, Version 2.0; see the LICENSE file.

// The Navigation pane's Kiosk section. Expectation source (Mac
// NavigationsSettingsView.swift:42-101): the section "Kiosk" with its
// description, above "Peek"; of its rows Linux has the one for a link clicked
// with two keys held, with Ctrl+Alt for Mac's Command and Option.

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

afterEach(() => {
  cleanup();
});

describe('the Kiosk section of the Navigation pane', () => {
  it('has Mac\u2019s texts with the Linux keys and one switch, on', () => {
    openPane();
    expect(section().textContent).toBe(
      'Kiosk' +
        'Open links in a lightweight window, one page at a time.' +
        'Open Kiosk when clicking links with Ctrl+Alt held' +
        'Hold Ctrl and Alt while clicking a link to open it in a Kiosk window.',
    );
    expect(within(section()).getAllByRole('switch')).toHaveLength(1);
    expect(toggle().getAttribute('aria-checked')).toBe('true');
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

  it('does not depend on Peek', () => {
    openPane({ peekView: false });
    expect(toggle().hasAttribute('disabled')).toBe(false);
  });
});
