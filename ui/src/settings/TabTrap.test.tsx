// Copyright 2026 Phinomenon Inc.
// Licensed under the Apache License, Version 2.0; see the LICENSE file.

// Tab and Shift+Tab stay inside the settings window's modal dialogs. Mac
// presents each of them as a window-modal sheet (Common/PhiAlert.swift:
// 1160-1191) or a window of its own (Sidebar/Spaces/CreateSpacePanel.swift:
// 533-560, Application/AppController+Menu.swift:3519-3540), and AppKit keeps
// the keyboard there. jsdom does not move the focus on Tab: a test sees only
// whether the page took the key (preventDefault) and where it put the focus.
import { act, cleanup, fireEvent, render, screen, within } from '@testing-library/react';
import { type ReactNode, useRef } from 'react';
import { afterEach, describe, expect, it } from 'vitest';
import { ProfileNameDialog } from '../shared/ProfileNameDialog';
import { FakeSettingsHost } from './fake-host';
import type { SettingsSpace, SettingsState, SkillTarget } from './host';
import { SettingsApp } from './SettingsApp';
import { useTabTrap } from './wrap-tab';

afterEach(cleanup);

/** Presses Tab where the focus is; false when the page took the key. */
const tab = (shiftKey: boolean) =>
  fireEvent.keyDown(document.activeElement ?? document.body, { key: 'Tab', shiftKey });

/** The controls Tab stops on, in order (a ticked radio only). */
function stops(dialog: HTMLElement): HTMLElement[] {
  return [...dialog.querySelectorAll<HTMLElement>('input, textarea, button, select')].filter(
    (control) =>
      !(control as HTMLButtonElement).disabled &&
      !(control instanceof HTMLInputElement && control.type === 'radio' && !control.checked),
  );
}

/** Both ends of |dialog| wrap, and a control between them is left to the browser. */
function expectTrapped(dialog: HTMLElement) {
  const all = stops(dialog);
  const first = all[0]!;
  const last = all.at(-1)!;
  first.focus();
  expect(tab(true)).toBe(false);
  expect(document.activeElement).toBe(last);
  last.focus();
  expect(tab(false)).toBe(false);
  expect(document.activeElement).toBe(first);
  const middle = all[1];
  if (middle !== undefined && middle !== last) {
    middle.focus();
    expect(tab(false)).toBe(true);
    expect(tab(true)).toBe(true);
    expect(document.activeElement).toBe(middle);
  }
}

function space(id: string, name: string, profileId = 'Default'): SettingsSpace {
  return { id, name, icon: '', theme: 'pure', profileId, deletable: true, profileLocked: false };
}

const PROFILES = [
  { id: 'Default', name: 'Person 1', isDefault: true, spaceCount: 1 },
  { id: 'P 1', name: 'Work', isDefault: false, spaceCount: 1 },
];
const SPACES = [space('default-space', 'Home'), space('s2', 'Play', 'P 1')];

function start(state: Partial<SettingsState> = {}) {
  const host = new FakeSettingsHost({
    spaces: SPACES,
    defaultSpace: 'default-space',
    profiles: PROFILES,
    ...state,
  });
  render(<SettingsApp host={host} />);
  return host;
}

describe('the settings dialogs keep Tab inside', () => {
  it('Delete Space', () => {
    start();
    fireEvent.click(screen.getByRole('tab', { name: 'Spaces' }));
    fireEvent.click(screen.getAllByRole('option').find((o) => o.textContent.includes('Play'))!);
    fireEvent.click(screen.getByRole('button', { name: 'Delete selected Space' }));
    expectTrapped(screen.getByRole('alertdialog'));
  });

  it('New Space, whose Profile menu is a stop like any control', () => {
    start();
    fireEvent.click(screen.getByRole('tab', { name: 'Spaces' }));
    fireEvent.click(screen.getByRole('button', { name: 'New Space' }));
    const dialog = screen.getByRole('dialog', { name: 'Create a Space' });
    expectTrapped(dialog);
    const menu = within(dialog).getByRole('combobox', { name: 'Profile' });
    menu.focus();
    expect(tab(false)).toBe(true);
    expect(tab(true)).toBe(true);
  });

  it('URL rules with a rule: the dialog itself goes to the last, the first control is a menu', () => {
    start({
      urlRules: [
        {
          id: 'r1',
          kind: 'domain_suffix',
          value: 'a.test',
          spaceId: 's2',
          ask: false,
          locked: false,
        },
      ],
    });
    fireEvent.click(screen.getByRole('tab', { name: 'Navigation' }));
    fireEvent.click(screen.getByRole('button', { name: /Manage URL Rules/ }));
    const dialog = screen.getByRole('dialog', { name: 'URL Rules' });
    expect(document.activeElement).toBe(dialog);
    expect(tab(true)).toBe(false);
    expect(document.activeElement).toBe(within(dialog).getByRole('button', { name: 'Save' }));
    expect(tab(false)).toBe(false);
    expect(document.activeElement).toBe(within(dialog).getAllByRole('combobox')[0]);
    expectTrapped(dialog);
  });

  it('URL rules with no rule: Add Rule to Save', () => {
    start();
    fireEvent.click(screen.getByRole('tab', { name: 'Navigation' }));
    fireEvent.click(screen.getByRole('button', { name: /Manage URL Rules/ }));
    const dialog = screen.getByRole('dialog', { name: 'URL Rules' });
    const all = stops(dialog);
    expect(all.map((c) => c.textContent)).toEqual(['Add Rule', 'Cancel', 'Save']);
    expectTrapped(dialog);
  });

  it('Sign out', () => {
    start({ account: 'signedIn' });
    fireEvent.click(screen.getByRole('button', { name: 'Sign out' }));
    expectTrapped(screen.getByRole('alertdialog', { name: 'Sign out of Phi?' }));
  });

  it('a failure notice with its only button', () => {
    const host = start();
    fireEvent.click(screen.getByRole('tab', { name: 'Profiles' }));
    act(() => {
      host.set({ renameFailed: true });
    });
    expectTrapped(screen.getByRole('alertdialog', { name: "Couldn't rename profile" }));
  });

  it('the skill replace question', () => {
    const targets: SkillTarget[] = [
      {
        id: 'codex',
        name: 'Codex',
        folder: '~/.codex/skills',
        installed: false,
        image: 'agent-openai',
      },
    ];
    const host = start({
      account: 'guest',
      developerMode: true,
      agentAccess: true,
      skillTargets: targets,
    });
    fireEvent.click(screen.getByRole('tab', { name: 'Developer' }));
    act(() => {
      host.set({ skillQuestion: '/home/u/.codex/skills/phi-browser' });
    });
    expectTrapped(screen.getByRole('alertdialog', { name: 'Replace the existing skill?' }));
  });

  it('the create-profile dialog', () => {
    render(
      <ProfileNameDialog
        profiles={PROFILES}
        onCreate={() => undefined}
        onCancel={() => undefined}
      />,
    );
    expectTrapped(screen.getByRole('dialog'));
  });
});

describe('only the dialog opened last traps', () => {
  function Two({ top }: { readonly top: boolean }): ReactNode {
    const lower = useRef<HTMLDivElement>(null);
    const upper = useRef<HTMLDivElement>(null);
    return (
      <>
        <Dialog name="lower" box={lower} />
        {top && <Dialog name="upper" box={upper} />}
      </>
    );
  }
  function Dialog({
    name,
    box,
  }: {
    readonly name: string;
    readonly box: React.RefObject<HTMLDivElement | null>;
  }) {
    useTabTrap(box);
    return (
      <div ref={box} role="dialog" aria-label={name}>
        <button type="button">{name} one</button>
        <button type="button">{name} two</button>
      </div>
    );
  }

  it('lets the lower one trap again once the upper one closes', () => {
    const view = render(<Two top={false} />);
    // The lower dialog is mounted before the upper one: it traps alone.
    const lowerTwo = screen.getByRole('button', { name: 'lower two' });
    lowerTwo.focus();
    expect(tab(false)).toBe(false);
    expect(document.activeElement).toBe(screen.getByRole('button', { name: 'lower one' }));
    view.rerender(<Two top />);
    const upperTwo = screen.getByRole('button', { name: 'upper two' });
    upperTwo.focus();
    expect(tab(false)).toBe(false);
    expect(document.activeElement).toBe(screen.getByRole('button', { name: 'upper one' }));
    // The lower dialog does not wrap its own end while the upper one is open:
    // the upper one pulls the key into itself.
    lowerTwo.focus();
    expect(tab(false)).toBe(false);
    expect(document.activeElement).toBe(screen.getByRole('button', { name: 'upper one' }));
    view.rerender(<Two top={false} />);
    lowerTwo.focus();
    expect(tab(false)).toBe(false);
  });
});
