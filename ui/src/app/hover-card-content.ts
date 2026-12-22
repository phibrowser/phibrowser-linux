// Copyright 2026 Phinomenon Inc.
// Licensed under the Apache License, Version 2.0; see the LICENSE file.

import type { ProfileItem, SpaceCardKey, SpaceItem } from '../bridge';
import { t } from './i18n';

/**
 * Whether the hover card names the Space's profile (Mac SpacesStripView.swift:2709-2712
 * showsProfile): not when the user has exactly one profile and the Space is bound to it, since
 * then it tells nothing. Also not when the client has no name to show (an Incognito Space, an
 * unlisted profile: the page never shows an id). While the profile list is still empty
 * (not enumerated yet) the name is shown, as Mac does.
 */
export function showsProfile(space: SpaceItem, profiles: readonly ProfileItem[]): boolean {
  if (space.profile === '') return false;
  return !(profiles.length === 1 && profiles[0]?.id === space.profile_id);
}

/**
 * The keycaps of the Space's switch key, one token each (Mac keycapTokens,
 * Shortcuts+Custom.swift:607-618: the modifiers in Ctrl, Alt, Shift order, then the key): the
 * key the client's table has for the Space (Mac SpacesStripView.swift:700-707), none when the
 * card carries none.
 */
export function keycapTokens(key: SpaceCardKey | undefined): readonly string[] {
  if (!key) return [];
  const tokens: string[] = [];
  if (key.ctrl) tokens.push(t('linux.app.keycap.control'));
  if (key.alt) tokens.push(t('linux.app.keycap.alt'));
  if (key.shift) tokens.push(t('linux.app.keycap.shift'));
  tokens.push(key.name);
  return tokens;
}
