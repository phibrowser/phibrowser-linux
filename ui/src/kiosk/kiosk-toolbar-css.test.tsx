// Copyright 2026 Phinomenon Inc. All rights reserved.
// Licensed under the Apache License, Version 2.0; see the LICENSE file.

// What the stylesheet decides. jsdom lays nothing out: these are the declared
// sizes, not measured ones.
import { render, screen } from '@testing-library/react';
import { afterEach, beforeEach, expect, it, vi } from 'vitest';
import { KioskToolbar } from './KioskToolbar';
import raw from './kiosk-toolbar.css?raw';

let sheet: HTMLStyleElement;
beforeEach(() => {
  sheet = document.createElement('style');
  sheet.textContent = raw;
  document.head.append(sheet);
});
afterEach(() => {
  sheet.remove();
});

function show(onProfileMenu?: () => void) {
  render(
    <KioskToolbar
      nav={{ url: 'https://example.test/', copy_url: 'https://example.test/', can_go_back: false }}
      onCopy={vi.fn()}
      actions={{
        incognito: false,
        fullscreen: false,
        busy: false,
        profile: { id: 'Default', name: 'Personal' },
        primarySpace: { id: 'work', name: 'Work', icon: '', offer: 3 },
        onOpenInSpace: vi.fn(),
        onSpaceMenu: vi.fn(),
        ...(onProfileMenu && { onProfileMenu }),
      }}
    />,
  );
}

// Mac: KioskBrowserToolbar.swift:424-431,536-545.
it.each([
  ['a menu', vi.fn()],
  ['only a name', undefined],
])(
  'cuts a long profile name off with %s, instead of squeezing it into an icon button',
  (_, menu) => {
    show(menu);
    const name = screen.getByText('Personal');
    const text = getComputedStyle(name);
    expect([text.overflow, text.textOverflow, text.whiteSpace]).toEqual([
      'hidden',
      'ellipsis',
      'nowrap',
    ]);
    const profile = name.closest('.kiosk-profile');
    if (!profile) throw new Error('no profile');
    const box = getComputedStyle(profile);
    expect([box.width, box.maxWidth, box.minWidth, box.height, box.flexShrink]).toEqual([
      'auto',
      '138px',
      '0px',
      '24px',
      '1',
    ]);
  },
);

// Mac: KioskBrowserToolbar.swift:89,405-411,815-820,888-889,923-931.
it('joins the target and its list in one control and leaves the icon buttons alone', () => {
  show();
  const primary = screen.getByRole('button', { name: 'Open in Work' });
  const list = screen.getByRole('button', { name: 'Choose Space' });
  const space = primary.parentElement;
  if (!space) throw new Error('no Space control');
  const box = getComputedStyle(space);
  expect(list.parentElement).toBe(space);
  expect([box.display, box.maxWidth, box.height, box.overflow]).toEqual([
    'flex',
    '220px',
    '28px',
    'hidden',
  ]);
  const size = (button: HTMLElement) => {
    const { width, height } = getComputedStyle(button);
    return [width, height];
  };
  expect(size(primary)).toEqual(['auto', '28px']);
  expect(size(list)).toEqual(['24px', '28px']);
  expect(size(screen.getByRole('button', { name: 'Copy URL' }))).toEqual(['24px', '24px']);
});
