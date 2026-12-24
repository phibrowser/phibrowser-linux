// Copyright 2026 Phinomenon Inc.
// Licensed under the Apache License, Version 2.0; see the LICENSE file.

import { type RefObject, useEffect } from 'react';

type Control = HTMLInputElement | HTMLButtonElement | HTMLTextAreaElement | HTMLSelectElement;

/** Whether Tab can stop on this control: of a radio group, the ticked button. */
function isStop(control: Control): boolean {
  if (control.disabled) return false;
  if (!(control instanceof HTMLInputElement) || control.type !== 'radio') return true;
  return control.checked;
}

/**
 * Keeps Tab and Shift+Tab inside a modal dialog: they wrap at its two ends,
 * and between those the browser moves the keyboard as it does.
 */
export function wrapTab(event: KeyboardEvent, dialog: HTMLElement | null): void {
  if (event.key !== 'Tab' || event.ctrlKey || event.altKey || event.metaKey) return;
  const stops = [
    ...(dialog?.querySelectorAll<Control>('input, textarea, button, select') ?? []),
  ].filter(isStop);
  const first = stops[0];
  const last = stops.at(-1);
  if (!first || !last) return;
  const active = document.activeElement;
  // From anything but a stop (the dialog itself, nothing of it, a button just
  // disabled) the next is an end.
  const onStop = stops.some((stop) => stop === active);
  if (onStop && active !== (event.shiftKey ? first : last)) return;
  event.preventDefault();
  (event.shiftKey ? last : first).focus();
}

/** The open dialogs that trap Tab, the one on top last. */
const trapping: HTMLElement[] = [];

/**
 * Keeps Tab and Shift+Tab inside the dialog in |ref| while it is mounted, as
 * a modal sheet does. With two such dialogs open only the one opened last
 * traps.
 */
export function useTabTrap(ref: RefObject<HTMLElement | null>): void {
  useEffect(() => {
    const dialog = ref.current;
    if (!dialog) return undefined;
    trapping.push(dialog);
    const onKey = (event: KeyboardEvent) => {
      if (trapping.at(-1) === dialog) wrapTab(event, dialog);
    };
    document.addEventListener('keydown', onKey);
    return () => {
      document.removeEventListener('keydown', onKey);
      trapping.splice(trapping.indexOf(dialog), 1);
    };
  }, [ref]);
}
