// Copyright 2026 Phinomenon Inc.
// Licensed under the Apache License, Version 2.0; see the LICENSE file.

// The Shortcuts pane's pure part. Expectation sources: Mac
// Preferences/Shortcuts/ShortcutsViewModel.swift :8-29 and :134-152 (the
// filters), :115-132 and :812-894 (the search entries and the query),
// :387-398 and :757-763 (a Space's title), :437-448 (a Space's search words),
// ShortcutsSearchSection.swift :66-75 (the filter mark),
// Shortcuts+Custom.swift :603-618 (the keycaps).
import { describe, expect, it } from 'vitest';
import type { ReservedShortcut, ShortcutGroup, ShortcutKeycap, ShortcutRow } from './host';
import {
  type ListedGroup,
  descriptionOf,
  keyText,
  keycapTokens,
  listedGroups,
  listedReserved,
  ownerName,
  titleOf,
  visibleGroups,
  visibleReserved,
} from './shortcuts-model';

const cap = (key: string, mods: Partial<ShortcutKeycap> = {}): ShortcutKeycap => ({
  vk: 0,
  ctrl: false,
  shift: false,
  alt: false,
  key,
  ...mods,
});

const row = (commandId: number, key: ShortcutKeycap | null, rest: Partial<ShortcutRow> = {}) => ({
  commandId,
  key,
  aliases: [],
  overridden: false,
  conflicts: [],
  systemConflict: false,
  spaceName: '',
  ...rest,
});

const RELOAD = row(33002, cap('R', { ctrl: true }), { aliases: [cap('F5')] });
const NEW_TAB = row(34014, cap('T', { ctrl: true }));
const REOPEN = row(34028, cap('T', { ctrl: true, shift: true }));
const COPY_URL = row(90020, null);

const GROUPS: ShortcutGroup[] = [
  { id: 'file', rows: [NEW_TAB, REOPEN] },
  { id: 'edit', rows: [COPY_URL] },
  { id: 'view', rows: [RELOAD] },
];

const titles = (groups: readonly ListedGroup[]) =>
  groups.flatMap((g) => g.rows.map((r) => r.title));

describe('key text', () => {
  it('writes the modifiers in the order Ctrl, Alt, Shift and then the key', () => {
    // The client's keycap form; the Linux menus write keys so.
    expect(keycapTokens(cap('T', { shift: true, alt: true, ctrl: true }))).toEqual([
      'Ctrl',
      'Alt',
      'Shift',
      'T',
    ]);
    expect(keyText(cap('T', { ctrl: true, shift: true }))).toBe('Ctrl+Shift+T');
    expect(keyText(cap('F5'))).toBe('F5');
    expect(keyText(cap(',', { ctrl: true }))).toBe('Ctrl+,');
  });
});

describe('titles and descriptions', () => {
  it('maps a known id to its Mac title and description', () => {
    expect(titleOf(NEW_TAB)).toBe('New Tab');
    expect(descriptionOf(NEW_TAB)).toBe('Open a new tab.');
    expect(titleOf(row(90023, null))).toBe('New Incognito Space');
  });

  it('has the texts of the Chromium commands a user can give a key', () => {
    // Mac ShortcutsViewModel.swift:531-690, ShortcutDescriptions.swift:17-116.
    const texts = [35003, 37000, 38002, 38001, 38003, 35002, 40013, 40006].map((id) => [
      titleOf(row(id, null)),
      descriptionOf(row(id, null)),
    ]);
    expect(texts).toEqual([
      ['Print\u2026', 'Open print options for the current page.'],
      ['Find', 'Find text on the current page.'],
      ['Zoom Normal', 'Reset the current page to its default zoom level.'],
      ['Zoom Plus', 'Increase the zoom level of the current page.'],
      ['Zoom Minus', 'Decrease the zoom level of the current page.'],
      ['View Page Source', 'View the source of the current page.'],
      ['Clear Browsing Data', 'Choose which browsing data to clear.'],
      ['Task Manager', 'View browser tasks and their resource usage.'],
    ]);
  });

  it('has the texts of the other Chromium commands a user can give a key', () => {
    // Mac ShortcutsViewModel.swift:576-746, ShortcutDescriptions.swift:74-136.
    const ids = [33006, 33007, 33003, 40023, 40005, 40022, 34027, 35023, 35022];
    expect(ids.map((id) => [titleOf(row(id, null)), descriptionOf(row(id, null))])).toEqual([
      ['Stop', 'Stop loading the current page.'],
      ['Force Reload Page', 'Reload the current page without using cached content.'],
      ['Home', 'Open the home page.'],
      ['Dev Tools Inspect', 'Inspect an element on the current page.'],
      ['Dev Tools Console', 'Open the JavaScript console for the current page.'],
      ['Extensions', 'Manage installed browser extensions.'],
      ['Duplicate Tab', 'Create a copy of the current tab.'],
      ['Close Other Tabs', 'Close the other tabs in the current window.'],
      ['Close Tabs to the Right', 'Close tabs to the right of the current tab.'],
    ]);
  });

  it('has the texts of the file, bookmark and tab commands that joined later', () => {
    // Mac ShortcutsViewModel.swift:538-748, ShortcutDescriptions.swift:32-158.
    const ids = [40000, 35004, 35007, 35012, 34056, 34101, 34033, 34032];
    expect(ids.map((id) => [titleOf(row(id, null)), descriptionOf(row(id, null))])).toEqual([
      ['Open File\u2026', 'Choose a file to open in Phi.'],
      ['Save Page', 'Save the current page to a file.'],
      ['Basic Print', 'Print the current page using the system dialog.'],
      ['Mute Site', 'Mute or unmute audio from the current site.'],
      ['Move Tab to New Window', 'Move the current tab to a new window.'],
      ['Create New Tab Group', 'Create a new tab group.'],
      ['Move Tab Left', 'Move the current tab one position to the left.'],
      ['Move Tab Right', 'Move the current tab one position to the right.'],
    ]);
  });

  it("has the Bookmark Manager row and finds it by Mac's search word", () => {
    // Mac ShortcutsViewModel.swift:561-562, ShortcutDescriptions.swift:103-104.
    expect([titleOf(row(40011, null)), descriptionOf(row(40011, null))]).toEqual([
      'Bookmark Manager',
      'Open the bookmark manager.',
    ]);
    const groups = listedGroups([{ id: 'bookmarks', rows: [row(35000, null), row(40011, null)] }]);
    expect(titles(visibleGroups(groups, { kind: 'all' }, 'bookmarks'))).toEqual([
      'Bookmark Manager',
    ]);
  });

  it("finds the later commands by Mac's search words", () => {
    const rows = [row(40000, null), row(35004, null), row(35012, null)];
    const groups = listedGroups([{ id: 'file', rows }]);
    const found = (query: string) => titles(visibleGroups(groups, { kind: 'all' }, query));
    expect(found('open')).toEqual(['Open File\u2026']);
    expect(found('download')).toEqual(['Save Page']);
    expect(found('mutesite')).toEqual(['Mute Site']);
  });

  it("finds the new commands by Mac's search words", () => {
    const rows = [row(33003, null), row(40022, null), row(35023, null), row(35022, null)];
    const groups = listedGroups([{ id: 'view', rows }]);
    const found = (query: string) => titles(visibleGroups(groups, { kind: 'all' }, query));
    expect(found('start')).toEqual(['Home']);
    expect(found('extensions')).toEqual(['Extensions']);
    expect(found('closeothertabs')).toEqual(['Close Other Tabs']);
    expect(found('closetabstotheright')).toEqual(['Close Tabs to the Right']);
  });

  it('names a Space row after its Space, or by its position without a name', () => {
    expect(titleOf(row(90011, null, { spaceName: 'Work' }))).toBe('Go to Space "Work"');
    expect(titleOf(row(90011, null))).toBe('Go to Space 2');
    expect(descriptionOf(row(90013, null))).toBe('Switch to Space 4 in the current window.');
  });

  it('knows nothing of an id it has no text for', () => {
    expect(titleOf(row(1, null))).toBeNull();
    expect(titleOf(row(90019, null))).toBeNull();
    expect(descriptionOf(row(1, null))).toBeNull();
  });
});

describe('listedGroups', () => {
  it('keeps the state order, titles the groups, and skips what it does not know', () => {
    const groups = listedGroups([
      { id: 'file', rows: [NEW_TAB, row(99999, null)] },
      { id: 'mystery', rows: [NEW_TAB] },
      { id: 'edit', rows: [] },
      { id: 'view', rows: [RELOAD] },
    ]);
    expect(groups.map((g) => [g.id, g.title])).toEqual([
      ['file', 'File'],
      ['view', 'View'],
    ]);
    expect(titles(groups)).toEqual(['New Tab', 'Reload Page']);
  });
});

describe('visibleGroups: filter', () => {
  const all = listedGroups(GROUPS);
  const view = (filter: Parameters<typeof visibleGroups>[1], query = '') =>
    titles(visibleGroups(all, filter, query));

  it('shows every row for All', () => {
    expect(view({ kind: 'all' })).toEqual([
      'New Tab',
      'Reopen Closed Tab',
      'Copy URL',
      'Reload Page',
    ]);
  });

  it('shows only the rows the user changed for Customized (:134-152)', () => {
    const changed = listedGroups([
      { id: 'file', rows: [NEW_TAB, { ...REOPEN, overridden: true }] },
      { id: 'view', rows: [RELOAD] },
    ]);
    expect(titles(visibleGroups(changed, { kind: 'customized' }, ''))).toEqual([
      'Reopen Closed Tab',
    ]);
  });

  it('shows the rows of one group, and the search applies on top', () => {
    expect(view({ kind: 'group', id: 'file' })).toEqual(['New Tab', 'Reopen Closed Tab']);
    expect(view({ kind: 'group', id: 'file' }, 'reopen')).toEqual(['Reopen Closed Tab']);
    expect(view({ kind: 'group', id: 'view' }, 'reopen')).toEqual([]);
  });
});

describe('visibleGroups: search', () => {
  it('finds the Chromium commands by the Mac keywords and command names', () => {
    // Shortcuts+Custom.swift:724, :738 and the words of the names (:835-840).
    const chromium = listedGroups([
      { id: 'edit', rows: [row(37000, cap('F', { ctrl: true }))] },
      { id: 'view', rows: [38002, 38001, 38003, 35002].map((id) => row(id, null)) },
      { id: 'history', rows: [row(40013, null)] },
    ]);
    const found = (query: string) => titles(visibleGroups(chromium, { kind: 'all' }, query));
    expect(found('privacy')).toEqual(['Clear Browsing Data']);
    expect(found('source')).toEqual(['View Page Source']);
    expect(found('zoom')).toEqual(['Zoom Normal', 'Zoom Plus', 'Zoom Minus']);
    expect(found('ctrl f')).toEqual(['Find']);
  });

  const all = listedGroups([
    {
      id: 'file',
      rows: [
        NEW_TAB,
        REOPEN,
        row(34012, cap('W', { ctrl: true })),
        row(34015, cap('W', { ctrl: true, alt: true })),
      ],
    },
    {
      id: 'view',
      rows: [RELOAD, row(40004, cap('I', { ctrl: true, shift: true }), { aliases: [cap('F12')] })],
    },
    { id: 'edit', rows: [row(90020, null)] },
    {
      id: 'spaces',
      rows: [
        row(90005, cap('PageDown', { ctrl: true, alt: true })),
        row(90010, cap('1', { alt: true }), { spaceName: 'Work' }),
        row(90011, cap('2', { alt: true }), { spaceName: 'Play' }),
      ],
    },
  ]);
  const find = (query: string) => titles(visibleGroups(all, { kind: 'all' }, query));

  it('matches every row for an empty or blank query', () => {
    expect(find('')).toHaveLength(10);
    expect(find('   ')).toHaveLength(10);
  });

  it('finds a word of the title', () => {
    expect(find('closed')).toEqual(['Reopen Closed Tab']);
  });

  it('finds a keyword only Mac lists (:720-790)', () => {
    expect(find('refresh')).toEqual(['Reload Page']);
    expect(find('inspect')).toEqual(['Open DevTools']);
  });

  it("finds the words of Mac's case name", () => {
    // The words of the case name keep Mac's PHI_ prefix: PHI_COPY_URL.
    expect(find('phi')).toContain('Copy URL');
    expect(find('focus')).toEqual([]);
  });

  it('matches a modifier word and a key on one binding', () => {
    expect(find('ctrl shift t')).toEqual(['Reopen Closed Tab']);
    expect(find('ctrl+shift+i')).toEqual(['Open DevTools']);
  });

  it('takes a prefix of a modifier word longer than one character', () => {
    expect(find('ctr shift t')).toEqual(['Reopen Closed Tab']);
    expect(find('sh t')).toEqual(find('shift t'));
  });

  it('lets a single letter match the key only, once the whole text found nothing', () => {
    // "ctrl t": no keyword holds the whole text, so the terms are tried:
    // Ctrl and the key T, not any title that has a "t".
    expect(find('ctrl t')).toEqual(['New Tab', 'Reopen Closed Tab']);
  });

  it('matches the whole text against the titles first (:876-878)', () => {
    const found = find('t');
    expect(found).toContain('New Tab');
    expect(found).toContain('Reopen Closed Tab');
    expect(found).toContain('Go to Space "Play"');
  });

  it('wants the modifier and the key on the same binding, not on two aliases', () => {
    // Reload: Ctrl+R and F5. "ctrl f5" must not match: F5 has no Ctrl.
    expect(find('ctrl f5')).toEqual([]);
    expect(find('ctrl r')).toContain('Reload Page');
    expect(find('f5')).toEqual(['Reload Page']);
  });

  it('matches a Space by its name and by "space N"', () => {
    expect(find('work')).toEqual(['Go to Space "Work"']);
    expect(find('space 2')).toEqual(['Go to Space "Play"']);
  });

  it('shows no rows for text nothing holds', () => {
    expect(find('zzzz')).toEqual([]);
  });

  it('drops a group left without rows', () => {
    expect(visibleGroups(all, { kind: 'all' }, 'refresh').map((g) => g.id)).toEqual(['view']);
  });
});

describe('the names of commands that are only named', () => {
  it('uses a row\u2019s title, a Space row by its rule', () => {
    expect(ownerName(33002, RELOAD)).toBe('Reload Page');
    expect(ownerName(90010, row(90010, null, { spaceName: 'Work' }))).toBe('Go to Space "Work"');
    expect(ownerName(90011, undefined)).toBe('Go to Space 2');
  });

  it('uses Mac\u2019s title for the editing commands and Quit', () => {
    const names = [50154, 50155, 50151, 50150, 50152, 50157, 50156, 34031].map((id) =>
      ownerName(id, undefined),
    );
    expect(names).toEqual([
      'Undo',
      'Redo',
      'Cut',
      'Copy',
      'Paste',
      'Paste and Match Style',
      'Select All',
      'Quit Phi',
    ]);
  });

  it('uses Mac\u2019s title for the Chromium commands it names', () => {
    expect(ownerName(35004, undefined)).toBe('Save Page');
    expect(ownerName(34018, undefined)).toBe('Select Tab 1');
    expect(ownerName(34025, undefined)).toBe('Select Tab 8');
    expect(ownerName(34026, undefined)).toBe('Select Last Tab');
    expect(ownerName(37001, undefined)).toBe('Find Next');
  });

  it('says "Reserved browser shortcut" for any other command, also a row the page has no text for', () => {
    expect(ownerName(40237, undefined)).toBe('Reserved browser shortcut');
    expect(ownerName(99999, row(99999, null))).toBe('Reserved browser shortcut');
  });
});

describe('the conflicts of a row', () => {
  const keyF = cap('F', { ctrl: true });
  const groups: ShortcutGroup[] = [
    {
      id: 'file',
      rows: [
        row(34014, cap('F', { ctrl: true }), {
          conflicts: [
            { commandId: 34031, keys: [keyF] },
            { commandId: 34028, keys: [keyF, cap('G', { ctrl: true })] },
            { commandId: 40237, keys: [cap('F12')] },
          ],
        }),
        row(34028, cap('T', { ctrl: true, shift: true })),
      ],
    },
  ];

  it('names each owner, joins its keys and finds a target only for a listed row', () => {
    const [group] = listedGroups(groups);
    expect(group?.rows[0]?.conflicts).toEqual([
      { commandId: 34031, name: 'Quit Phi', keys: 'Ctrl+F', target: false },
      { commandId: 34028, name: 'Reopen Closed Tab', keys: 'Ctrl+F, Ctrl+G', target: true },
      { commandId: 40237, name: 'Reserved browser shortcut', keys: 'F12', target: false },
    ]);
    expect(group?.rows[1]?.conflicts).toEqual([]);
  });

  it('is what the Conflicting filter keeps, with the search on top', () => {
    const listed = listedGroups(groups);
    expect(titles(visibleGroups(listed, { kind: 'conflicting' }, ''))).toEqual(['New Tab']);
    expect(titles(visibleGroups(listed, { kind: 'conflicting' }, 'reopen'))).toEqual([]);
  });

  // Mac ShortcutsViewModel.swift:788-790.
  it('counts a system shortcut for the Conflicting filter', () => {
    const listed = listedGroups([
      { id: 'file', rows: [{ ...NEW_TAB, systemConflict: true }, REOPEN] },
    ]);
    expect(titles(visibleGroups(listed, { kind: 'conflicting' }, ''))).toEqual(['New Tab']);
  });
});

describe('the read-only section', () => {
  const lines: ReservedShortcut[] = [
    { commandId: 35004, keys: [cap('S', { ctrl: true })], conflicts: false },
    { commandId: 34018, keys: [cap('1', { alt: true }), cap('1')], conflicts: true },
    { commandId: 40237, keys: [cap('F12')], conflicts: false },
  ];
  const listed = listedReserved(lines, GROUPS);
  const names = (found: readonly { readonly name: string }[]) => found.map((l) => l.name);

  it('names every line and joins its keys', () => {
    expect(listed.map((l) => [l.name, l.keys])).toEqual([
      ['Save Page', 'Ctrl+S'],
      ['Select Tab 1', 'Alt+1, 1'],
      ['Reserved browser shortcut', 'F12'],
    ]);
  });

  it('shows every line under All and the section\u2019s own item, none under the others', () => {
    expect(visibleReserved(listed, { kind: 'all' }, '')).toHaveLength(3);
    expect(visibleReserved(listed, { kind: 'reserved' }, '')).toHaveLength(3);
    expect(visibleReserved(listed, { kind: 'customized' }, '')).toEqual([]);
    expect(visibleReserved(listed, { kind: 'group', id: 'file' }, '')).toEqual([]);
  });

  it('shows the lines that conflict under Conflicting', () => {
    expect(names(visibleReserved(listed, { kind: 'conflicting' }, ''))).toEqual(['Select Tab 1']);
  });

  it('finds a line by its name and by its keys', () => {
    expect(names(visibleReserved(listed, { kind: 'all' }, 'save'))).toEqual(['Save Page']);
    expect(names(visibleReserved(listed, { kind: 'all' }, 'alt 1'))).toEqual(['Select Tab 1']);
    expect(names(visibleReserved(listed, { kind: 'all' }, 'f12'))).toEqual([
      'Reserved browser shortcut',
    ]);
    expect(visibleReserved(listed, { kind: 'all' }, 'zzz')).toEqual([]);
  });

  it('leaves the groups empty under its own item', () => {
    expect(visibleGroups(listedGroups(GROUPS), { kind: 'reserved' }, '')).toEqual([]);
  });
});
