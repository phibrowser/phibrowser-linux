// Copyright 2026 Phinomenon Inc.
// Licensed under the Apache License, Version 2.0; see the LICENSE file.

// The numbers the overlay's look stands on, read from the file the page ships.
import { describe, expect, it } from 'vitest';
import { styleValue, type Appearance } from '../shared/appearance-test-helpers';
import extensions from './extensions-menu.css?raw';
import raw from './overlay.css?raw';

const css = raw.replace(/\/\*[\s\S]*?\*\//g, '');

/** The declarations of the first rule whose selector is exactly `selector`. */
function rule(selector: string): string {
  const escaped = selector.replace(/[.*+?^${}()|[\]\\]/g, '\\$&');
  const match = new RegExp(`(?:^|\\})\\s*${escaped}\\s*\\{([^}]*)\\}`).exec(css);
  if (!match) throw new Error(`no rule for ${selector}`);
  return match[1] ?? '';
}

function zIndex(selector: string): number {
  const match = /z-index:\s*(\d+)/.exec(rule(selector));
  if (!match) throw new Error(`no z-index in ${selector}`);
  return Number(match[1]);
}

describe('overlay.css', () => {
  // The list is 6 + 44n high (omnibox.ts listHeight); a border on top
  // adds 1 to the content and made two rows overflow, with a scrollbar.
  it('draws the line above the suggestion list inside its height, so rows that fit do not scroll', () => {
    expect(rule('.omni-list')).not.toMatch(/border(-top)?:/);
  });

  // Mac WebContentAddressBarMenu.swift:389-395: the title alone is red.
  it("draws a critical menu row's label in the danger colour", () => {
    expect(rule(".menu-item[data-critical='true'] .menu-label")).toContain('color: var(--danger)');
  });

  // Mac's shadow, OmniBoxViewController.swift:33-38 (black, 20 down,
  // blur 50; alpha 0.30 light, 0.50 dark) and its 1 px border (:20-27, 20%).
  it("draws the input panel's outer shadow and a 1 px border as Mac does, in both looks", () => {
    expect(rule('.input-panel')).toContain('0 20px 50px var(--panel-shadow)');
    expect(rule('.input-panel')).toContain('inset 0 0 0 1px var(--panel-line)');
    expect(rule('.input-panel')).toContain('border-radius: 14px');
    const value = (token: string, appearance: Appearance) =>
      styleValue(css, document.documentElement, token, appearance);
    expect(value('--panel-shadow', 'light')).toBe('rgb(0 0 0 / 30%)');
    expect(value('--panel-line', 'light')).toBe('rgb(0 0 0 / 20%)');
    expect(value('--panel-shadow', 'dark')).toBe('rgb(0 0 0 / 50%)');
    expect(value('--panel-line', 'dark')).toBe('rgb(255 255 255 / 20%)');
  });

  // "Agent access request" carries Windows' line breaks and a
  // program path that has no space to break at.
  it("keeps a dialog body's line breaks and wraps a long word inside the card", () => {
    expect(rule('.dialog-body')).toContain('white-space: pre-line');
    expect(rule('.dialog-body')).toContain('overflow-wrap: anywhere');
  });

  it('leaves the page transparent: the web content shows through', () => {
    expect(rule('html,\nbody')).toContain('background: transparent');
  });

  it('makes the backdrop cover the page, so that a press outside a menu stays in it', () => {
    const backdrop = rule('.overlay-backdrop');
    expect(backdrop).toContain('position: fixed');
    expect(backdrop).toContain('inset: 0');
  });

  it('draws a submenu on an opaque background, so the root menu under it does not show through', () => {
    for (const appearance of ['light', 'dark'] as const) {
      const solid = styleValue(css, document.documentElement, '--menu-bg-solid', appearance);
      expect(solid).not.toContain('/'); // no alpha
    }
    expect(rule('.menu.submenu')).toContain('background: var(--menu-bg-solid)');
  });

  it('stacks notices under the backdrop, the backdrop under the menu, the menu under a dialog', () => {
    expect(zIndex('.notice-stack')).toBeLessThan(zIndex('.overlay-backdrop'));
    expect(zIndex('.overlay-backdrop')).toBeLessThan(zIndex('.menu'));
    expect(zIndex('.menu')).toBeLessThan(zIndex('.dialog-scrim'));
  });

  it("sizes the dialog and its buttons as Mac's alert (PhiAlert.swift:8-30, :378-405)", () => {
    const dialog = rule('.dialog');
    expect(dialog).toContain('width: 465px');
    expect(dialog).toContain('padding: 24px');
    expect(dialog).toContain('border-radius: 24px');
    const button = rule('.dialog-button');
    expect(button).toContain('width: 130px');
    expect(button).toContain('height: 36px');
    expect(button).toContain('border-radius: 8px');
  });

  it('keeps the dialog inside a small window', () => {
    expect(rule('.dialog')).toContain('max-width: calc(100vw - 32px)');
  });
});

// Mac OmniBoxSuggestionCellView.swift:166-204, :266-271: the title has no
// width cap; the address after it gives way first, down to min(own, 120).
describe('overlay.css suggestion row', () => {
  it('lets the title use the room the row has, and still end in an ellipsis', () => {
    const title = rule('.omni-title');
    expect(title).not.toMatch(/max-width/);
    expect(title).toMatch(/flex:\s*0 1 auto/);
    expect(title).toContain('min-width: 0');
    expect(title).toContain('overflow: hidden');
    expect(title).toContain('text-overflow: ellipsis');
  });

  it('squeezes the address before the title and keeps up to 120px of it', () => {
    const subtitle = rule('.omni-subtitle');
    const flex = /flex:\s*(\d+) (\d+) auto/.exec(subtitle);
    expect(flex).not.toBeNull();
    expect(Number(flex?.[1])).toBeGreaterThanOrEqual(1);
    expect(Number(flex?.[2])).toBeGreaterThan(1);
    expect(subtitle).toContain('min-width: calc-size(max-content, min(size, 120px))');
    expect(subtitle).toContain('text-overflow: ellipsis');
  });

  it('leaves the row, hint and delete button as they were', () => {
    const row = rule('.omni-row');
    expect(row).toContain('height: 44px');
    expect(row).toContain('gap: 5px');
    expect(rule('.omni-hint')).toContain('flex: none');
    expect(rule('.omni-delete')).toContain('flex: none');
  });
});

// Mac PhiAlert.swift:1336-1358: a plain 13pt field, 6/8 padding, radius 6, a
// ground of its own, and a ring inside the box (1px muted at rest, 2px accent
// on focus) so the box never changes size.
describe('overlay.css dialog text field', () => {
  it('is drawn as the alert draws it: 13px text, 6px 8px padding, radius 6, own ground', () => {
    const field = rule('.dialog-field');
    expect(field).toContain('padding: 6px 8px');
    expect(field).toContain('border-radius: 6px');
    expect(field).toContain('font-size: 13px');
    expect(field).toContain('height: auto');
    expect(field).not.toMatch(/height:\s*32px/);
    expect(field).toMatch(/border:\s*0;/);
    expect(field).toContain('background: var(--field-bg)');
  });

  it('rests on a 1px ring of the muted colour at 35 percent, drawn inside the box', () => {
    expect(rule('.dialog-field')).toContain(
      'box-shadow: inset 0 0 0 1px color-mix(in srgb, var(--menu-muted) 35%, transparent)',
    );
  });

  it('shows a 2px accent ring inside the box on focus and no outline', () => {
    const focus = rule('.dialog-field:focus');
    expect(focus).toContain('outline: none');
    expect(focus).toContain('box-shadow: inset 0 0 0 2px var(--accent)');
    expect(focus).not.toMatch(/outline:\s*2px/);
  });

  it('has a ground that differs between light and dark', () => {
    const root = document.documentElement;
    const light = styleValue(css, root, '--field-bg', 'light');
    const dark = styleValue(css, root, '--field-bg', 'dark');
    expect(light).toBe('#fff');
    expect(dark).toBe('#1e1e1e');
  });

  it('asks no prefers-color-scheme: the forced dark of an incognito window must reach it', () => {
    expect(rule('.dialog-field')).not.toContain('prefers-color-scheme');
    expect(rule('.dialog-field:focus')).not.toContain('prefers-color-scheme');
  });

  it('keeps the pinned tab editor fields as they were', () => {
    const field = rule('.editor .editor-field');
    expect(field).toContain('height: 32px');
    expect(field).toContain('padding: 0 10px');
    expect(field).toContain('border: 1px solid var(--menu-line)');
    expect(field).toContain('border-radius: 8px');
    expect(field).toContain('background: transparent');
    expect(field).toContain('box-shadow: none');
    const focus = rule('.editor .editor-field:focus');
    expect(focus).toContain('outline: 2px solid var(--accent)');
    expect(focus).toContain('box-shadow: none');
  });
});

// A button does not inherit the page's font by itself.
describe('extensions-menu.css', () => {
  it("draws the Website section's row buttons in the popup's font family", () => {
    const menu = extensions.replace(/\/\*[\s\S]*?\*\//g, '');
    expect(menu).toMatch(
      /\.extensions-site-certificate,\s*\.extensions-site-blocking,\s*\.extensions-site-settings\s*\{[^}]*font-family: inherit;/,
    );
  });

  it("draws the extension cell's badge in the popup's font family", () => {
    const menu = extensions.replace(/\/\*[\s\S]*?\*\//g, '');
    expect(menu).toMatch(/\.extension-cell-face\s*\{[^}]*font-family: inherit;/);
  });
});
