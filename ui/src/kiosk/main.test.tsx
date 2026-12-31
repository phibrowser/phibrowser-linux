// Copyright 2026 Phinomenon Inc. All rights reserved.
// Licensed under the Apache License, Version 2.0; see the LICENSE file.

import { act, fireEvent, screen } from '@testing-library/react';
import { afterEach, expect, test, vi } from 'vitest';
import { language } from '../shared/i18n';
import html from '../../kiosk.html?raw';

// Choice: keep the system-framed window's title and load only the dedicated entry.
test('the kiosk document mounts its own page under the original title', () => {
  const shell = new DOMParser().parseFromString(html, 'text/html');
  expect(shell.title).toBe('Phi');
  expect(shell.getElementById('root')).not.toBeNull();
  expect(shell.scripts).toHaveLength(1);
  expect(shell.scripts[0]?.type).toBe('module');
  expect(shell.scripts[0]?.getAttribute('src')).toBe('/src/kiosk/main.tsx');
});

const originalLanguage = document.documentElement.lang;
const originalTitle = document.title;

afterEach(() => {
  document.documentElement.lang = originalLanguage;
  document.title = originalTitle;
  document.getElementById('root')?.remove();
  vi.unstubAllGlobals();
});

// Mac: KioskBrowserContentViewController.swift:184-215. Choice: the page owns ready,
// so even an immediate WebUI reply reaches the toolbar exactly once.
test('the kiosk entry listens before ready and does not start the ordinary shell', async () => {
  const shell = new DOMParser().parseFromString(html, 'text/html');
  const root = shell.getElementById('root')!;
  document.body.append(root);
  document.title = shell.title;
  document.documentElement.lang = 'de';
  const nav = {
    url: 'https://first.test/path',
    copy_url: '',
    title: 'First',
    not_secure: '',
    can_go_back: false,
    can_go_forward: false,
    loading: false,
    reader: false,
  };
  let receive: (json: string) => void;
  vi.stubGlobal('phiShell', undefined);
  Object.defineProperty(window, 'phiShell', {
    configurable: true,
    set(port: { onMessage(json: unknown): void }) {
      receive = (json) => {
        port.onMessage(json);
      };
    },
  });
  const send = vi.fn((name: string) => {
    if (name !== 'ready') return;
    expect(screen.queryByRole('button')).toBeNull();
    receive(JSON.stringify({ v: 1, type: 'state', state: { nav } }));
  });
  vi.stubGlobal('chrome', { send });
  const disconnect = vi.fn();
  class LayoutObserver {
    observe = vi.fn();
    disconnect = disconnect;
  }
  vi.stubGlobal('ResizeObserver', LayoutObserver);

  await act(async () => {
    await import('./main');
  });
  expect(send.mock.calls).toEqual([['ready', []]]);
  expect(document.documentElement.lang).toBe(language());
  expect(document.title).toBe('Phi');
  expect(screen.getByRole('toolbar').textContent).toBe('first.test');
  expect(screen.getAllByRole('button')).toEqual([screen.getByRole('button', { name: 'Address' })]);
  expect(screen.queryByRole('complementary')).toBeNull();
  expect(screen.queryByRole('textbox')).toBeNull();
  expect(fireEvent.keyDown(window, { key: 'l', ctrlKey: true })).toBe(true);
  expect(send).toHaveBeenCalledOnce();

  // Choice: a cached document can resume, but a discarded one must release its observers.
  fireEvent(window, new PageTransitionEvent('pagehide', { persisted: true }));
  expect(screen.getByRole('toolbar').textContent).toBe('first.test');
  disconnect.mockClear();
  fireEvent(window, new PageTransitionEvent('pagehide'));
  expect(root.childElementCount).toBe(0);
  expect(disconnect).toHaveBeenCalledOnce();
  act(() => {
    receive(JSON.stringify({ v: 1, type: 'state', state: { nav } }));
  });
  fireEvent.resize(window);
  expect(root.childElementCount).toBe(0);
  expect(send).toHaveBeenCalledOnce();
});
