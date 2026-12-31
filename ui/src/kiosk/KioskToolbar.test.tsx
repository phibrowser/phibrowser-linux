// Copyright 2026 Phinomenon Inc. All rights reserved.
// Licensed under the Apache License, Version 2.0; see the LICENSE file.

import { act, fireEvent, render, screen, within } from '@testing-library/react';
import { afterEach, beforeEach, expect, it, vi } from 'vitest';
import { KioskToolbar } from './KioskToolbar';

beforeEach(() => {
  vi.useFakeTimers();
});

afterEach(() => {
  vi.useRealTimers();
});

async function clickCopy(button: HTMLElement) {
  await act(async () => {
    fireEvent.click(button);
    await Promise.resolve();
  });
}

const page = {
  url: 'https://www.example.test:8443/a?q=1#part',
  copy_url: 'https://example.test/article',
  can_go_back: false,
};

// Mac: KioskBrowserToolbar.swift:131-144,230-242,271-302,392.
it('offers only Back for navigation, while this page has history', () => {
  const back = vi.fn();
  const { rerender } = render(<KioskToolbar nav={page} onBack={back} />);
  expect(screen.queryByRole('button', { name: 'Back' })).toBeNull();

  rerender(<KioskToolbar nav={{ ...page, can_go_back: true }} onBack={back} />);
  fireEvent.click(screen.getByRole('button', { name: 'Back' }));
  expect(back).toHaveBeenCalledTimes(1);
  expect(screen.queryByRole('button', { name: /Forward|Refresh|Stop/ })).toBeNull();

  rerender(<KioskToolbar nav={page} onBack={back} />);
  expect(screen.queryByRole('button', { name: 'Back' })).toBeNull();
});

// Mac: KioskBrowserToolbar.swift:369-384,467-474, URLProcessor.swift:65-77,
// KioskBrowserWindowController.swift:1171-1180, OmniBoxViewModel.swift:396-425.
it('shows the host but requests the current page address in the input panel', () => {
  const open = vi.fn();
  const { rerender } = render(<KioskToolbar nav={page} onAddress={open} />);
  // Choice: expose the visible host as the description of the address action.
  const address = (description: string) =>
    screen.getByRole('button', { name: 'Address', description });
  expect(screen.queryByRole('textbox')).toBeNull();
  expect(address('example.test').textContent).toBe('example.test');
  fireEvent.click(address('example.test'));
  expect(open.mock.calls).toEqual([['https://www.example.test:8443/a?q=1#part']]);

  const next = vi.fn();
  rerender(<KioskToolbar nav={{ ...page, url: 'chrome://settings/privacy' }} onAddress={next} />);
  expect(address('settings').textContent).toBe('settings');
  fireEvent.click(address('settings'));
  expect(next.mock.calls).toEqual([['phi://settings/privacy']]);
  expect(open).toHaveBeenCalledTimes(1);
});

// Mac: KioskBrowserToolbar.swift:369-373,467-474, Tab.swift:1379-1381,
// OmniBoxViewModel.swift:402-409. Choice: include Linux's new-tab-page alias.
it.each(['', 'about:blank', 'chrome://newtab/', 'phi://newtab/', 'chrome://new-tab-page/'])(
  'offers an empty input for "%s"',
  (url) => {
    const open = vi.fn();
    render(<KioskToolbar nav={{ ...page, url, copy_url: '' }} onAddress={open} />);
    const address = screen.getByRole('button', { name: 'Address' });
    expect(address.textContent).toBe('Search or Enter URL');
    fireEvent.click(address);
    expect(open.mock.calls).toEqual([['']]);
  },
);

// Mac: BrowserState.swift:2172-2189, KioskBrowserToolbar.swift:711-735,752-756.
it('copies the full copy target and shows confirmation for one second', async () => {
  const copy = vi.fn().mockResolvedValue(true);
  render(<KioskToolbar nav={page} onCopy={copy} />);
  const button = screen.getByRole('button', { name: 'Copy URL' });
  const link = button.innerHTML;
  await clickCopy(button);
  expect(copy.mock.calls).toEqual([['https://example.test/article']]);
  const check = button.innerHTML;
  expect(check).not.toBe(link);
  act(() => {
    vi.advanceTimersByTime(999);
  });
  expect(button.innerHTML).toBe(check);
  act(() => {
    vi.advanceTimersByTime(1);
  });
  expect(button.innerHTML).toBe(link);
});

// Choice: a failed write must not leave a previous success on the button.
it('clears confirmation on a failed retry and tolerates a refused clipboard', async () => {
  const copy = vi
    .fn()
    .mockReturnValueOnce(true)
    .mockReturnValueOnce(false)
    .mockRejectedValueOnce(new Error('Refused'));
  render(<KioskToolbar nav={page} onCopy={copy} />);
  const button = screen.getByRole('button', { name: 'Copy URL' });
  const link = button.innerHTML;
  await clickCopy(button);
  expect(button.innerHTML).not.toBe(link);
  await clickCopy(button);
  expect(button.innerHTML).toBe(link);
  await clickCopy(button);
  expect(button.innerHTML).toBe(link);
  expect(copy).toHaveBeenCalledTimes(3);
});

// Choice: a late success cannot confirm a newer, unsuccessful request.
it('ignores a late response after a second copy', async () => {
  const pending = Promise.withResolvers<boolean>();
  const copy = vi.fn().mockReturnValueOnce(pending.promise).mockReturnValueOnce(false);
  render(<KioskToolbar nav={page} onCopy={copy} />);
  const button = screen.getByRole('button', { name: 'Copy URL' });
  const link = button.innerHTML;
  fireEvent.click(button);
  expect(button.innerHTML).toBe(link);
  fireEvent.click(button);
  await act(async () => {
    pending.resolve(true);
    await pending.promise;
  });
  expect(copy).toHaveBeenCalledTimes(2);
  expect(button.innerHTML).toBe(link);
});

// Choice: navigation and changes of copy target both invalidate feedback.
it('resets confirmation on a new address and discards a late result for an old target', async () => {
  const first = vi.fn().mockReturnValue(true);
  const { rerender } = render(<KioskToolbar nav={page} onCopy={first} />);
  const button = () => screen.getByRole('button', { name: 'Copy URL' });
  const link = button().innerHTML;
  await clickCopy(button());
  expect(button().innerHTML).not.toBe(link);

  const pending = Promise.withResolvers<boolean>();
  const next = vi.fn().mockReturnValue(pending.promise);
  const loading = { ...page, url: 'https://example.test/b' };
  rerender(<KioskToolbar nav={loading} onCopy={next} />);
  expect(button().innerHTML).toBe(link);
  fireEvent.click(button());
  const current = vi.fn().mockReturnValue(false);
  rerender(<KioskToolbar nav={{ ...loading, copy_url: loading.url }} onCopy={current} />);
  await act(async () => {
    pending.resolve(true);
    await pending.promise;
  });
  expect(button().innerHTML).toBe(link);
  fireEvent.click(button());
  expect(first).toHaveBeenCalledTimes(1);
  expect(next.mock.calls).toEqual([['https://example.test/article']]);
  expect(current.mock.calls).toEqual([['https://example.test/b']]);
});

// Mac: KioskBrowserToolbar.swift:634-641, HeaderExtensionsView.swift:294-310.
// Choice: use the current button box in whole client pixels, as in the shell.
it('anchors the extensions list to the button at activation time', () => {
  const open = vi.fn();
  const { rerender } = render(<KioskToolbar nav={page} onExtensions={open} />);
  const button = screen.getByRole('button', { name: 'Extensions' });
  vi.spyOn(button, 'getBoundingClientRect').mockReturnValue(new DOMRect(100.7, 5.1, 23.6, 24));
  fireEvent.click(button);
  expect(open.mock.calls).toEqual([[{ x: 101, y: 5, width: 23, height: 24 }]]);

  const next = vi.fn();
  rerender(<KioskToolbar nav={page} onExtensions={next} />);
  const moved = screen.getByRole('button', { name: 'Extensions' });
  vi.spyOn(moved, 'getBoundingClientRect').mockReturnValue(new DOMRect(270, 6, 24, 24));
  fireEvent.click(moved);
  expect(next.mock.calls).toEqual([[{ x: 270, y: 6, width: 24, height: 24 }]]);
  expect(open).toHaveBeenCalledTimes(1);
});

// Mac: BrowserState.swift:2183-2188. Choice: remove controls without an action.
it('keeps the address readable without actions and offers copy only for a target', () => {
  const { rerender } = render(<KioskToolbar nav={{ ...page, can_go_back: true }} />);
  expect(screen.getByRole('toolbar').textContent).toBe('example.test');
  expect(screen.queryAllByRole('button')).toHaveLength(0);

  const copy = vi.fn().mockReturnValue(false);
  rerender(<KioskToolbar nav={{ ...page, copy_url: '' }} onCopy={copy} />);
  expect(screen.queryByRole('button', { name: 'Copy URL' })).toBeNull();

  rerender(
    <KioskToolbar
      nav={{ ...page, url: 'chrome://newtab/', copy_url: 'phi://newtab/' }}
      onCopy={copy}
    />,
  );
  expect(screen.getByRole('toolbar').textContent).toBe('Search or Enter URL');
  fireEvent.click(screen.getByRole('button', { name: 'Copy URL' }));
  expect(copy.mock.calls).toEqual([['phi://newtab/']]);
});

// Mac: KioskBrowserToolbar.swift:96-108,139-141,382-384,636-646,728-734.
// Choice: exercise two independent hosts with identical page data.
it('keeps actions and copy feedback local even when two windows show the same page', async () => {
  const nav = { ...page, can_go_back: true };
  const actions = () => ({
    onBack: vi.fn(),
    onAddress: vi.fn(),
    onCopy: vi.fn().mockReturnValue(true),
    onExtensions: vi.fn(),
  });
  const first = actions();
  const second = actions();
  const a = render(<KioskToolbar nav={nav} {...first} />);
  const b = render(<KioskToolbar nav={nav} {...second} />);
  const left = within(a.container);
  const right = within(b.container);
  const link = left.getByRole('button', { name: 'Copy URL' }).innerHTML;
  const press = async (bar: typeof left, x: number) => {
    fireEvent.click(bar.getByRole('button', { name: 'Back' }));
    fireEvent.click(bar.getByRole('button', { name: 'Address' }));
    const extensions = bar.getByRole('button', { name: 'Extensions' });
    vi.spyOn(extensions, 'getBoundingClientRect').mockReturnValue(new DOMRect(x, 7, 24, 24));
    fireEvent.click(extensions);
    await clickCopy(bar.getByRole('button', { name: 'Copy URL' }));
  };
  await press(right, 80);
  expect(second.onExtensions.mock.calls).toEqual([[{ x: 80, y: 7, width: 24, height: 24 }]]);
  expect(second.onAddress.mock.calls).toEqual([[page.url]]);
  expect(second.onCopy.mock.calls).toEqual([[page.copy_url]]);
  expect(second.onBack).toHaveBeenCalledTimes(1);
  expect(right.getByRole('button', { name: 'Copy URL' }).innerHTML).not.toBe(link);
  expect(left.getByRole('button', { name: 'Copy URL' }).innerHTML).toBe(link);
  for (const action of Object.values(first)) expect(action).not.toHaveBeenCalled();

  const replacement = actions();
  a.rerender(<KioskToolbar nav={nav} {...replacement} />);
  await press(left, 50);
  expect(replacement.onExtensions.mock.calls).toEqual([[{ x: 50, y: 7, width: 24, height: 24 }]]);
  expect(replacement.onAddress.mock.calls).toEqual([[page.url]]);
  expect(replacement.onCopy.mock.calls).toEqual([[page.copy_url]]);
  expect(replacement.onBack).toHaveBeenCalledTimes(1);
  for (const action of Object.values(first)) expect(action).not.toHaveBeenCalled();
  for (const action of Object.values(second)) expect(action).toHaveBeenCalledTimes(1);
});

// Choice: no popup request until the anchor has a usable box.
it('skips a collapsed extension anchor', () => {
  const open = vi.fn();
  render(<KioskToolbar nav={page} onExtensions={open} />);
  const button = screen.getByRole('button', { name: 'Extensions' });
  vi.spyOn(button, 'getBoundingClientRect').mockReturnValue(new DOMRect(40, 5, 0, 24));
  fireEvent.click(button);
  expect(open).not.toHaveBeenCalled();
});
