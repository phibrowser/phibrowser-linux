// Copyright 2026 Phinomenon Inc.
// Licensed under the Apache License, Version 2.0; see the LICENSE file.

// The Shortcuts pane's pure part: what each command is called and described,
// the key text, the search and the filter. The client's state carries command
// ids only, so the texts are the page's (Mac: ShortcutsViewModel.swift
// :521-773 for the titles, ShortcutDescriptions.swift for the descriptions).
import type settings from '../../../i18n/en/settings.json';
import type { ReservedShortcut, ShortcutGroup, ShortcutKeycap, ShortcutRow } from './host';
import { t } from './i18n';

type Key = keyof typeof settings;

interface CommandText {
  /** The catalog key of the title; Space rows have their own rule. */
  readonly title: Key;
  readonly description: Key;
  /**
   * Mac's search data of the command: its English keywords
   * (Shortcuts+Custom.swift:720-790) and its case name, whose words without
   * "IDC_" are keywords too (:824-840). Search data, not shown, so not in the
   * catalog.
   */
  readonly keywords: readonly string[];
  readonly macName: string;
}

const COMMANDS: Readonly<Record<number, CommandText>> = {
  40015: {
    title: 'settings.shortcuts.command.openSettings',
    description: 'settings.shortcuts.description.openSettings',
    keywords: ['preferences', 'options', 'config'],
    macName: 'IDC_OPTIONS',
  },
  34014: {
    title: 'settings.shortcuts.command.newTab',
    description: 'settings.shortcuts.description.newTab',
    keywords: ['tab', 'open tab'],
    macName: 'IDC_NEW_TAB',
  },
  34000: {
    title: 'settings.shortcuts.command.newWindow',
    description: 'settings.shortcuts.description.newWindow',
    keywords: ['window'],
    macName: 'IDC_NEW_WINDOW',
  },
  34001: {
    title: 'settings.shortcuts.command.newIncognitoWindow',
    description: 'settings.shortcuts.description.newIncognitoWindow',
    keywords: ['incognito', 'private'],
    macName: 'IDC_NEW_INCOGNITO_WINDOW',
  },
  90023: {
    title: 'app.fileMenu.createNewIncognitoSpace',
    description: 'settings.shortcuts.description.newIncognitoSpace',
    keywords: ['new incognito space', 'incognito', 'private', 'space'],
    macName: 'PHI_NEW_INCOGNITO_SPACE',
  },
  34028: {
    title: 'settings.shortcuts.command.reopenClosedTab',
    description: 'settings.shortcuts.description.restoreTab',
    keywords: ['restore', 'closed tab'],
    macName: 'IDC_RESTORE_TAB',
  },
  39001: {
    title: 'settings.shortcuts.command.focusAddressBar',
    description: 'settings.shortcuts.description.focusLocation',
    keywords: ['omnibox', 'address', 'url'],
    macName: 'IDC_FOCUS_LOCATION',
  },
  34012: {
    title: 'settings.shortcuts.command.closeWindow',
    description: 'settings.shortcuts.description.closeWindow',
    keywords: ['close window'],
    macName: 'IDC_CLOSE_WINDOW',
  },
  34015: {
    title: 'settings.shortcuts.command.closeTab',
    description: 'settings.shortcuts.description.closeTab',
    keywords: ['close tab'],
    macName: 'IDC_CLOSE_TAB',
  },
  35003: {
    title: 'settings.shortcuts.command.printPage',
    description: 'settings.shortcuts.description.print',
    keywords: ['print'],
    macName: 'IDC_PRINT',
  },
  90020: {
    title: 'settings.shortcuts.command.copyURL',
    description: 'settings.shortcuts.description.copyURL',
    keywords: ['copy url', 'copy link', 'url'],
    macName: 'PHI_COPY_URL',
  },
  37000: {
    title: 'settings.shortcuts.command.findOnPage',
    description: 'settings.shortcuts.description.find',
    keywords: [],
    macName: 'IDC_FIND',
  },
  33002: {
    title: 'settings.shortcuts.command.reloadPage',
    description: 'settings.shortcuts.description.reload',
    keywords: ['refresh', 'reload'],
    macName: 'IDC_RELOAD',
  },
  38002: {
    title: 'settings.shortcuts.command.resetZoom',
    description: 'settings.shortcuts.description.resetZoom',
    keywords: [],
    macName: 'IDC_ZOOM_NORMAL',
  },
  38001: {
    title: 'settings.shortcuts.command.zoomIn',
    description: 'settings.shortcuts.description.zoomIn',
    keywords: [],
    macName: 'IDC_ZOOM_PLUS',
  },
  38003: {
    title: 'settings.shortcuts.command.zoomOut',
    description: 'settings.shortcuts.description.zoomOut',
    keywords: [],
    macName: 'IDC_ZOOM_MINUS',
  },
  35002: {
    title: 'settings.shortcuts.command.viewPageSource',
    description: 'settings.shortcuts.description.viewSource',
    keywords: ['source'],
    macName: 'IDC_VIEW_SOURCE',
  },
  40004: {
    title: 'settings.shortcuts.command.openDeveloperTools',
    description: 'settings.shortcuts.description.developerTools',
    keywords: ['inspect', 'developer'],
    macName: 'IDC_DEV_TOOLS',
  },
  90000: {
    title: 'settings.shortcuts.command.toggleSidebar',
    description: 'settings.shortcuts.description.sidebar',
    keywords: ['togglesidebar'],
    macName: 'PHI_TOGGLE_SIDEBAR',
  },
  90032: {
    title: 'settings.shortcuts.command.toggleBalancedLayout',
    description: 'settings.shortcuts.description.toggleBalancedLayout',
    keywords: ['layout', 'balanced', 'performance', 'address bar'],
    macName: 'PHI_TOGGLE_BALANCED_LAYOUT',
  },
  90021: {
    title: 'settings.shortcuts.command.toggleReaderView',
    description: 'settings.shortcuts.description.reader',
    keywords: ['reader', 'reader view', 'reading', 'article', 'distraction free'],
    macName: 'PHI_TOGGLE_READER',
  },
  34030: {
    title: 'settings.shortcuts.command.fullscreen',
    description: 'settings.shortcuts.description.fullscreen',
    keywords: ['fullscreen'],
    macName: 'IDC_FULLSCREEN',
  },
  33000: {
    title: 'settings.shortcuts.command.goBack',
    description: 'settings.shortcuts.description.back',
    keywords: ['history back'],
    macName: 'IDC_BACK',
  },
  33001: {
    title: 'settings.shortcuts.command.goForward',
    description: 'settings.shortcuts.description.forward',
    keywords: ['history forward'],
    macName: 'IDC_FORWARD',
  },
  40010: {
    title: 'settings.shortcuts.command.showHistory',
    description: 'settings.shortcuts.description.history',
    keywords: ['history'],
    macName: 'IDC_SHOW_HISTORY',
  },
  40013: {
    title: 'settings.shortcuts.command.clearBrowsingData',
    description: 'settings.shortcuts.description.clearBrowsingData',
    keywords: ['clear data', 'privacy'],
    macName: 'IDC_CLEAR_BROWSING_DATA',
  },
  35000: {
    title: 'settings.shortcuts.command.bookmarkTab',
    description: 'settings.shortcuts.description.bookmarkTab',
    keywords: ['bookmark'],
    macName: 'IDC_BOOKMARK_THIS_TAB',
  },
  40011: {
    title: 'settings.shortcuts.command.bookmarkManager',
    description: 'settings.shortcuts.description.bookmarks',
    keywords: ['bookmarks'],
    macName: 'IDC_SHOW_BOOKMARK_MANAGER',
  },
  40012: {
    title: 'settings.shortcuts.command.showDownloads',
    description: 'settings.shortcuts.description.downloads',
    keywords: ['downloads'],
    macName: 'IDC_SHOW_DOWNLOADS',
  },
  40006: {
    title: 'settings.shortcuts.command.taskManager',
    description: 'settings.shortcuts.description.taskManager',
    keywords: [],
    macName: 'IDC_TASK_MANAGER',
  },
  33006: {
    title: 'settings.shortcuts.command.stopLoading',
    description: 'settings.shortcuts.description.stop',
    keywords: [],
    macName: 'IDC_STOP',
  },
  33007: {
    title: 'settings.shortcuts.command.forceReload',
    description: 'settings.shortcuts.description.forceReload',
    keywords: [],
    macName: 'IDC_RELOAD_BYPASSING_CACHE',
  },
  33003: {
    title: 'settings.shortcuts.command.goHome',
    description: 'settings.shortcuts.description.home',
    keywords: ['home', 'start'],
    macName: 'IDC_HOME',
  },
  40023: {
    title: 'settings.shortcuts.command.inspectWithDeveloperTools',
    description: 'settings.shortcuts.description.inspect',
    keywords: [],
    macName: 'IDC_DEV_TOOLS_INSPECT',
  },
  40005: {
    title: 'settings.shortcuts.command.openDeveloperConsole',
    description: 'settings.shortcuts.description.console',
    keywords: [],
    macName: 'IDC_DEV_TOOLS_CONSOLE',
  },
  40022: {
    title: 'settings.shortcuts.command.manageExtensions',
    description: 'settings.shortcuts.description.extensions',
    keywords: ['extensions'],
    macName: 'IDC_MANAGE_EXTENSIONS',
  },
  34027: {
    title: 'settings.shortcuts.command.duplicateTab',
    description: 'settings.shortcuts.description.duplicateTab',
    keywords: [],
    macName: 'IDC_DUPLICATE_TAB',
  },
  35023: {
    title: 'settings.shortcuts.command.closeOtherTabs',
    description: 'settings.shortcuts.description.closeOtherTabs',
    keywords: ['closeothertabs'],
    macName: 'IDC_WINDOW_CLOSE_OTHER_TABS',
  },
  35022: {
    title: 'settings.shortcuts.command.closeTabsToRight',
    description: 'settings.shortcuts.description.closeTabsToRight',
    keywords: ['closetabstotheright'],
    macName: 'IDC_WINDOW_CLOSE_TABS_TO_RIGHT',
  },
  40000: {
    title: 'settings.shortcuts.command.openFile',
    description: 'settings.shortcuts.description.openFile',
    keywords: ['file', 'open'],
    macName: 'IDC_OPEN_FILE',
  },
  35004: {
    title: 'settings.shortcuts.command.savePage',
    description: 'settings.shortcuts.description.savePage',
    keywords: ['save', 'download'],
    macName: 'IDC_SAVE_PAGE',
  },
  35007: {
    title: 'settings.shortcuts.command.basicPrint',
    description: 'settings.shortcuts.description.basicPrint',
    keywords: [],
    macName: 'IDC_BASIC_PRINT',
  },
  35012: {
    title: 'settings.shortcuts.command.muteSite',
    description: 'settings.shortcuts.description.muteSite',
    keywords: ['mutesite'],
    macName: 'IDC_WINDOW_MUTE_SITE',
  },
  34056: {
    title: 'settings.shortcuts.command.moveTabToNewWindow',
    description: 'settings.shortcuts.description.moveTabToNewWindow',
    keywords: ['movetabtonewwindow'],
    macName: 'IDC_MOVE_TAB_TO_NEW_WINDOW',
  },
  34101: {
    title: 'settings.shortcuts.command.createTabGroup',
    description: 'settings.shortcuts.description.createTabGroup',
    keywords: [],
    macName: 'IDC_CREATE_NEW_TAB_GROUP',
  },
  90030: {
    title: 'settings.shortcuts.command.splitWithNewTab',
    description: 'settings.shortcuts.description.splitWithNewTab',
    keywords: ['split', 'split view', 'new tab', 'pane'],
    macName: 'PHI_SPLIT_WITH_NEW_TAB',
  },
  34016: {
    title: 'settings.shortcuts.command.selectNextTab',
    description: 'settings.shortcuts.description.nextTab',
    keywords: [],
    macName: 'IDC_SELECT_NEXT_TAB',
  },
  34017: {
    title: 'settings.shortcuts.command.selectPreviousTab',
    description: 'settings.shortcuts.description.previousTab',
    keywords: [],
    macName: 'IDC_SELECT_PREVIOUS_TAB',
  },
  34033: {
    title: 'settings.shortcuts.command.moveTabLeft',
    description: 'settings.shortcuts.description.moveTabLeft',
    keywords: [],
    macName: 'IDC_MOVE_TAB_PREVIOUS',
  },
  34032: {
    title: 'settings.shortcuts.command.moveTabRight',
    description: 'settings.shortcuts.description.moveTabRight',
    keywords: [],
    macName: 'IDC_MOVE_TAB_NEXT',
  },
  52500: {
    title: 'settings.shortcuts.command.searchTabs',
    description: 'settings.shortcuts.description.tabSearch',
    keywords: ['search tabs'],
    macName: 'IDC_TAB_SEARCH',
  },
  90005: {
    title: 'settings.shortcuts.command.selectNextSpace',
    description: 'settings.shortcuts.description.nextSpace',
    keywords: ['space', 'next space', 'forward'],
    macName: 'PHI_SELECT_NEXT_SPACE',
  },
  90006: {
    title: 'settings.shortcuts.command.selectPreviousSpace',
    description: 'settings.shortcuts.description.previousSpace',
    keywords: ['space', 'previous space', 'backward'],
    macName: 'PHI_SELECT_PREVIOUS_SPACE',
  },
  // Mac Shortcuts+Custom.swift:830-831, ShortcutsViewModel.swift:608-610.
  90025: {
    title: 'settings.shortcuts.command.kioskOpenInSpace',
    description: 'settings.shortcuts.description.kioskOpenInSpace',
    keywords: ['kiosk', 'peek', 'open as tab', 'open in space', 'current space', 'move'],
    macName: 'PHI_KIOSK_OPEN_IN_SPACE',
  },
  90026: {
    title: 'settings.shortcuts.command.kioskChooseSpace',
    description: 'settings.shortcuts.description.kioskChooseSpace',
    keywords: ['kiosk', 'choose space', 'open in', 'menu'],
    macName: 'PHI_KIOSK_CHOOSE_SPACE',
  },
};

/**
 * The titles of commands that have no row: the editing commands, Quit and
 * Chromium's commands that Mac names (ShortcutsViewModel.swift:521-773), by
 * command id. A command not here, and not a row, is "Reserved browser
 * shortcut" (:410).
 */
const OWNER_TITLES: Readonly<Record<number, Key>> = {
  50154: 'settings.shortcuts.command.undo',
  50155: 'settings.shortcuts.command.redo',
  50151: 'settings.shortcuts.command.cut',
  50150: 'settings.shortcuts.command.copy',
  50152: 'settings.shortcuts.command.paste',
  50157: 'settings.shortcuts.command.pasteMatchStyle',
  50156: 'settings.shortcuts.command.selectAll',
  34031: 'settings.shortcuts.command.quitApp',
  35004: 'settings.shortcuts.command.savePage',
  34026: 'settings.shortcuts.command.selectLastTab',
  34062: 'settings.shortcuts.command.selectNextTab',
  34063: 'settings.shortcuts.command.selectPreviousTab',
  35001: 'settings.shortcuts.command.bookmarkAllTabs',
  37001: 'settings.shortcuts.command.findNextMatch',
  37002: 'settings.shortcuts.command.findPreviousMatch',
  40000: 'settings.shortcuts.command.openFile',
  33007: 'settings.shortcuts.command.forceReload',
  40009: 'settings.shortcuts.command.toggleBookmarkBar',
  39004: 'settings.shortcuts.command.focusNextPane',
  39005: 'settings.shortcuts.command.focusPreviousPane',
  33003: 'settings.shortcuts.command.goHome',
  39002: 'settings.shortcuts.command.searchTheWeb',
  40134: 'settings.shortcuts.command.showProfiles',
  39007: 'settings.shortcuts.command.focusPopup',
  35007: 'settings.shortcuts.command.basicPrint',
  40023: 'settings.shortcuts.command.inspectWithDeveloperTools',
  40005: 'settings.shortcuts.command.openDeveloperConsole',
  34057: 'settings.shortcuts.command.newSplitTab',
};

/** Select Tab 1 to 8 (34018 to 34025): "Select Tab N" (:765-771). */
const FIRST_TAB_ID = 34018;
const NUMBERED_TAB_COUNT = 8;

/** "Go to Space N" commands: 90010 and the eight after it. */
const FIRST_SPACE_ID = 90010;
const SPACE_COUNT = 9;

function spaceIndex(commandId: number): number {
  const index = commandId - FIRST_SPACE_ID;
  return index >= 0 && index < SPACE_COUNT ? index : -1;
}

/** A group's heading, in Mac's order of groups (Shortcuts+Custom.swift:189-200). */
const GROUP_TITLES: Readonly<Record<string, Key>> = {
  app: 'settings.shortcuts.group.app',
  file: 'settings.shortcuts.group.file',
  edit: 'settings.shortcuts.group.edit',
  view: 'settings.shortcuts.group.view',
  history: 'settings.shortcuts.group.history',
  bookmarks: 'settings.shortcuts.group.bookmarks',
  window: 'settings.shortcuts.group.window',
  tab: 'settings.shortcuts.group.tab',
  spaces: 'settings.shortcuts.group.spaces',
  kiosk: 'settings.shortcuts.group.kiosk',
};

/** The key's tokens in the order Ctrl, Alt, Shift, key (Mac keycapTokens :603-618). */
export function keycapTokens(keycap: ShortcutKeycap): string[] {
  return [...modifierTokens(keycap), keycap.key];
}

/** The held modifiers' tokens, in the same order. */
export function modifierTokens(held: Pick<ShortcutKeycap, 'ctrl' | 'alt' | 'shift'>): string[] {
  const tokens: string[] = [];
  if (held.ctrl) tokens.push(t('linux.settings.shortcuts.keycap.ctrl'));
  if (held.alt) tokens.push(t('linux.settings.shortcuts.keycap.alt'));
  if (held.shift) tokens.push(t('linux.settings.shortcuts.keycap.shift'));
  return tokens;
}

/** The key as the list writes it: "Ctrl+Shift+T". */
export function keyText(keycap: ShortcutKeycap): string {
  return keycapTokens(keycap).join('+');
}

/** The row's title; null for a command the page has no text for. */
export function titleOf(row: ShortcutRow): string | null {
  const space = spaceIndex(row.commandId);
  if (space >= 0) {
    return row.spaceName !== ''
      ? t('settings.shortcuts.activateSpaceCommandTitle', row.spaceName)
      : t('settings.shortcuts.command.selectNumberedSpace', space + 1);
  }
  const command = COMMANDS[row.commandId];
  return command ? t(command.title) : null;
}

/**
 * What a command is called wherever it is only named (a conflict line, a
 * mark's tooltip, the read-only section; Mac displayName(for owner:),
 * ShortcutsViewModel.swift:400-411): its row's title, else the title of a
 * command with no row, else "Reserved browser shortcut".
 */
export function ownerName(commandId: number, row: ShortcutRow | undefined): string {
  const title = row !== undefined ? titleOf(row) : null;
  if (title !== null) return title;
  if (spaceIndex(commandId) >= 0) {
    const index = spaceIndex(commandId);
    return t('settings.shortcuts.command.selectNumberedSpace', index + 1);
  }
  const tab = commandId - FIRST_TAB_ID;
  if (tab >= 0 && tab < NUMBERED_TAB_COUNT) {
    return t('settings.shortcuts.command.selectNumberedTab', tab + 1);
  }
  const key = OWNER_TITLES[commandId];
  return t(key ?? 'settings.shortcuts.reservedOwner');
}

/** The line under the title in the detail; null for an unknown command. */
export function descriptionOf(row: ShortcutRow): string | null {
  const space = spaceIndex(row.commandId);
  if (space >= 0) return t('settings.shortcuts.description.numberedSpace', space + 1);
  const command = COMMANDS[row.commandId];
  return command ? t(command.description) : null;
}

interface SearchKey {
  readonly modifiers: ReadonlySet<string>;
  readonly characters: ReadonlySet<string>;
}

interface SearchEntry {
  readonly keywords: readonly string[];
  readonly keys: readonly SearchKey[];
}

/** A command that shares a key with a row, ready to show. */
export interface ListedConflict {
  readonly commandId: number;
  readonly name: string;
  /** Its keys, joined by ", ". */
  readonly keys: string;
  /** The command is a row of the list: the line can jump to it. */
  readonly target: boolean;
}

export interface ListedRow {
  readonly row: ShortcutRow;
  readonly title: string;
  readonly description: string;
  readonly entry: SearchEntry;
  readonly conflicts: readonly ListedConflict[];
}

/** A line of the read-only section, ready to show. */
export interface ListedReserved {
  readonly commandId: number;
  readonly name: string;
  /** Its keys, joined by ", ". */
  readonly keys: string;
  readonly conflicts: boolean;
  readonly entry: SearchEntry;
}

export interface ListedGroup {
  readonly id: string;
  readonly title: string;
  readonly rows: readonly ListedRow[];
}

/** The words of Mac's case name without "IDC_" (Shortcuts+Custom.swift:824-840). */
function caseWords(macName: string): string[] {
  return macName
    .replace('IDC_', '')
    .split('_')
    .filter((word) => word !== '')
    .map((word) => word.toLowerCase());
}

function searchKey(keycap: ShortcutKeycap): SearchKey {
  const modifiers = new Set<string>();
  if (keycap.ctrl) modifiers.add('ctrl');
  if (keycap.alt) modifiers.add('alt');
  if (keycap.shift) modifiers.add('shift');
  return { modifiers, characters: new Set([keycap.key.toLowerCase()]) };
}

/** Mac's keywords of a command and of a Space row (ShortcutsViewModel.swift:437-448). */
function keywordsOf(row: ShortcutRow, title: string): string[] {
  const space = spaceIndex(row.commandId);
  const words: string[] =
    space >= 0
      ? ['space', `space${String(space + 1)}`, ...caseWords(`PHI_SELECT_SPACE_${String(space)}`)]
      : [
          ...(COMMANDS[row.commandId]?.keywords ?? []),
          ...caseWords(COMMANDS[row.commandId]?.macName ?? ''),
        ];
  words.push(title);
  if (space >= 0) {
    if (row.spaceName !== '') words.push(row.spaceName);
    words.push(
      `space ${String(space + 1)}`,
      t('settings.shortcuts.command.selectNumberedSpace', space + 1),
    );
  }
  return [...new Set(words.map((word) => word.toLowerCase()))];
}

/**
 * The groups of a state ready to show: in the state's order, a group the page
 * has no heading for and a row it has no text for left out, and a group left
 * without rows.
 */
export function listedGroups(groups: readonly ShortcutGroup[]): ListedGroup[] {
  const listed: ListedGroup[] = [];
  const rowsById = new Map<number, ShortcutRow>();
  for (const group of groups) {
    for (const row of group.rows) rowsById.set(row.commandId, row);
  }
  const shown = new Set<number>();
  for (const group of groups) {
    if (GROUP_TITLES[group.id] === undefined) continue;
    for (const row of group.rows) {
      if (titleOf(row) !== null && descriptionOf(row) !== null) shown.add(row.commandId);
    }
  }
  for (const group of groups) {
    const titleKey = GROUP_TITLES[group.id];
    if (titleKey === undefined) continue;
    const rows: ListedRow[] = [];
    for (const row of group.rows) {
      const title = titleOf(row);
      const description = descriptionOf(row);
      if (title === null || description === null) continue;
      const keys = [...(row.key ? [row.key] : []), ...row.aliases].map(searchKey);
      const conflicts = row.conflicts.map((conflict): ListedConflict => ({
        commandId: conflict.commandId,
        name: ownerName(conflict.commandId, rowsById.get(conflict.commandId)),
        keys: conflict.keys.map(keyText).join(', '),
        target: shown.has(conflict.commandId),
      }));
      rows.push({
        row,
        title,
        description,
        entry: { keywords: keywordsOf(row, title), keys },
        conflicts,
      });
    }
    if (rows.length > 0) listed.push({ id: group.id, title: t(titleKey), rows });
  }
  return listed;
}

export type ShortcutFilter =
  | { readonly kind: 'all' }
  | { readonly kind: 'customized' }
  | { readonly kind: 'conflicting' }
  | { readonly kind: 'group'; readonly id: string }
  | { readonly kind: 'reserved' };

/**
 * The read-only section's lines (Mac reservedShortcuts,
 * ShortcutsViewModel.swift:292-302), named by `groups`' rows where they have
 * one. The search covers a line by its name and keys (:115-131).
 */
export function listedReserved(
  lines: readonly ReservedShortcut[],
  groups: readonly ShortcutGroup[],
): ListedReserved[] {
  const rowsById = new Map<number, ShortcutRow>();
  for (const group of groups) {
    for (const row of group.rows) rowsById.set(row.commandId, row);
  }
  return lines.map((line) => {
    const name = ownerName(line.commandId, rowsById.get(line.commandId));
    return {
      commandId: line.commandId,
      name,
      keys: line.keys.map(keyText).join(', '),
      conflicts: line.conflicts,
      entry: { keywords: [name.toLowerCase()], keys: line.keys.map(searchKey) },
    };
  });
}

const MODIFIER_WORDS: Readonly<Record<string, string>> = {
  control: 'ctrl',
  ctrl: 'ctrl',
  ctl: 'ctrl',
  alt: 'alt',
  shift: 'shift',
};

type Term = { readonly modifiers: ReadonlySet<string> } | { readonly text: string };

/** Mac's ShortcutSearchQuery (:850-894), with Linux's modifier words only. */
function termsOf(text: string): Term[] {
  const words = text
    .toLowerCase()
    .split(/[\s+]+/)
    .filter((word) => word !== '');
  // A lone "+" or a doubled "++" is the plus key; a trailing separator alone
  // is incomplete input (Mac :866-868).
  if (text === '+' || text.endsWith('++')) words.push('+');
  return words.map((word): Term => {
    const exact = MODIFIER_WORDS[word];
    if (exact !== undefined) return { modifiers: new Set([exact]) };
    if (word.length > 1) {
      const found = new Set(
        Object.entries(MODIFIER_WORDS)
          .filter(([name]) => name.startsWith(word))
          .map(([, modifier]) => modifier),
      );
      if (found.size > 0) return { modifiers: found };
    }
    return { text: word };
  });
}

function matches(entry: SearchEntry, text: string, terms: readonly Term[]): boolean {
  if (text === '') return true;
  const lower = text.toLowerCase();
  if (entry.keywords.some((keyword) => keyword.includes(lower))) return true;
  if (terms.length === 0) return false;
  return entry.keys.some((key) =>
    terms.every((term) => {
      if ('modifiers' in term) return [...term.modifiers].some((m) => key.modifiers.has(m));
      if (key.characters.has(term.text)) return true;
      // A single letter must be the key, not a word of a title.
      return term.text.length > 1 && entry.keywords.some((keyword) => keyword.includes(term.text));
    }),
  );
}

/** What the list shows: the filter, then the search on top; empty groups dropped. */
export function visibleGroups(
  groups: readonly ListedGroup[],
  filter: ShortcutFilter,
  query: string,
): ListedGroup[] {
  const text = query.trim();
  const terms = termsOf(text);
  const visible: ListedGroup[] = [];
  for (const group of groups) {
    if (filter.kind === 'reserved') break;
    if (filter.kind === 'group' && filter.id !== group.id) continue;
    const rows = group.rows.filter(
      (listed) =>
        (filter.kind !== 'customized' || listed.row.overridden) &&
        (filter.kind !== 'conflicting' ||
          listed.row.systemConflict ||
          listed.conflicts.length > 0) &&
        matches(listed.entry, text, terms),
    );
    if (rows.length > 0) visible.push({ ...group, rows });
  }
  return visible;
}

/**
 * The read-only lines the filter and the search leave (Mac matchesFilter
 * for a reserved item, :140-151): all of them under All and the section's
 * own item, those that conflict under Conflicting, none under the others.
 */
export function visibleReserved(
  lines: readonly ListedReserved[],
  filter: ShortcutFilter,
  query: string,
): ListedReserved[] {
  if (filter.kind === 'customized' || filter.kind === 'group') return [];
  const text = query.trim();
  const terms = termsOf(text);
  return lines.filter(
    (line) => (filter.kind !== 'conflicting' || line.conflicts) && matches(line.entry, text, terms),
  );
}
