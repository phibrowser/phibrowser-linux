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

function toolbarActions() {
  return {
    incognito: false,
    fullscreen: false,
    busy: false,
    profile: { id: 'Default', name: 'Personal' },
    primarySpace: { id: 'work', name: 'Work', icon: '', offer: 3 },
    onProfileMenu: vi.fn(),
    onSpaceMenu: vi.fn(),
    onOpenInSpace: vi.fn(),
  };
}

// Mac: KioskBrowserToolbar.swift:852-950,978-985,1015-1043.
it('opens the supplied primary Space and anchors a separate native chooser at click time', () => {
  const actions = toolbarActions();
  render(<KioskToolbar nav={page} actions={actions} />);
  const primary = screen.getByRole('button', { name: 'Open in Work' });
  expect(primary.textContent).toBe('W');
  expect(primary.title).toBe('Open in Work');
  fireEvent.click(primary);
  expect(actions.onOpenInSpace.mock.calls).toEqual([[3]]);
  expect(actions.onSpaceMenu).not.toHaveBeenCalled();

  const choose = screen.getByRole('button', { name: 'Choose Space' });
  expect(choose.getAttribute('aria-haspopup')).toBe('menu');
  const box = vi.spyOn(choose, 'getBoundingClientRect');
  box.mockReturnValue(new DOMRect(0, 0, 0, 24));
  fireEvent.click(choose);
  expect(actions.onSpaceMenu).not.toHaveBeenCalled();
  box.mockReturnValue(new DOMRect(510.6, 5, 23.8, 28));
  fireEvent.click(choose);
  expect(actions.onSpaceMenu.mock.calls).toEqual([[{ x: 511, y: 5, width: 23, height: 28 }]]);
  expect(actions.onOpenInSpace).toHaveBeenCalledTimes(1);
  expect(actions.onProfileMenu).not.toHaveBeenCalled();
  expect(screen.queryByRole('menu')).toBeNull();
});

// Mac: KioskBrowserToolbar.swift:666-679,867-877,912-917,940-945 hang
// CommandShortcutTooltipContent (CommandShortcutTooltipContent.swift:9-43) on
// Copy URL, the primary button and the Space list: the title and, when the
// command has a key, the key. Linux writes "Title (key)" in the tooltip; the
// accessible names stay the plain titles.
const keys = { copy_url: 'Ctrl+Shift+C', open_in_space: 'Ctrl+O', choose_space: 'Ctrl+Shift+O' };

it('names the key of each command in the tooltips and leaves the names plain', () => {
  render(<KioskToolbar nav={page} onCopy={vi.fn()} keys={keys} actions={toolbarActions()} />);
  const copy = screen.getByRole('button', { name: 'Copy URL' });
  expect(copy.title).toBe('Copy URL (Ctrl+Shift+C)');
  const primary = screen.getByRole('button', { name: 'Open in Work' });
  expect(primary.title).toBe('Open in Work (Ctrl+O)');
  const choose = screen.getByRole('button', { name: 'Choose Space' });
  expect(choose.title).toBe('Choose Space (Ctrl+Shift+O)');
  // Only the three buttons of those commands carry a key.
  expect(screen.getByRole('button', { name: 'Switch Profile' }).title).toBe('');
});

it('shows the plain title of a command that has no key, with no empty brackets', () => {
  render(
    <KioskToolbar
      nav={page}
      onCopy={vi.fn()}
      keys={{ copy_url: '', open_in_space: '', choose_space: '' }}
      actions={toolbarActions()}
    />,
  );
  expect(screen.getByRole('button', { name: 'Copy URL' }).title).toBe('Copy URL');
  expect(screen.getByRole('button', { name: 'Open in Work' }).title).toBe('Open in Work');
  expect(screen.getByRole('button', { name: 'Choose Space' }).title).toBe('Choose Space');
});

it('shows the plain titles before the client has told the keys', () => {
  render(<KioskToolbar nav={page} onCopy={vi.fn()} actions={toolbarActions()} />);
  expect(screen.getByRole('button', { name: 'Copy URL' }).title).toBe('Copy URL');
  expect(screen.getByRole('button', { name: 'Open in Work' }).title).toBe('Open in Work');
  expect(screen.getByRole('button', { name: 'Choose Space' }).title).toBe('Choose Space');
});

it('follows a key that changes while the toolbar stays', () => {
  const actions = toolbarActions();
  const { rerender } = render(
    <KioskToolbar nav={page} onCopy={vi.fn()} keys={keys} actions={actions} />,
  );
  rerender(
    <KioskToolbar
      nav={page}
      onCopy={vi.fn()}
      keys={{ ...keys, copy_url: '', open_in_space: 'Alt+F1' }}
      actions={actions}
    />,
  );
  expect(screen.getByRole('button', { name: 'Copy URL' }).title).toBe('Copy URL');
  expect(screen.getByRole('button', { name: 'Open in Work' }).title).toBe('Open in Work (Alt+F1)');
  expect(screen.getByRole('button', { name: 'Choose Space' }).title).toBe(
    'Choose Space (Ctrl+Shift+O)',
  );
});

// Mac: KioskBrowserToolbar.swift:517-564,598-625.
it('shows the current profile and hands its own anchor and press to the host', () => {
  const actions = toolbarActions();
  const beforePress = vi.fn();
  render(
    <KioskToolbar nav={page} actions={actions} beforePress={beforePress} onAddress={vi.fn()} />,
  );
  const profile = screen.getByRole('button', { name: 'Switch Profile', description: 'Personal' });
  expect(profile.textContent).toBe('Personal');
  expect(profile.getAttribute('aria-haspopup')).toBe('menu');
  vi.spyOn(profile, 'getBoundingClientRect').mockReturnValue(new DOMRect(16, 7, 132, 24));
  fireEvent.mouseDown(profile);
  fireEvent.click(profile);
  expect(beforePress).toHaveBeenCalledTimes(1);
  fireEvent.mouseDown(screen.getByRole('button', { name: 'Choose Space' }));
  expect(beforePress).toHaveBeenCalledTimes(2);
  expect(actions.onProfileMenu.mock.calls).toEqual([[{ x: 16, y: 7, width: 132, height: 24 }]]);
  expect(actions.onOpenInSpace).not.toHaveBeenCalled();
  expect(actions.onSpaceMenu).not.toHaveBeenCalled();
});

// Mac: KioskBrowserToolbar.swift:767-774,909,938 disables the Space buttons for
// an Incognito source. Choice: leave them out, and the profile too, which Mac
// keeps (:114-117,562): the Linux host refuses to change it for that source.
it('offers neither a Space nor another profile from an Incognito window', () => {
  const actions = toolbarActions();
  const { rerender } = render(
    <KioskToolbar nav={page} actions={{ ...actions, incognito: true }} />,
  );
  expect(screen.queryAllByRole('button')).toHaveLength(0);
  expect(screen.getByRole('toolbar').textContent).toBe('example.test');

  rerender(<KioskToolbar nav={page} actions={actions} />);
  expect(screen.getAllByRole('button')).toHaveLength(3);
});

// Mac: KioskBrowserWindowController.swift:406,418 ignores a choice made in
// fullscreen. Choice: disable the button, so that its menu offers none.
it('keeps the profile readable but fixed in fullscreen, where a Space can still be chosen', () => {
  const actions = toolbarActions();
  const { rerender } = render(
    <KioskToolbar nav={page} actions={{ ...actions, fullscreen: true }} />,
  );
  const profile = () => screen.getByRole<HTMLButtonElement>('button', { name: 'Switch Profile' });
  expect(profile().textContent).toBe('Personal');
  expect(profile().disabled).toBe(true);
  fireEvent.click(profile());
  expect(actions.onProfileMenu).not.toHaveBeenCalled();
  fireEvent.click(screen.getByRole('button', { name: 'Open in Work' }));
  expect(actions.onOpenInSpace.mock.calls).toEqual([[3]]);

  rerender(<KioskToolbar nav={page} actions={actions} />);
  expect(profile().disabled).toBe(false);
});

// Mac: KioskBrowserWindowController.swift:377-383 takes one profile change at
// a time. Choice: a pending move or profile change holds back both actions.
it('holds back all actions on the page while the host waits for one', () => {
  const actions = toolbarActions();
  const { rerender } = render(<KioskToolbar nav={page} actions={{ ...actions, busy: true }} />);
  const buttons = screen.getAllByRole<HTMLButtonElement>('button');
  expect(buttons.map((button) => [button.getAttribute('aria-label'), button.disabled])).toEqual([
    ['Switch Profile', true],
    ['Open in Work', true],
    ['Choose Space', true],
  ]);
  for (const button of buttons) {
    vi.spyOn(button, 'getBoundingClientRect').mockReturnValue(new DOMRect(10, 5, 24, 24));
    fireEvent.click(button);
  }
  expect(actions.onProfileMenu).not.toHaveBeenCalled();
  expect(actions.onOpenInSpace).not.toHaveBeenCalled();
  expect(actions.onSpaceMenu).not.toHaveBeenCalled();

  // A refused or failed attempt gives the same buttons back.
  rerender(<KioskToolbar nav={page} actions={actions} />);
  for (const button of buttons) {
    expect(button.disabled).toBe(false);
    fireEvent.click(button);
  }
  expect(actions.onProfileMenu).toHaveBeenCalledTimes(1);
  expect(actions.onOpenInSpace).toHaveBeenCalledTimes(1);
  expect(actions.onSpaceMenu).toHaveBeenCalledTimes(1);
});

// Choice: what the button stands for can change while it looks the same, so
// it is told apart by the offer's number. A press begun on the previous one
// must not act on the next.
it('drops a press on an offer replaced by one that looks the same', () => {
  const actions = toolbarActions();
  const { rerender } = render(<KioskToolbar nav={page} actions={actions} />);
  const pressed = screen.getByRole('button', { name: 'Open in Work' });
  fireEvent.mouseDown(pressed);
  const primarySpace = { ...actions.primarySpace, offer: 4 };
  rerender(<KioskToolbar nav={page} actions={{ ...actions, primarySpace }} />);
  fireEvent.click(pressed);
  expect(actions.onOpenInSpace).not.toHaveBeenCalled();

  fireEvent.click(screen.getByRole('button', { name: 'Open in Work' }));
  expect(actions.onOpenInSpace.mock.calls).toEqual([[4]]);
});

// Mac: KioskBrowserToolbar.swift:517-536,764-812 always names the
// current profile and resolves the target from what exists now.
// Choice: a name without a button when the host offers no profile menu.
it('drops each action the host withdraws and its button with it', () => {
  const { onOpenInSpace, onSpaceMenu, onProfileMenu, ...state } = toolbarActions();
  const labels = () =>
    screen.queryAllByRole('button').map((button) => button.getAttribute('aria-label'));
  const { rerender } = render(
    <KioskToolbar nav={page} actions={{ ...state, onOpenInSpace, onSpaceMenu, onProfileMenu }} />,
  );
  expect(labels()).toEqual(['Switch Profile', 'Open in Work', 'Choose Space']);

  rerender(<KioskToolbar nav={page} actions={{ ...state, onSpaceMenu }} />);
  expect(labels()).toEqual(['Choose Space']);
  expect(screen.getByRole('toolbar').textContent).toBe('Personalexample.test');

  rerender(<KioskToolbar nav={page} actions={{ ...state, onOpenInSpace }} />);
  expect(labels()).toEqual(['Open in Work']);

  // The target and the profile are gone; callbacks left behind offer nothing.
  const { incognito, fullscreen, busy } = state;
  const gone = { incognito, fullscreen, busy, onOpenInSpace, onSpaceMenu, onProfileMenu };
  rerender(<KioskToolbar nav={page} actions={gone} />);
  expect(labels()).toEqual([]);
  expect(screen.getByRole('toolbar').textContent).toBe('example.test');
});

// Mac: KioskBrowserToolbar.swift:500-515,529-565 draws the profile card and
// has no tooltip here; :940-946 gives the Space list one.
it('draws the profile card and leaves the profile button without a tooltip', () => {
  render(<KioskToolbar nav={page} actions={toolbarActions()} />);
  const profile = screen.getByRole('button', { name: 'Switch Profile' });
  expect(profile.title).toBe('');
  expect(profile.querySelector('.space-card-glyph')).not.toBeNull();
  expect(screen.getByRole('button', { name: 'Choose Space' }).title).toBe('Choose Space');
});

// Mac: KioskBrowserToolbar.swift:104-108,144-161. A guard: each window's
// toolbar takes its state and callbacks from its own host only.
it('keeps the state and the actions of two windows apart', () => {
  const first = toolbarActions();
  const second = toolbarActions();
  const a = render(<KioskToolbar nav={page} actions={first} />);
  const b = render(<KioskToolbar nav={page} actions={second} />);
  const left = within(a.container);
  const right = within(b.container);
  a.rerender(<KioskToolbar nav={page} actions={{ ...first, busy: true, fullscreen: true }} />);
  for (const button of left.getAllByRole<HTMLButtonElement>('button')) {
    expect(button.disabled).toBe(true);
    fireEvent.click(button);
  }
  for (const button of right.getAllByRole<HTMLButtonElement>('button')) {
    expect(button.disabled).toBe(false);
    vi.spyOn(button, 'getBoundingClientRect').mockReturnValue(new DOMRect(10, 5, 24, 24));
    fireEvent.click(button);
  }
  for (const action of [first.onOpenInSpace, first.onSpaceMenu, first.onProfileMenu]) {
    expect(action).not.toHaveBeenCalled();
  }
  expect(second.onOpenInSpace.mock.calls).toEqual([[3]]);
  expect(second.onSpaceMenu).toHaveBeenCalledTimes(1);
  expect(second.onProfileMenu).toHaveBeenCalledTimes(1);

  a.rerender(<KioskToolbar nav={page} actions={{ ...first, incognito: true }} />);
  expect(left.queryAllByRole('button')).toHaveLength(0);
  expect(right.getAllByRole('button')).toHaveLength(3);
});
