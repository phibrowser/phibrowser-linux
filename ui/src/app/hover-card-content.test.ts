// Copyright 2026 Phinomenon Inc.
// Licensed under the Apache License, Version 2.0; see the LICENSE file.

// What the Space hover card says, as Mac's SpaceHoverCard has it
// (SpacesStripView.swift:2709-2712 showsProfile, :700-707 the keycaps of the Space's key;
// Shortcuts+Custom.swift:607-618 keycapTokens).
import { describe, expect, it } from 'vitest';
import { keycapTokens, showsProfile } from './hover-card-content';
import type { SpaceItem } from '../bridge';

const space = (over: Partial<SpaceItem> = {}): SpaceItem => ({
  id: 's',
  name: 'S',
  color: '#112233',
  icon: 'phi:phi-icon-mail',
  theme: '',
  profile: 'Person 1',
  profile_id: 'Default',
  ...over,
});

describe('showsProfile', () => {
  it('hides the profile when the user has one profile and the Space is bound to it', () => {
    expect(showsProfile(space(), [{ id: 'Default', name: 'Person 1' }])).toBe(false);
  });

  it('shows it with two profiles, also for the first', () => {
    const two = [
      { id: 'Default', name: 'Person 1' },
      { id: 'Profile 2', name: 'Work' },
    ];
    expect(showsProfile(space(), two)).toBe(true);
    expect(showsProfile(space({ profile: 'Work', profile_id: 'Profile 2' }), two)).toBe(true);
  });

  it('shows it for a Space bound to another profile than the only one listed', () => {
    expect(
      showsProfile(space({ profile: 'Work', profile_id: 'Profile 2' }), [
        { id: 'Default', name: 'Person 1' },
      ]),
    ).toBe(true);
  });

  it('shows it while the profile list has not come yet', () => {
    expect(showsProfile(space(), [])).toBe(true);
  });

  it('shows nothing for a Space the client has no profile name for (Incognito, unlisted)', () => {
    expect(showsProfile(space({ profile: '' }), [])).toBe(false);
    expect(
      showsProfile(space({ profile: '' }), [
        { id: 'A', name: 'a' },
        { id: 'B', name: 'b' },
      ]),
    ).toBe(false);
  });
});

describe('keycapTokens', () => {
  it('is one token for each modifier, in Ctrl, Alt, Shift order, then the key', () => {
    expect(keycapTokens({ ctrl: true, alt: false, shift: false, name: '1' })).toEqual([
      'Ctrl',
      '1',
    ]);
    expect(keycapTokens({ ctrl: true, alt: true, shift: true, name: 'F9' })).toEqual([
      'Ctrl',
      'Alt',
      'Shift',
      'F9',
    ]);
    expect(keycapTokens({ ctrl: false, alt: true, shift: true, name: 'J' })).toEqual([
      'Alt',
      'Shift',
      'J',
    ]);
    expect(keycapTokens({ ctrl: false, alt: false, shift: false, name: 'F5' })).toEqual(['F5']);
  });

  it('is empty when the card carries no key', () => {
    expect(keycapTokens(undefined)).toEqual([]);
  });
});
