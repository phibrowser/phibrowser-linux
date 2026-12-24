// Copyright 2026 Phinomenon Inc.
// Licensed under the Apache License, Version 2.0; see the LICENSE file.

import { useLayoutEffect, useRef, type SyntheticEvent } from 'react';

/** What happens in the field is not the row's: no selection, no menu, no second edit. */
const keep = (event: SyntheticEvent) => {
  event.stopPropagation();
};

/**
 * A cell being edited (Mac BookmarkManagerCellView.swift:106-146): all of
 * `value` selected. Losing the keyboard ends it with what was typed, so Return
 * and Tab only give the keyboard away (`onLeave`); Escape ends it with null.
 */
export function EditField({
  value,
  label,
  onLeave,
  onDone,
}: {
  readonly value: string;
  readonly label: string;
  readonly onLeave: () => void;
  readonly onDone: (text: string | null) => void;
}) {
  const input = useRef<HTMLInputElement>(null);
  useLayoutEffect(() => {
    // The row of a folder just made may be out of sight.
    input.current?.closest('[role="row"]')?.scrollIntoView({ block: 'nearest' });
    input.current?.focus({ preventScroll: true });
    input.current?.select();
  }, []);
  return (
    <input
      ref={input}
      className="bookmarks-edit"
      aria-label={label}
      defaultValue={value}
      spellCheck={false}
      onMouseDown={keep}
      onDoubleClick={keep}
      onContextMenu={(event) => {
        event.stopPropagation();
        // The page's own handler, which swallows Chromium's menu, is further up.
        event.preventDefault();
      }}
      onKeyDown={(event) => {
        event.stopPropagation();
        if (event.nativeEvent.isComposing) return;
        if (event.key === 'Enter' || event.key === 'Tab') onLeave();
        else if (event.key === 'Escape') onDone(null);
        else return;
        event.preventDefault();
      }}
      onBlur={(event) => {
        onDone(event.currentTarget.value);
      }}
    />
  );
}
